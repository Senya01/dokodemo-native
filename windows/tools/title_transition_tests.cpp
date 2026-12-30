#include "gameplay/boot_to_display.h"
#include "core_hash.h"
#include "gameplay/title_bgm.h"
#include "gameplay/title_effects.h"
#include "platform/audio_ffmpeg_win32.h"
#include "startup_runtime_win32.h"
#include "gameplay/controller_input_win32.h"
#include "gameplay/room_menu.h"

#include <windows.h>
#include <Xinput.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using namespace dokodemo;
using namespace dokodemo::gameplay;
using namespace std::chrono_literals;
using Path = std::filesystem::path;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

// The menu uses the last space reading, independently of the boot probe.
// Only the free-byte count changes. Use an empty, mounted installation.
void check_space_text(const BootToDisplay& boot) {
    std::vector<std::uint32_t> screen;
    check(boot.Screen().CopyPixels(screen) && screen.size()==480u*272u,"Storage notice scanout");
    // Opaque FONT.XFT strokes in the five 320x16 bands. Each comes from
    // the source glyph indices and their variable advances, before blending.
    std::vector<std::uint8_t> ink;
    for (unsigned row=0; row<5; ++row) {
        const unsigned y=78+23*row;
        for (unsigned r=0; r<16; ++r)
            for (unsigned x=80; x<400; ++x)
                ink.push_back(screen[480*(y+r)+x]==0xff552f0du);
    }
    check(std::count(ink.begin(),ink.end(),1)==2369 &&
          core::hex_digest(core::sha256(ink.data(),ink.size()))==
          "abdfdc1eaec13cf7c16018906ed91e6a4f875d0682d2f813c63be2ffb94e5321",
          "Title space notice text, placement or button hint changed");
}

// Enter the real menu by answering its own slot and clock requests. A
// released key contributes no event, a new press wraps, a repeat does not.
GuiTitleState title_controls(bool saved) {
    GuiTitleState title;
    title.ReturnToSelectMenu();
    unsigned probes=0, checks=0;
    for (unsigned i=0;i<120;++i) {
        title.Advance(0);
        switch (title.media_request()) {
        case GuiTitleMediaRequest::slot:
            ++probes;
            if (saved) title.SubmitLoadedSlot();
            else title.SubmitSlotAbsent(true);
            break;
        case GuiTitleMediaRequest::free_space:
            check(!saved,"Free space with a saved slot");
            ++checks;
            title.SubmitFreeBytes(800u*1024u);
            break;
        case GuiTitleMediaRequest::check_clock:
            check(saved,"Clock without a saved slot");
            ++checks;
            title.SubmitTitleClock(true);
            break;
        case GuiTitleMediaRequest::none: break;
        }
    }
    check(title.interactive() && title.panel()==0 && probes==1 && checks==1 &&
          title.menu_variant()==(saved?2u:1u),"Title input setup");
    return title;
}

// BootToDisplay replies in the same update. Delay only the state owner's
// callback here to check that it consumes the selected action exactly once.
void check_delayed_clock_reply() {
    using Request=GuiTitleMediaRequest;
    constexpr unsigned circle=0x2000, down=0x40, confirm=1u<<4;
    GuiTitleState title;
    title.ReturnToSelectMenu();
    for (unsigned i=0;i<120 && title.media_request()!=Request::slot;++i) title.Advance(0);
    title.SubmitTitleClock(true);
    check(title.media_request()==Request::slot && title.menu_variant()==1 && !title.bgm_fade_requested(),
          "Unsolicited clock reply consumed the slot request");
    title.SubmitLoadedSlot();
    title.Advance(circle);
    check(title.media_request()==Request::check_clock && title.interactive() && title.se_mask()==confirm &&
          !title.bgm_fade_requested() && !title.clock_notice_requested(),"Continue skipped clock validation");
    title.Advance(0);
    title.Advance(down|circle);
    check(title.media_request()==Request::check_clock && title.menu_variant()==2 && !title.se_mask() &&
          !title.bgm_fade_requested() && !title.overwrite_requested(),"Input replaced a pending Continue");

    auto allowed=title;
    allowed.SubmitTitleClock(true);
    check(allowed.bgm_fade_requested() && !allowed.interactive() && !allowed.se_mask(),
          "Delayed Continue did not fade once or played a second confirm");
    allowed.Advance(circle);
    allowed.SubmitTitleClock(false);
    check(!allowed.bgm_fade_requested() && !allowed.clock_notice_requested() && !allowed.se_mask(),
          "Duplicate clock reply interrupted the transition");

    title.SubmitTitleClock(false);
    check(title.clock_notice_requested() && !title.bgm_fade_requested() && !title.se_mask(),
          "A delayed refusal did not open the notice cleanly");
    title.FinishClockNotice();
    title.SubmitTitleClock(true);
    title.Advance(circle);
    check(title.interactive() && !title.clock_notice_requested() && !title.se_mask(),
          "A held key reopened the retired notice");
    title.Advance(0);
    title.Advance(circle);
    check(title.clock_notice_requested() && !title.bgm_fade_requested() && title.se_mask()==confirm,
          "An unsolicited clock reply replaced the cached refusal");
}

void check_focus_taps() {
    WindowsKeyboard keys;
    WindowsButtonLatch input;
    const auto sample=[&](unsigned pad) { return input.Read(keys,pad); };
    const auto tap=[&] { keys.Press(VK_RETURN,0); keys.Release(VK_RETURN,0); };
    const auto circle=MapXInputGamepad(XINPUT_GAMEPAD_B,0,0).buttons;
    auto title=title_controls(false);
    title.Advance(sample(circle));
    for (unsigned i=0;i<100;++i) title.Advance(sample(circle));
    check(title.panel()==2 && title.interactive() && !title.selection_in_progress(),
          "Held title confirmation entered the character selection twice");
    tap();
    title.Advance(sample(circle));
    keys.Press(VK_RETURN,0);
    title.Advance(sample(0));      // Release pad B while Return stays down.
    title.Advance(sample(circle));
    keys.Release(VK_RETURN,0);
    title.Advance(sample(circle)); // Release Return while B stays down.
    check(!title.selection_in_progress(),"Overlapping buttons retriggered the carousel");

    // Lose and regain focus before the next game update. Pad B is still
    // physically held, but the new Return tap must select the actor once.
    input.Reset(keys);
    tap();
    title.Advance(sample(circle));
    check(!title.selection_in_progress(),"Missing release after focus changed");
    title.Advance(sample(circle));
    check(title.selection_in_progress() && title.se_mask()==(1u<<3),
          "Fresh Return was lost after a held pad confirmation");
    check(!sample(circle) && !sample(0),"Held pad escaped before neutral");

    RoomMenu menu;
    menu.Open(0);
    for (unsigned i=0;i<9;++i) menu.Step(sample(0));
    menu.Step(sample(circle)); // Last opening update sees B but cannot act.
    input.Reset(keys);
    tap();
    menu.Step(sample(circle));
    check(menu.effects().empty(),"Post-focus tap skipped the release frame");
    menu.Step(sample(circle));
    check(menu.effects()==std::vector<unsigned>{4,14},"Fresh menu confirmation was lost");
    for (unsigned i=0;i<9;++i) check(!menu.Step(sample(circle)),"Menu closed early");
    check(menu.Step(sample(circle))==0 && !menu.active(),"Wrong menu selection after focus");

    check(!sample(0) && sample(circle)==circle,"Neutral did not rearm the pad");
    input.Reset(keys);
    tap();
    check(!sample(circle),"Expected a release before the new tap");
    input.Reset(keys);
    check(!sample(circle),"A delayed tap survived another focus loss");
    keys.Press(VK_ESCAPE,0);
    keys.Release(VK_ESCAPE,0);
    check(sample(circle)==0x4000 && !sample(circle),"A different quick tap was delayed or repeated");
}

void check_menu_input() {
    check_focus_taps();
    check_delayed_clock_reply();
    constexpr unsigned up=0x10, down=0x40, circle=0x2000;
    const auto fresh=title_controls(false), loaded=title_controls(true);
    unsigned cases=0, moved=0, confirmed=0, conflicts=0;
    for (unsigned choice=1;choice<=3;++choice) {
        std::array<std::string,2> rows;
        for (unsigned d=0;d<3;++d) for (unsigned u=0;u<3;++u) for (unsigned press=0;press<2;++press) {
            auto title=choice==1?fresh:loaded;
            const auto held=(d==2?down:0u)|(u==2?up:0u);
            // The first sample of a ten-sample hold moves one row.
            if (choice!=1 && (held ? choice==2 : choice==3)) {
                title.Advance(down);
                title.Advance(0);
            }
            if (held) for (unsigned i=0;i<10;++i) title.Advance(held);
            check(title.menu_variant()==choice,"Hold entered the wrong option");
            const auto buttons=(d?down:0u)|(u?up:0u)|(press?circle:0u);
            title.Advance(buttons);
            // 312DC checks Down first. 313B0 consumes a changed row before
            // 313D4 can act on Circle, even if both edges arrived together.
            const bool move=choice!=1 && (d ? choice==2 || d==1 : u && (choice==3 || u==1));
            const bool accept=press && !move;
            const unsigned cue=move?64u:accept?(choice==1?17u:16u):0u;
            const bool leaving=accept && choice!=3;
            const bool ok=title.menu_variant()==(move?5-choice:choice) &&
                    title.overwrite_requested()==(accept && choice==3) &&
                    title.bgm_fade_requested()==leaving && title.interactive()!=leaving &&
                    title.se_mask()==cue && !title.clock_notice_requested();
            if (!ok) std::cerr << "Menu mismatch " << choice << ' ' << d << ' ' << u << ' ' << press
                               << " got " << title.menu_variant() << " cue " << title.se_mask() << '\n';
            conflicts+=!ok;
            rows[press]+=title.menu_variant()!=choice ? 'M' : title.overwrite_requested() ? 'P' :
                         title.bgm_fade_requested() ? (choice==1?'N':'C') : '.';
            ++cases;
            moved+=move;
            confirmed+=accept;
        }
        std::cout << "Title priority menu " << choice << ' ' << rows[0] << ' ' << rows[1] << '\n';
    }
    std::cout << "Title menu inputs " << cases << " moves " << moved << " actions " << confirmed
              << " conflicts " << conflicts << '\n';
    check(!conflicts,"Select Menu button priority");
}

void check_returning_players() {
    // Exercise the real title owner independently of the completed Toro
    // slot used in game-readoption. Dates straddle the BCD century carry.
    struct Saved { unsigned date; int year, month, day, sign; };
    constexpr Saved cases[] {
        {0x00800229,1980,2,29,11}, {0x00991231,1999,12,31,9},
        {0x01000229,2000,2,29,11}, {0x01010321,2001,3,21,0},
        {0x01240922,2024,9,22,5}
    };
    constexpr unsigned down=0x40, right=0x20, circle=0x2000;
    for (unsigned from=0;from<5;++from) {
        const auto& d=cases[from];
        AcceptedProfile player{};
        player.actor=from;
        player.packed_birthday=d.date;
        player.gender=1+int(from%2);
        player.blood=int(from%4);
        check(player.nickname.Assign("RIN") && player.player.Assign("AKI") && player.phone.Assign("123"),
              "Returning profile text");
        auto menu=title_controls(true);
        menu.RestoreSavedFields(player);
        menu.Advance(down); menu.Advance(0); menu.Advance(circle);
        check(menu.overwrite_requested(),"Returning player has no replacement choice");
        menu.FinishOverwrite(true);
        for (unsigned n=0;n<100;++n) menu.Advance(0);
        check(menu.panel()==2 && menu.interactive() && menu.selected_actor()==from && menu.actor_x(from)==0.f,
              "30DE4 did not center the saved companion");
        unsigned targets=0;
        for (unsigned step=0;step<5;++step) {
            const unsigned to=(from+step)%5;
            auto next=menu;
            check(next.selected_actor()==to && next.actor_x(to)==0.f,"Replacement selection");
            next.Advance(circle);
            for (unsigned n=0;n<300 && !next.nickname_requested();++n) next.Advance(0);
            check(next.panel()==3 && next.nickname_requested(),"Missing replacement keyboard");
            next.FinishNickname(true);
            for (unsigned n=0;n<180 && !next.confirmation_requested();++n) next.Advance(0);
            check(next.panel()==4 && next.confirmation_requested() && next.profile_present_mask()==127 &&
                  next.active_profile_row()==0 && next.gender_value()==player.gender &&
                  next.blood_value()==player.blood && next.year()==d.year && next.month()==d.month &&
                  next.day()==d.day && next.zodiac()==d.sign && next.selected_actor()==to,
                  "Replacement did not carry all saved player fields to confirmation");
            targets |= 1u<<next.selected_actor();
            menu.Advance(right);
            for (unsigned n=0;n<40;++n) menu.Advance(0);
        }
        check(targets==31,"Missing replacement character");
        std::cout<<"Replacement choices from "<<from<<" targets "<<targets<<" year "<<d.year
                 <<" month "<<d.month<<" day "<<d.day<<" sign "<<d.sign<<'\n';
    }
}

void check_carousel_input() {
    constexpr unsigned right=0x20, left=0x80, circle=0x2000, cross=0x4000;
    auto ready=title_controls(false);
    ready.Advance(circle);
    for (unsigned n=0;n<100;++n) ready.Advance(0);
    unsigned cases=0, moved=0, accepted=0, back=0, conflicts=0;
    for (unsigned actor=0;actor<5;++actor) {
        check(ready.panel()==2 && ready.interactive() && ready.selected_actor()==actor &&
              ready.actor_x(actor)==0.f,"Carousel input setup");
        std::string row;
        for (unsigned bits=0;bits<16;++bits) {
            auto title=ready;
            title.Advance((bits&1?right:0u)|(bits&2?left:0u)|(bits&4?circle:0u)|(bits&8?cross:0u));
            // 3199C, 31A84, 31AC0 and 31ACC, in that order.
            const unsigned selected=(actor+(bits&1?1u:bits&2?4u:0u))%5;
            const bool move=actor!=selected;
            const bool confirm=!move && (bits&4);
            const bool leave=bits==8;
            const unsigned cue=move?4u:confirm?8u:leave?32u:0u;
            if (confirm) {
                auto uninterrupted=ready;
                uninterrupted.Advance(0);
                const auto& pose=title.actor(actor);
                check(pose.motion==3 && !pose.time && pose.blend_remaining==1280 &&
                      pose.dance_time==uninterrupted.actor(actor).time,"Lost outgoing carousel pose");
            }
            const bool ok=title.selected_actor()==selected && title.se_mask()==cue &&
                    title.selection_in_progress()==confirm && title.bgm_fade_requested()==leave &&
                    title.interactive()!=leave;
            if (!ok) std::cerr << "Carousel mismatch " << actor << ' ' << bits << " got "
                               << title.selected_actor() << " cue " << title.se_mask() << '\n';
            conflicts+=!ok;
            row+=title.selection_in_progress() ? 'A' : title.bgm_fade_requested() ? 'B' :
                 title.selected_actor()==actor ? '.' : title.selected_actor()==(actor+1)%5 ? 'R' : 'L';
            ++cases;
            moved+=move;
            accepted+=confirm;
            back+=leave;
        }
        std::cout << "Title priority carousel " << actor << ' ' << row << '\n';
        ready.Advance(right);
        for (unsigned i=0;i<16;++i) ready.Advance(0);
    }
    check(ready.selected_actor()==0 && ready.actor_x(0)==0.f,"Carousel wrap");
    std::cout << "Title carousel inputs " << cases << " moves " << moved << " confirm " << accepted
              << " cancel " << back << " conflicts " << conflicts << '\n';
    check(!conflicts,"Carousel button priority");
}

void check_empty_slot_space(const Path& root) {
    constexpr std::uintmax_t enough=800u*1024u;
    constexpr unsigned circle=0x2000, cross=0x4000, right=0x20, down=0x40;
    constexpr unsigned confirm=1u<<4, open=1u<<10, close=1u<<11;
    unsigned cold=0, prompts=0, arrivals=0;
    struct Probes { std::uintmax_t first, second; };
    constexpr Probes cases[]{
        {enough,enough-1},{enough,enough},{enough,enough+1},{enough,0},
        {enough,std::uintmax_t{1}<<32},{enough-1,enough},{0,enough-1},
    };
    for (const auto& [first,bytes] : cases) {
        unsigned probes=0;
        auto instance=std::make_unique<BootToDisplay>([&](const Path& location) {
            check(location==root && probes<2,"Wrong storage probe");
            return ++probes==1 ? first : bytes;
        });
        auto& boot=*instance;
        const std::array<std::uint8_t,16> date{0xea,7,11,0,20,0,12};
        check(boot.Initialize() && boot.InitializeClock(date,168) &&
              boot.MountDataArchive(root/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
              boot.PrepareTitle() && probes==1,"Free space stopped boot");
        const auto& title=boot.Title();
        const auto step=[&](unsigned buttons=0) {
            check(boot.AdvanceTitle(buttons) && !boot.SaveReadBoundary(),"Free space stopped the title");
        };
        const auto settle=[&](unsigned panel) {
            for (unsigned i=0;i<620 && !(title.panel()==panel && title.interactive());++i) step();
            check(title.panel()==panel && title.interactive(),"Storage route did not reach the requested panel");
            for (unsigned i=0;i<24;++i) step();
        };
        check(title.boot_notice_requested()==(first<enough),"Wrong first storage decision");
        const unsigned prior_cold=cold, prior_menu=prompts;
        if (first<enough) {
            step(circle);
            step(circle);
            check(boot.RequestedEffects()==open,"First notice did not open");
            for (unsigned i=0;i<330;++i) step(circle);
            check(title.frame()==0 && title.panel()==5 && title.boot_notice_requested() &&
                  !title.bgm_requested() && probes==1,"Logos or title started under the first notice");
            check_space_text(boot);
            ++cold;
            step(cross);
            step();
            check(title.boot_notice_requested(),"Cross dismissed the first notice");
            step(circle);
            check(boot.RequestedEffects()==(confirm|close),"First notice confirmation");
            for (unsigned i=0;i<20 && title.boot_notice_requested();++i) step();
            check(!title.space_notice_requested() && !boot.RequestedEffects() && probes==1 &&
                  title.panel()==5 && title.frame()==0,"First notice entered the carousel");

            // The same 319 reference RGB images as game-logo-sequence, in
            // order on the live boot buffers even after a long warning.
            core::Sha256 sequence;
            std::vector<std::uint32_t> screen;
            std::vector<std::uint8_t> rgb(480*272*3);
            for (unsigned i=1;i<=319;++i) {
                step();
                check(title.frame()==i && title.panel()==5 && probes==1 &&
                      boot.Screen().CopyPixels(screen) && screen.size()==480u*272u,"Interrupted opening");
                auto dst=rgb.begin();
                for (auto pixel:screen) {
                    *dst++=std::uint8_t(pixel>>16);
                    *dst++=std::uint8_t(pixel>>8);
                    *dst++=std::uint8_t(pixel);
                }
                const auto digest=core::sha256(rgb.data(),rgb.size());
                sequence.update(digest.data(),digest.size());
            }
            check(core::hex_digest(sequence.digest())==
                  "11eb58db8aa3028a161138fb59546362c89d96b2157f5606fc685702ba27120d",
                  "First notice leaked into the opening sequence");
        }
        const auto choose=[&] {
            settle(0);
            check(probes==2 && !title.space_notice_requested(),"Missed the independent menu read");
            step(down);
            step();
            check(title.menu_variant()==1 && !boot.RequestedEffects(),"Continue appeared in an empty installation");
            step(circle);
            if (bytes<enough) {
                check(boot.RequestedEffects()==confirm && title.space_notice_requested() &&
                      !title.bgm_fade_requested(),"Missing storage notice or early exit");
                step(circle);
                check(boot.RequestedEffects()==open,"Notice opening sound");
                for (unsigned i=0;i<16;++i) step(circle);
                check(title.space_notice_requested() && title.panel()==0,"Held confirm dismissed the notice");
                check_space_text(boot);
                ++prompts;
                step(cross);
                step(right|circle);
                check(title.space_notice_requested() && !boot.RequestedEffects(),"Hidden choice accepted input");
                step();
                step(circle);
                check(boot.RequestedEffects()==(confirm|close),"Storage notice did not accept fresh confirm");
                for (unsigned i=0;i<20 && title.space_notice_requested();++i) step();
                check(!title.space_notice_requested() && boot.RequestedEffects()==1u &&
                      title.bgm_fade_requested(),"Storage notice did not return to selection");
            } else {
                check(!title.space_notice_requested() && boot.RequestedEffects()==(confirm|1u) &&
                      title.bgm_fade_requested(),"At least 800 KiB must allow direct selection");
            }
            settle(2);
            check(!title.replacing_slot() && !title.overwrite_requested() && !title.clock_notice_requested() &&
                  !title.title_complete() && probes==2 && !std::filesystem::exists(root/"savedata"),
                  "New selection used a slot operation");
            ++arrivals;
        };
        choose();
        const unsigned first_prompts=prompts-prior_menu;
        // On one route compare the same dance tick with and without confirmation.
        // Toro's face uses material 1 at both endpoints. His arms change pose.
        const bool compare_pose=first==enough && bytes==enough;
        const auto dance_until=[&](unsigned time) {
            for (unsigned i=0;i<200 && title.actor(0).time!=time;++i) step();
            check(title.panel()==2 && title.interactive() && title.selected_actor()==0 &&
                  title.actor(0).motion==2 && title.actor(0).time==time,"Missing Toro dance pose");
        };
        std::vector<std::uint32_t> dance;
        if (compare_pose) {
            dance_until(16000);
            check(boot.Screen().CopyPixels(dance) && dance.size()==480u*272u,"Dance scanout");
        }
        // 30E70 resets the profile when returning from the carousel.
        // On the same mounted volume the last status at +128 still applies.
        step(cross);
        check(boot.RequestedEffects()==(1u<<5),"Carousel did not take Back");
        choose();
        const unsigned repeated=prompts-prior_menu-first_prompts;
        check(first_prompts==repeated,"Back changed the media result");
        // Use the ordinary menu and renderer for one simultaneous
        // confirm/cancel pair, in addition to the per-actor control test.
        if (compare_pose) dance_until(15840); // Advance updates the outgoing DAK before Circle.
        step(compare_pose ? circle|cross : circle);
        check(title.selection_in_progress() && title.se_mask()==(1u<<3),"Missing carousel confirmation");
        if (compare_pose) {
            const auto changed=[](const auto& a,const auto& b) {
                unsigned count=0;
                for (unsigned y=30;y<240;++y) for (unsigned x=120;x<360;++x) {
                    const auto i=y*480+x;
                    count+=a[i]!=b[i];
                }
                return count;
            };
            std::vector<std::uint32_t> previous,current;
            unsigned initial=0,smallest=480*272;
            for (unsigned tick=0;tick<=8;++tick) {
                if (tick) step();
                const auto& pose=title.actor(0);
                check(pose.motion==3 && !pose.time && pose.blend_remaining==1280-160*tick &&
                      boot.Screen().CopyPixels(current) && current.size()==dance.size(),"Selection scanout");
                if (!tick) initial=changed(dance,current);
                else smallest=std::min(smallest,changed(previous,current));
                previous.swap(current);
            }
            const auto total=changed(dance,previous);
            // Re-normalizing the initial rotations may move individual raster samples.
            check(total>256 && initial*8<total && smallest>initial,"Selection pose snapped or stalled");
            step();
            check(title.actor(0).time==160,"Selection clock after blending");
        }
        for (unsigned i=0;i<240 && !title.nickname_requested();++i) step();
        check(title.nickname_requested() && title.panel()==3 && probes==2 &&
              !std::filesystem::exists(root/"savedata"),"Did not reach the nickname keyboard");
        std::cout << "Title capacity bytes " << first << ' ' << bytes
                  << " probes " << probes << " prompts " << cold-prior_cold << ' ' << first_prompts
                  << ' ' << repeated << " panel " << title.panel() << '\n';
    }
    check(cold==2 && prompts==6 && arrivals==14,"Incomplete title space cases");
    std::cout << "Title storage boot " << cold << " logos 319 menu " << prompts
              << " strokes 2369 selections " << arrivals << '\n';
}

void check_editor_input(const Path& root) {
    for (unsigned i=0;i<4;++i) {
        const auto mask=SoftkeyDirections::masks[i];
        for (unsigned start=1;start<=37;++start) {
            SoftkeyDirections keys;
            SoftkeyDirections::Samples samples{};
            samples.fill(start);
            keys.Open(mask,samples);
            for (unsigned step=0;step<18;++step) {
                const auto moves=keys.Read(mask);
                const auto held=start+step;
                check(moves[i]==(held>=10 && held%2==0),"Repeat lost across owner change");
            }
            keys.Read(0);
            check(keys.Read(mask)[i],"Fresh press lost across owner change");
        }
    }
    NicknameEditor keys;
    std::string error;
    check(keys.Load(root/"assets/game/title",error),"Could not load keyboard tables");
    keys.OpenPhone("",0x40);
    for(unsigned frame=1;frame<=9;++frame) {
        keys.Step(0x40);
        check(keys.editing()==(frame==9) && !keys.se_mask(),"Cursor moved during the opening clip");
    }
    keys.Step(0x40);
    const bool repeat=keys.se_mask()==(1u<<6);
    keys.Step(0);
    keys.Step(0x2000);
    const auto first=keys.text();
    keys.OpenPhone("",0);
    for(unsigned frame=0;frame<9;++frame) keys.Step(0);
    keys.Step(0x40);
    keys.Step(0x60);
    const bool blocked=!keys.se_mask();
    keys.Step(0);
    keys.Step(0x2000);
    std::cout<<"Opening hold "<<first<<" repeat "<<repeat<<" second key "<<keys.text()<<" blocked "<<blocked<<'\n';
    check(repeat && first=="8" && blocked && keys.text()=="8","Input age or direction priority diverged in the phone editor");
    for(unsigned start=1;start<=10;++start) {
        keys.OpenPhone("",0);
        for(unsigned n=1;n<start;++n) keys.Step(0);
        for(unsigned n=0;n<16;++n) {
            keys.Step(0x40);
            // Row one advances to two, three and four. Repeating down
            // against the last row cannot wrap it back to the top.
            const bool fresh=start==10;
            const bool moved=(fresh&&n==0) || n==10 || n==12 || (!fresh&&n==14);
            check(keys.se_mask()==(moved?1u<<6:0),"Unexpected repeat in a keypad clip");
        }
        keys.Step(0);
        keys.Step(0x40); // new press wraps to row 0
        keys.Step(0);
        keys.Step(0x2000);
        check(keys.text()=="2","A fresh press did not wrap after a held edge");
    }
    for(bool player:{true,false}) {
        if(player) keys.OpenPlayer(0);
        else keys.Open(0,0);
        const auto initial=keys.text();
        for(unsigned n=0;n<9;++n) keys.Step(0);
        keys.Step(0x2000);
        for(unsigned n=0;n<3;++n) keys.Step(0);
        check(keys.choosing_kana(),"Missing kana group");
        keys.Step(0x40);
        keys.Step(0x60);
        keys.Step(0);
        keys.Step(0x2000);
        check(!keys.choosing_kana() && keys.text()==initial+"\x83\x69",
              "Held down failed to shield a second direction in the kana picker");
        // Reopen after a second-row commit, then after a second-column cancel.
        for(unsigned pass=0;pass<2;++pass) {
            keys.Step(0);
            keys.Step(0x2000);
            check(keys.choosing_kana() && keys.se_mask()==(1u<<4),"Picker reset replaced the select cue");
            for(unsigned n=0;n<3;++n) keys.Step(0);
            keys.Step(0x20);
            check(keys.se_mask()==(1u<<6),"Missing picker movement cue");
            keys.Step(0);
            keys.Step(0x4000);
            check(!keys.choosing_kana() && keys.se_mask()==(1u<<5),"Wrong picker cancel cue");
        }
        keys.Step(0);
        keys.Step(0x4000);
        check(keys.text()==initial && keys.se_mask()==(1u<<7),"Cross did not erase the committed kana");
    }
    std::cout<<"Profile keyboard opening 10 phone 2 kana 2\n";
}

void check_reveal(const Display& display, unsigned frame) {
    // Recorded original bounds, in LCD coordinates with exclusive right and bottom.
    struct Sample { unsigned frame, left, top, right, bottom; };
    static constexpr Sample samples[] = {
        {360,480,272,0,0}, {361,212,108,267,163}, {365,175,71,304,200},
        {370,129,25,350,246}, {375,83,0,396,272}, {380,37,0,442,272}, {400,0,0,480,272},
    };
    for (const auto& sample : samples) {
        if (sample.frame != frame) continue;
        std::vector<std::uint32_t> scanout;
        check(display.CopyPixels(scanout), "No reveal scanout");
        unsigned left=480, top=272, right=0, bottom=0;
        for (unsigned y=0; y<272; ++y) {
            for (unsigned x=0; x<480; ++x) {
                if (!(scanout.at(480*y+x) & 0xffffff)) continue;
                left=std::min(left,x);
                top=std::min(top,y);
                right=std::max(right,x+1);
                bottom=std::max(bottom,y+1);
            }
        }
        std::cout << "Reveal " << frame << " bounds " << left << ' ' << top << ' ' << right << ' ' << bottom << '\n';
        check(left==sample.left && top==sample.top && right==sample.right && bottom==sample.bottom,
              "Unexpected title reveal");
    }
}

void test_transition(StartupCoordinator& session, BootToDisplay& boot, const Path& root) {
    TitleBgm music(session, root / "assets/audio");
    TitleEffects effects(root / "assets/audio");
    check(music.Prepare(0) && music.Prepare(1) && !music.Playing(), "Track preparation or initial silence");
    std::array<unsigned,2> submissions{};
    unsigned played = 0;
    check(boot.TitleFrame() == 0, "Startup handed off after the first frame");
    for (unsigned display = 37; display <= 620; ++display) {
        const auto buttons = display >= 512 && display < 515 ? 0x2000u : 0u;
        check(boot.AdvanceTitle(buttons, effects.CharacterVoicePlaying()), "Title advance");
        check_reveal(boot.Screen(), display);
        const auto sounds = boot.RequestedEffects();
        for (int sequence : {4,0,1,2,3,5,6,7,8,9,10,11}) {
            if (sounds & (1u << sequence)) {
                check(effects.Play(sequence), "Title sound did not play");
                played |= 1u << sequence;
            }
        }
        if (boot.Title().bgm_fade_requested()) check(music.FadeOut(), "Menu music fade");
        const int bank = boot.RequestedMusic();
        if (bank >= 0) {
            std::cout << "Music " << bank << " at display " << display << '\n';
            check(bank <= 1 && submissions[bank] == 0, "Unexpected or repeated title music");
            check(music.Start(bank) && music.Playing(), "Requested music did not start");
            submissions[bank] = display;
        }
        check(music.DuckForCharacter(boot.Title().duck_bgm()), "Character mix");
        if (display < 393) check(!music.Playing(), "Playback before title request");
        if (display == 510) check(boot.Title().panel() == 0 && boot.Title().interactive(), "Select Menu");
    }
    check(submissions == std::array<unsigned,2>{393,585}, "Unexpected title or guide event");
    check(played && music.Playing() && boot.Title().panel() == 2 && boot.Title().interactive(),
          "Pokepi selection with music and confirmation sound");
    music.Stop();
    check(!music.Playing(), "Track remains active");
    // Start holding Down during the panel transition. Keep it held until
    // the keyboard has had time to move from row 1 to the last row.
    constexpr auto down=0x40u, move=1u<<6;
    check(boot.AdvanceTitle(0x2000),"Character selection failed");
    unsigned samples=0;
    for(unsigned n=0;n<240 && !boot.Title().nickname_requested();++n) {
        const auto& title=boot.Title();
        const bool held=title.panel()==3 && title.panel_ticks()>=1;
        samples+=held;
        check(boot.AdvanceTitle(held?down:0),"Nickname transition stopped");
    }
    check(boot.Title().nickname_requested() && samples>10 && (boot.RequestedEffects()&(1u<<10)),
          "Missing transition to the nickname editor");
    unsigned moves=0, expected=0, row=1;
    for(unsigned n=1;n<=19;++n) {
        check(boot.AdvanceTitle(down),"Nickname update failed");
        if(boot.RequestedEffects()&move) moves|=1u<<n;
        if(n>=10 && row<4 && (samples+n-1)%2==0) {
            expected|=1u<<n;
            ++row;
        }
    }
    std::cout<<"Nickname transition held "<<samples<<" moves "<<moves<<" expected "<<expected<<'\n';
    check(row==4 && moves==expected,"Nickname transition reset the direction age");
}
}

#include "room_effect_voice_test.inc"
#include "room_music_bank_test.inc"
#include "room_null_queue_test.inc"
#include "room_audio_frame_test.inc"

int wmain(int argc, wchar_t** argv) try {
    using namespace dokodemo;
    using namespace std::chrono_literals;
    const bool voices = argc == 3 && std::wstring_view(argv[2]) == L"--effect-voices";
    const bool music = argc == 3 && std::wstring_view(argv[2]) == L"--music-banks";
    const bool frame = argc == 3 && std::wstring_view(argv[2]) == L"--audio-frame";
    const bool rotation = argc == 3 && std::wstring_view(argv[2]) == L"--music-rotation";
    check((argc == 2 || voices || music || frame || rotation) && audio::Win32Player::UsesNullOutput(),
          "Need the null audio backend and game directory");
    const Path root = std::filesystem::canonical(argv[1]);
    check(!std::filesystem::exists(root / "savedata"), "Use a fresh install for the title test");
    if (argc==2) check_menu_input();
    if (argc==2) check_carousel_input();
    if (argc==2) check_returning_players();
    if (argc==2) check_empty_slot_space(root);
    if (argc==2) check_editor_input(root);
    if (voices) {
        CheckNullQueue();
        std::cout << "Null queue unavailable 3 refused 5 generations 5 paused 1 resumed 1\n";
        gameplay::TitleEffectTests::Run(root / "assets/audio");
        return 0;
    }
    const auto decoder = root / "decoder";
    StartupRuntimeOptions options{(root / "assets/iso").wstring()};
    options.atrac_decoder_factory = audio::LoadFfmpegAtracDecoder(
        decoder / "avcodec-63-2756d4fffb772585dcdece87427716a4.dll",
        decoder / "avutil-61-e540ec7976bbd26a4a94dc737be3001c.dll");
    StartupRuntimeStatus status;
    auto session = StartupCoordinator::Create(options, status);
    check(session && status && session->Start(), "Startup worker");
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (!session->BootDisplay() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(2ms);
    auto boot = session->BootDisplay();
    check(bool(boot), "Boot timeout");
    if (rotation) gameplay::RoomAudioFrameTests::Rotate(*session, root);
    else if (frame) CheckRoomAudioFrame(*session, *boot, root);
    else if (music) gameplay::TitleMusicTests::Run(*session, root / "assets/audio");
    else test_transition(*session, *boot, root);
    check(bool(session->Close()) && !std::filesystem::exists(root / "savedata"), "Shutdown");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
