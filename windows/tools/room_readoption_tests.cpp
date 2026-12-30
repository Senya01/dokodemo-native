// Keep replacement and departed-room startup on their own test stack.
#include "gameplay/boot_to_display.h"
#include "gameplay/profile_date.h"
#include "gameplay/retail_save_slot.h"
#include "gameplay/retail_slot_files.h"
#include "gameplay/room_save_owners.h"
#include "gameplay/room_memories.h"
#include "gameplay/room_options.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

#include "room_departed_check.inc"
#include "room_memories_test.inc"

int CheckReplacementSlot(const std::filesystem::path& install,const std::filesystem::path& source) {
    using namespace dokodemo::gameplay;
    namespace fs=std::filesystem;
    constexpr unsigned circle=0x2000, cross=0x4000, right=0x20, down=0x40;
    // Enter with a direction already down. Both the cursor and the
    // slider wait for the repeat due on the first or second active frame.
    std::array<std::string,2> first_option;
    for (unsigned count=1;count<=37;++count) {
        for (auto mask:{down,right}) {
            DirectionRepeats room;
            for (unsigned n=0;n<count;++n) room.Tick(mask);
            RoomOptions options;
            options.RestoreValues({2,3,3});
            options.Open(mask,room.samples());
            for (unsigned n=0;n<10;++n) options.Step(mask,n==9);
            Require(options.interactive() && options.cursor()==0 && options.values()[0]==2,
                    "Option changed during its opening");
            for (int n=0;n<2;++n) {
                options.Step(mask,true);
                const int moved=n || !(count%2);
                Require(options.cursor()==(mask==down ? moved:0) &&
                        options.values()[0]==2+(mask==right ? moved:0),
                        "Missed a repeat at the Options transition");
                if (!n) {
                    const bool changed=options.cursor()!=0 || options.values()[0]!=2;
                    first_option[mask==right].push_back(changed?'1':'2');
                }
            }
            for (unsigned i=0;i<48;++i) options.Step(mask,true);
            Require(mask==down ? options.cursor()==2 : options.values()[0]==4,
                    "A held direction wrapped in Options");
            options.Step(0,true);
            options.Step(cross,true);
            Require(options.closing() && options.values()==std::array<int,3>{2,3,3},
                    "Cancelling Options failed to undo a held slider");
        }
    }
    for (unsigned i=0;i<first_option.size();++i)
        std::cout<<"First move options "<<i<<' '<<first_option[i]<<'\n';
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(fs::canonical(install)!=fs::canonical(source.parent_path().parent_path()) &&
            !fs::exists(slot.parent_path()),"Replacement test needs its own installation");
    const auto original_bytes=ReadRetailSlot(source);
    // Each profile owns 68,432 bytes. Construct the four decoded fixtures
    // directly on the heap so the test leaves stack space for the title loop.
    const auto empty=std::make_unique<RetailSaveProfile>();
    const auto decode=[&](const std::vector<std::uint8_t>& bytes) {
        return std::unique_ptr<RetailUtilityContents>(
            new RetailUtilityContents(DecodeRetailUtilityRequest(bytes,*empty)));
    };
    const auto original_owner=decode(original_bytes);
    auto& original=*original_owner;
    auto old=RoomSaveOwners::FromActorGraph(original.actor);
    Require(old.progression_words[0].children.at(0).word==0x20000000u &&
            (old.progress_flags[0].children.at(0).word&7)==7u,"Expected a completed stay");
    auto& old_rows=old.dictionary.children.at(0).children;
    const auto row_fields=[](const KscSaveValue& row) -> const std::vector<KscSaveValue>& {
        return row.children.at(0).children;
    };
    const auto& word=row_fields(old_rows.at(163));
    Require(original.profile.ReadProfile().actor==0 && !word.at(1).text.empty() && !word.at(2).text.empty() &&
            original.profile.MainDiaryCount()>0,"Expected a departed Toro fixture with a real lesson and diary");
    // This controlled record exercises all 30 fields of the inherited friend row.
    // No exchange session is implied by how the fixture was prepared.
    auto friend_record=old_rows.at(600);
    auto& card=friend_record.children.at(0).children;
    // The receipt path clears the sender's own-card bit.
    card.at(0).word&=~2u;
    card.at(1)={0x50000000u,"FRIEND",{}};
    card.at(2)={0x50000000u,"\x82\xd3\x82\xea\x82\xf1\x82\xc7",{}};
    card.at(11).word=0x20000003u;
    card.at(21)={0x50000000u,"POKEPI",{}};
    card.at(25)={0x50000000u,"456",{}};
    old_rows.at(601)=friend_record;
    const auto report=[](const char* stage,const BootToDisplay& state) {
        const auto values=state.Options().values;
        std::cout<<"Title options "<<stage<<" text "<<values[0]<<" effects "<<values[1]
                 <<" music "<<values[2]<<std::endl;
    };
    constexpr std::array<int,3> inherited{3,2,1}, muted{3,0,0};
    original.profile.SetOptions(inherited);
    const auto staged=BuildRetailUtilityRequest(original.profile,old.ToActorGraph());
    auto calendar=original.profile.SavedAt();
    AdvanceTestDate(calendar);
    const auto prepare=[&](BootToDisplay& boot) {
        std::array<std::uint8_t,16> date{};
        for (unsigned i=0;i<6;++i) {
            date[2*i]=std::uint8_t(calendar[6-i]);
            date[2*i+1]=std::uint8_t(calendar[6-i]>>8);
        }
        Require(boot.Initialize() && boot.InitializeClock(date,168) &&
                boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") && boot.PrepareTitle(),
                boot.SaveReadBoundary()?boot.SaveReadBoundary():"Replacement slot could not start");
    };
    // Observe both real Robo entries without tying the wipe to the first ASC.
    int room_update=-1, entry_bank=-1;
    const auto step=[&](BootToDisplay& boot,unsigned buttons=0) {
        if (!boot.AdvanceTitle(buttons))
            throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Replacement update failed");
        if (room_update>=0) {
            if (!room_update) entry_bank=boot.PreloadMusic();
            Require(boot.Title().title_complete() && entry_bank>=9 && entry_bank<=13 &&
                    !boot.Title().bgm_fade_requested() && !boot.SceneMusicFade() &&
                    boot.PreloadMusic()==(room_update==0 ? entry_bank : -1) &&
                    boot.RequestedMusic()==(room_update==35 ? entry_bank : -1),
                    "Robo room music did not follow its first wipe");
            if (++room_update==37) room_update=-1;
        }
    };
    // The title reads the mounted slot again, independently of the initial probe.
    {
        auto fresh=std::make_unique<BootToDisplay>();
        prepare(*fresh);
        Require(fresh->Options().values==std::array<int,3>{2,3,3},"Unexpected options without a slot");
        report("empty",*fresh);
        WriteRetailSlot(slot,install,staged);
        for (unsigned i=0;i<670 && fresh->Title().menu_variant()!=2;++i) step(*fresh);
        Require(fresh->Title().menu_variant()==2 && fresh->Options().values==inherited,
                "The title ignored options from a newly mounted slot");
        report("mounted",*fresh);
    }
    // A real completed slot, with a controlled four-character nickname.
    // 31B28 replaces a draft as soon as the chosen character changes.
    // Only returning to the main menu reloads the saved nickname (30E98).
    {
        auto recent=original.profile;
        auto custom=recent.ReadProfile();
        Require(custom.nickname.Assign("RIN0"),"Cannot stage a custom nickname");
        recent.Adopt(custom);
        WriteRetailSlot(slot,install,BuildRetailUtilityRequest(recent,old.ToActorGraph()));
        const auto before=ReadRetailSlot(slot);
        auto draft=std::make_unique<BootToDisplay>();
        prepare(*draft);
        const auto& title=draft->Title();
        const auto wait=[&](unsigned frames) { while (frames--) step(*draft); };
        const auto tap=[&](unsigned key) { step(*draft,key); step(*draft); };
        const auto panel=[&](unsigned n,unsigned settle=18) {
            for(unsigned i=0;i<720 && (!title.interactive() || title.panel()!=n);++i) step(*draft);
            Require(title.interactive() && title.panel()==n,"Nickname draft did not reach the expected panel");
            wait(settle);
        };
        const auto held_choice=[&](unsigned opening_age,bool decline) {
            Require(title.direction_samples()[2]==opening_age,"Unexpected Right hold at title handoff");
            // One prepare tick and ten opening updates precede the first choice.
            for(unsigned i=0;i<11;++i) {
                step(*draft,right);
                Require(draft->RequestedEffects()==(i ? 0u : 1u<<10),"Wrong prompt opening cue");
            }
            if(!opening_age) {
                // Starting on prepare instead of request puts the first repeat one frame later.
                step(*draft,right);
                Require(!draft->RequestedEffects(),"Right moved one frame early in profile confirmation");
            }
            step(*draft,right|circle);
            constexpr unsigned move=1u<<6, accept=(1u<<4)|(1u<<11);
            Require(draft->RequestedEffects()==(decline ? move : accept),
                    "Title confirmation lost Right repeat priority over Circle");
            if(decline) {
                step(*draft); // Release the simultaneous Circle before accepting No.
                tap(circle); wait(16);
            }
        };
        const auto choose_new=[&](bool check_holds=false) {
            panel(0);
            if(title.menu_variant()==2) tap(down);
            Require(title.menu_variant()==3,"Missing replacement choice");
            if(check_holds) {
                for(unsigned prior : {12u,13u}) {
                    for(unsigned i=0;i<prior;++i) step(*draft,right);
                    step(*draft,right|circle);
                    Require(title.overwrite_requested(),"Expected the replacement prompt");
                    held_choice(prior+1,prior==12); // Age 24 moves to No. At 25 Circle accepts Yes.
                    if(prior==12)
                        Require(title.interactive() && title.menu_variant()==3 &&
                                !title.overwrite_requested() && !title.replacing_slot(),
                                "Held Right did not decline replacement");
                }
            } else {
                tap(circle); wait(20);
                Require(title.overwrite_requested(),"Expected a replacement confirmation");
                tap(circle);
            }
            panel(2);
            Require(title.selected_actor()==0 && title.actor_x(0)==0,"Carousel did not start on the saved character");
        };
        const auto edit_cancel=[&](unsigned actor,unsigned expected) {
            for(unsigned i=0;i<90 && (title.selected_actor()!=actor || title.actor_x(actor)!=0);++i) step(*draft);
            Require(title.selected_actor()==actor && title.actor_x(actor)==0,"Wrong character before editing");
            tap(circle); panel(3);
            unsigned erased=0;
            while(draft->BackspaceNickname()) ++erased;
            std::cout<<"Replacement nickname actor "<<actor<<" length "<<erased<<" expected "<<expected<<std::endl;
            Require(erased==expected,"31B28 nickname ownership differs after switching characters");
            tap(0x8000); tap(0x80); tap(0x80); tap(circle); panel(2);
        };
        choose_new(true);
        edit_cancel(0,4); // Same actor, current saved name.
        tap(right); edit_cancel(1,3);
        tap(0x80); edit_cancel(0,2); // Back to Toro's default in this draft.
        tap(cross); choose_new();
        edit_cancel(0,4); // A new draft starts from the saved slot.
        // A complete form keeps its row during review. Leaving via Select
        // Menu discards that draft, including the last selected field.
        const auto open_review=[&](bool on_request) {
            tap(circle); panel(3);
            tap(0x8000); tap(circle); panel(4,0);
            step(*draft,on_request ? right : 0u);
            Require(title.confirmation_requested() && title.profile_present_mask()==127 &&
                    title.active_profile_row()==0,"Missing confirmation or inherited draft cursor");
            held_choice(on_request ? 1u : 0u,true);
        };
        open_review(true);
        tap(0x10);
        Require(title.active_profile_row()==6,"Up did not select the phone row");
        tap(cross); panel(3);
        tap(0x8000); tap(0x80); tap(0x80); tap(circle); panel(2);
        tap(cross); choose_new();
        open_review(false);
        tap(down);
        Require(title.active_profile_row()==1,"Down did not select the saved player name");
        std::cout<<"Visible focus draft mask "<<title.profile_present_mask()<<" down "<<title.active_profile_row()<<std::endl;
        // Abort a player rename with the keyboard's Cancel key. Cross on
        // this keyboard deletes text, while Cross in review goes back.
        const auto hold_key=[&](unsigned key,unsigned frames) {
            for (unsigned i=0;i<frames;++i) step(*draft,key);
        };
        std::vector<std::uint32_t> player_row,restored_row;
        Require(draft->Screen().CopyPixels(player_row) && player_row.size()==480u*272u,"Missing player row");
        step(*draft,circle);
        Require(title.player_name_requested(),"Missing player rename request");
        wait(14);
        Require(draft->EditingProfileText() && draft->BackspaceNickname() && !draft->BackspaceNickname() &&
                draft->CommitNickname("NEW"),"Cannot replace the one saved kana in the draft");
        tap(0x8000); tap(0x80); tap(0x80);
        hold_key(circle,30); // Keep Cancel down through the next Yes/No prompt.
        tap(right); tap(circle); wait(16); // No
        Require(title.interactive() && title.panel()==4 && title.active_profile_row()==1 &&
                title.profile_present_mask()==127 && !draft->EditingProfileText() &&
                draft->Screen().CopyPixels(restored_row) && restored_row==player_row,
                "Cancel changed the visible player name or left review");

        hold_key(cross,96); // Both wipes and the nickname keyboard opening.
        Require(title.panel()==3 && draft->EditingProfileText(),"Back did not reopen the nickname");
        for (unsigned i=0;i<4;++i) Require(draft->BackspaceNickname(),"Held Back deleted the nickname");
        tap(0x8000); tap(0x80); tap(0x80); hold_key(circle,96);
        Require(title.interactive() && title.panel()==2 && !title.selection_in_progress(),
                "Held Cancel selected the companion again");
        tap(right); wait(14);
        Require(title.selected_actor()==1 && title.actor_x(1)==0,"Draft companion did not change");
        tap(cross); hold_key(circle,96); // Circle first pressed during the return wipe.
        Require(title.interactive() && title.panel()==0 && title.menu_variant()==3 &&
                !title.replacing_slot() && !title.overwrite_requested() && title.selected_actor()==0 &&
                title.active_profile_row()==0 && title.profile_present_mask()==127,
                "Select Menu inherited the draft or reopened replacement");
        step(*draft); step(*draft,0x10|circle); step(*draft,circle);
        Require(title.interactive() && title.menu_variant()==2 && !title.clock_notice_requested() &&
                !title.overwrite_requested(),"Changing to Continue also accepted it");
        step(*draft); step(*draft,circle);
        Require(!title.interactive() && title.bgm_fade_requested() && !title.replacing_slot() &&
                title.selected_actor()==0 && !title.title_complete(),"Fresh Continue lost the original companion");
        Require(ReadRetailSlot(slot)==before,"Cancelled nickname edits changed the saved game");
        draft.reset();
        WriteRetailSlot(slot,install,staged);
    }
    CheckDepartedRoom(install);
    const auto prior=ReadRetailSlot(slot);
    const auto old_profile=original.profile.ReadProfile();
    calendar=decode(prior)->profile.SavedAt();
    AdvanceTestDate(calendar);
    calendar[3]=14;
    calendar[2]=5;
    auto boot_owner=std::make_unique<BootToDisplay>();
    auto& boot=*boot_owner;
    prepare(boot);
    Require(boot.Options().values==inherited,"Cold title lost options before the first music request");
    report("cold",boot);
    const auto rest=[&](unsigned ticks) { while (ticks--) step(boot); };
    const auto key=[&](unsigned buttons) { step(boot,buttons); step(boot); };
    const auto until=[&](auto predicate,const char* error,unsigned ticks=750) {
        while (ticks-- && !predicate()) step(boot);
        Require(predicate(),error);
    };
    const auto on_panel=[&](unsigned panel) { return boot.Title().interactive() && boot.Title().panel()==panel; };
    const auto select_menu=[&] { return on_panel(0) && boot.Title().menu_variant()==2; };
    until(select_menu,"Existing slot did not appear in the title menu");
    rest(4);
    key(down);
    const auto open_prompt=[&] {
        Require(boot.Title().menu_variant()==3,"New adoption row did not open");
        key(circle);
        rest(20);
        Require(boot.Title().overwrite_requested() && !boot.Title().replacing_slot(),"Replacement dialog did not own input");
    };
    open_prompt();
    key(right);
    key(circle);
    until([&]{return !boot.Title().overwrite_requested();},"No did not close the replacement confirmation");
    Require(on_panel(0) && boot.Title().menu_variant()==3 && ReadRetailSlot(slot)==prior,
            "Declining replacement changed the selected row or old slot");
    open_prompt();
    key(circle);
    until([&]{return on_panel(2);},"Yes did not open character selection");
    key(cross);
    until([&]{return on_panel(0) && boot.Title().menu_variant()!=1;},
          "Cancel did not restore the two title choices");
    rest(4);
    Require(!boot.Title().replacing_slot() && ReadRetailSlot(slot)==prior,
            "Cancel in character selection modified the slot");
    Require(boot.Options().values==inherited,"Cancelled adoption reset the title options");
    std::cout<<"Replacement No and carousel cancel preserved the authenticated slot"<<std::endl;
    if (boot.Title().menu_variant()==2) key(down);
    open_prompt();
    key(circle);
    until([&]{return on_panel(2);},"Cannot reopen replacement character selection");
    key(right);
    until([&]{return boot.Title().selected_actor()==1 && boot.Title().actor_x(1)==0;},
          "Cannot select Robo after Toro");
    key(circle);
    until([&]{return on_panel(3);},"Cannot open the new nickname editor");
    const auto finish_name=[&] { rest(12); key(0x8000); key(circle); rest(12); };
    finish_name(); // Keep the character's original nickname.
    until([&]{return on_panel(4);},"Cannot open the new profile");
    const auto& form = boot.Title();
    Require(form.profile_present_mask()==127 && form.active_profile_row()==0 &&
            form.gender_value()==old_profile.gender && form.blood_value()==old_profile.blood &&
            form.year()==1980 && form.month()==2 && form.day()==29 && form.zodiac()==11 &&
            old_profile.packed_birthday==0x00800229 && ReadRetailSlot(slot)==prior,
            "342D8 did not carry the existing player and leap day into the replacement form");
    std::cout<<"Replacement fields mask "<<form.profile_present_mask()<<" cursor "<<form.active_profile_row()
             <<" gender "<<form.gender_value()<<" date "<<form.year()<<' '<<form.month()<<' '<<form.day()
             <<" sign "<<form.zodiac()<<" blood "<<form.blood_value()<<std::endl;
    // All seven rows are present. 32184 requests confirmation immediately.
    // Answer No to review, then reopen each editable player field in order.
    auto review_next=[&](unsigned row) {
        rest(24); key(right); key(circle); rest(16);
        key(down);
        Require(on_panel(4) && form.active_profile_row()==row && form.profile_present_mask()==127,
                "No did not return to the completed form or skipped the wrong row");
        key(circle); rest(14);
    };
    review_next(1);
    Require(boot.BackspaceNickname() && !boot.BackspaceNickname() && boot.CommitNickname("NEW"),
            "The player editor did not start with the one saved kana");
    finish_name();
    review_next(2);
    Require(form.gender_list_visible(),"Missing replacement gender list");
    key(circle); rest(16);
    review_next(3);
    for (unsigned i=0;i<3;++i) { key(circle); rest(24); }
    Require(form.year()==1980 && form.month()==2 && form.day()==29 && form.zodiac()==11,
            "Reconfirming the inherited leap day changed it");
    review_next(5);
    Require(form.blood_list_visible(),"Missing replacement blood list");
    key(circle); rest(16);
    review_next(6);
    for (unsigned i=0;i<3;++i) Require(boot.BackspaceNickname(),"Missing inherited telephone digit");
    Require(!boot.BackspaceNickname() && boot.CommitNickname("123"),"Cannot re-enter the telephone number");
    finish_name();
    Require(form.profile_present_mask()==127 && ReadRetailSlot(slot)==prior,
            "Review changed the old slot before adoption");
    rest(24); key(circle);
    until([&]{return form.bgm_fade_requested();},"Missing fade on accepting the new actor");
    Require(form.replacing_slot() && form.selected_actor()==1 && !form.title_complete() &&
            !boot.SceneMusicFade() && boot.PreloadMusic()==-1 && boot.RequestedMusic()==-1,
            "Replacement did not close the active profile before loading Robo");
    for (unsigned i=1;i<36;++i) {
        step(boot);
        Require(!form.title_complete() && !form.bgm_fade_requested() && !boot.SceneMusicFade() &&
                boot.PreloadMusic()==-1 && boot.RequestedMusic()==-1, "Early replacement room music");
    }
    room_update=0;
    step(boot);
    Require(boot.Options().values==inherited,"Replacement did not inherit the live options");
    report("replacement",boot);
    unsigned pressed=0;
    bool contacted=false, closed_bag=false;
    for (unsigned i=0;i<6300 && !boot.RoomActivity().started_command;++i) {
        const auto state=boot.RoomConversation();
        const auto bag=boot.RoomBag();
        unsigned buttons=0;
        if (!pressed && state.invitation_ready && !contacted) { buttons=circle; contacted=true; }
        else if (!pressed && state.option_count) buttons=circle;
        else if (!pressed && bag.list_ready && !closed_bag) { buttons=cross; closed_bag=true; }
        step(boot,buttons);
        pressed=buttons;
    }
    Require(contacted && closed_bag && boot.RoomActivity().started_command && ReadRetailSlot(slot)==prior,
            "New Robo did not finish its introduction or it saved without a request");
    Require(room_update<0,"Replacement did not complete its music handoff");
    const auto open_home_menu=[&](BootToDisplay& current) {
        for (unsigned i=0;i<90 && !current.RoomTeaching().menu_open;++i) {
            step(current,right);
            for (unsigned j=0;j<11;++j) step(current);
        }
        Require(current.RoomTeaching().menu_open && current.RoomTeaching().menu_cursor==0,
                "New room did not open the main menu");
        for (unsigned j=0;j<24;++j) step(current);
    };
    const auto open_notebook=[&](BootToDisplay& current,bool memo) {
        open_home_menu(current);
        const auto press=[&](unsigned buttons) { step(current,buttons); step(current); };
        press(down); press(down);
        Require(current.RoomTeaching().menu_cursor==3,"New room did not select the notebook category");
        press(circle);
        for (unsigned j=0;j<30;++j) step(current);
        if (memo) press(down);
        press(circle);
        const auto ready=[&]{return current.Notebook().list_ready && current.Notebook().resource==(memo?8:9);};
        for (unsigned j=0;j<750 && !ready();++j) step(current);
        Require(ready(),"New room did not open the requested notebook section");
    };
    open_notebook(boot,true);
    key(0x80);
    const auto memo=boot.Notebook();
    Require(memo.row==163 && memo.written==word.at(1).text && memo.reading==word.at(2).text,
            "Replacement lost the old learned word in the live notebook");
    key(cross); rest(70);

    const auto save=[&] {
        open_home_menu(boot); key(0x10); key(circle); rest(30); key(down); key(circle);
        bool written=false;
        for (unsigned i=0;i<250 && !written;++i) {
            for (const auto& event:boot.DepartureEvents()) {
                if (std::string_view(event.name)=="system-save-written") written=true;
                if (std::string_view(event.name)=="system-save-unavailable")
                    throw std::runtime_error(event.text.empty()?"Replacement save failed":event.text.front());
            }
            if (!written) step(boot);
        }
        Require(written,"System menu did not write replacement slot");
    };
    save();
    const auto replacement_bytes=ReadRetailSlot(slot);
    const auto replacement_owner=decode(replacement_bytes);
    const auto& replacement=*replacement_owner;
    const auto profile=replacement.profile.ReadProfile();
    const auto new_owners=RoomSaveOwners::FromActorGraph(replacement.actor);
    const auto& new_rows=new_owners.dictionary.children.at(0).children;
    const auto& new_word=row_fields(new_rows.at(163));
    card.at(11).word=0x20000001u;
    Require(profile.actor==1 && profile.player.text()=="NEW" && profile.packed_birthday==old_profile.packed_birthday &&
            profile.gender==old_profile.gender && profile.blood==old_profile.blood && profile.phone.text()=="123" &&
            profile.nickname.text()=="\x83\x58\x83\x59\x83\x4c" && profile.nickname.text()!=old_profile.nickname.text() &&
            replacement.profile.Options()==inherited &&
            replacement.profile.MainDiaryCount()==1 && new_owners.day_words[0].children.at(0).word==0x20000001 &&
            new_owners.progression_words[0].children.at(0).word==0x2000000e,
            "Slot did not store new profile, day one, or retained options");
    std::cout<<"Replacement adopted actor "<<profile.actor<<" nickname_bytes "<<profile.nickname.text().size()
             <<" player_bytes "<<profile.player.text().size()<<" phone_bytes "<<profile.phone.text().size()
             <<" review 5 slot_intact 1"<<std::endl;
    Require(new_word.at(1).text==word.at(1).text && new_word.at(2).text==word.at(2).text &&
            EncodeKscSaveGraph(new_rows.at(601).children.at(0))==EncodeKscSaveGraph(friend_record.children.at(0)) &&
            row_fields(new_rows.at(600)).at(1).text=="NEW",
            "Learned word, inherited friend card, or fresh own card differs");
    std::cout<<"Toro to Robo, row 163, friend row 601 (30 fields), options, fresh diary and day one saved"<<std::endl;

    ++calendar[2];
    boot_owner.reset();
    auto cold_owner=std::make_unique<BootToDisplay>();
    auto& cold=*cold_owner;
    prepare(cold);
    Require(cold.Title().title_complete() && cold.Options().values==inherited,
            "Replacement save did not select a cold room with the saved options");
    Require(cold.PreloadMusic()==-1 && cold.RequestedMusic()==-1 &&
            !cold.SceneMusicFade() && !cold.Title().bgm_fade_requested(),
            "Cold Robo queued title audio before its first draw");
    room_update=0; // 1916C goes straight to the saved room without a title fade.
    unsigned restarts=0;
    for (unsigned i=0;i<1800 && !cold.RoomActivity().started_command;++i) {
        step(cold);
        for (const auto& e:cold.DepartureEvents())
            restarts+=std::string_view(e.name)=="room-load-restored";
    }
    Require(restarts==1 && cold.RoomActivity().started_command && ReadRetailSlot(source)==original_bytes,
            "New slot did not boot independently, or the input fixture was modified");
    std::cout<<"Independent cold room started ASC "<<*cold.RoomActivity().started_command<<'\n';
    const auto cold_key=[&](unsigned buttons) { step(cold,buttons); step(cold); };
    constexpr unsigned archive_offset=0x114+0x1834;
    const auto& prior_profile=original.profile.bytes();
    Require(std::equal(prior_profile.begin()+archive_offset,prior_profile.end(),
                       replacement.profile.bytes().begin()+archive_offset),
            "Replacement changed an archived diary");
    if (RoomMemories::HasArchive(original.profile)) {
        // This is the ordinary, occupied room. The fourth notebook entry
        // belongs to the previous resident even after a new local adoption.
        const auto choose_book=[&](int column) {
            open_home_menu(cold);
            cold_key(down); cold_key(down);
            Require(cold.RoomTeaching().menu_cursor==3,"Missing full notebook");
            cold_key(circle);
            for (unsigned j=0;j<30;++j) step(cold);
            cold_key(0x10);
            Require(cold.Notebook().menu_column==3,"Full notebook hid the archived diary");
            if (column==2) cold_key(0x10);
            Require(cold.Notebook().menu_column==column,"Wrong notebook row after replacement");
            cold_key(circle);
        };
        choose_book(3);
        const auto ready=[&]{return cold.Notebook().resource==13 && cold.Notebook().list_ready;};
        const auto wait_for_page=[&] {
            for (unsigned j=0;j<150 && !ready();++j) step(cold);
            Require(ready(),"The new resident could not open the old archive");
        };
        wait_for_page();
        Require(cold.Notebook().archive_actor==0 && cold.Notebook().archive_slot==1 &&
                !cold.Notebook().archive_write && !cold.Notebook().detail &&
                cold.Notebook().written==old_profile.nickname.text(),"Archive changed owners");
        cold_key(circle);
        wait_for_page();
        const auto previous=cold.Notebook();
        const int archive_result=cold.RoomTeaching().menu_result;
        Require(archive_result==7 && previous.detail && previous.archive_photo==12 &&
                previous.written==original.profile.FirstDayDiary()->text,
                "The old diary did not survive the new resident");
        cold_key(cross);
        wait_for_page();
        Require(!cold.Notebook().detail,"Archive page did not close");
        cold_key(cross);
        for (unsigned j=0;j<80;++j) step(cold);
        Require(!cold.Notebook().visible && ReadRetailSlot(slot)==replacement_bytes,
                "Reading the previous diary rewrote the new save");
        // BOOT D8410 row 3. After the archive closes, select the adjacent
        // live diary. Robo has a recorded page, still hidden before 19:00.
        choose_book(2);
        unsigned recorded=0;
        for (unsigned j=0;j<150 && !cold.Notebook().list_ready;++j) {
            step(cold);
            for (const auto& event:cold.DepartureEvents()) if (std::string_view(event.name)=="diary-page") {
                Require(std::any_of(event.values.begin(),event.values.end(),[](const auto& field) {
                    return std::string_view(field.first)=="recorded" && field.second==1;
                }),"Robo lost the first diary page after reading Toro's archive");
                ++recorded;
            }
        }
        const auto current=cold.Notebook();
        const int diary_result=cold.RoomTeaching().menu_result;
        Require(diary_result==6 && current.resource==12 && current.visible && current.list_ready &&
                recorded==1 && current.count==1 && current.selection==0 && !current.detail &&
                current.archive_slot==-1 && current.archive_actor==-1 && current.archive_photo==-1 &&
                current.written.empty(),"The current diary exposed the archive or revealed the page too early");
        cold_key(cross);
        for (unsigned j=0;j<80;++j) step(cold);
        Require(cold.Title().title_complete() && !cold.Notebook().visible && !cold.RoomTeaching().menu_open,
                "Robo's diary did not return to the occupied room");
        std::cout<<"Archive replacement actor 1 owner 0 retained 10 bytes "<<(10*0x1834)
                 <<" slot 1 photo 12 writes 0 archive "<<archive_result<<'/'<<previous.resource
                 <<" current "<<diary_result<<'/'<<current.resource<<" recorded "<<recorded
                 <<" revealed "<<int(current.detail)<<'\n';
    }
    open_notebook(cold,true);
    Require(room_update<0,"Cold Robo did not complete its music handoff");
    cold_key(0x80);
    const auto cold_word=cold.Notebook();
    Require(cold_word.row==163 && cold_word.written==word.at(1).text && cold_word.reading==word.at(2).text,
            "Cold notebook did not restore the inherited word");
    cold_key(cross);
    for (unsigned i=0;i<70;++i) step(cold);
    open_notebook(cold,false);
    const auto cold_friend=cold.Notebook();
    Require(cold_friend.count==1 && cold_friend.row==601 && cold_friend.written==card.at(1).text,
            "Cold notebook did not restore the inherited friend");
    cold_key(circle);
    for (unsigned i=0;i<150 && cold.Notebook().action_cursor<0;++i) step(cold);
    Require(cold.Notebook().action_cursor==0,"Card details command was not selected");
    cold_key(circle);
    for (unsigned i=0;i<150 && !cold.Notebook().detail;++i) step(cold);
    Require(cold.Notebook().detail && cold.Notebook().written==card.at(1).text &&
            ReadRetailSlot(slot)==replacement_bytes,
            "Cold notebook did not open the inherited card or changed the slot");
    std::cout<<"Cold notebook reopened both the inherited word and friend card\n";

    cold_key(cross); // Close the card, then the notebook.
    cold_key(cross);
    const auto system_menu=[&] {
        open_home_menu(cold);
        cold_key(0x10); cold_key(circle);
        for (unsigned i=0;i<30;++i) step(cold);
    };
    for (bool apply : {false,true}) {
        system_menu();
        cold_key(circle);
        if(apply) step(cold);
        unsigned held=0;
        while(held<160 && !cold.Options().active) {
            step(cold,down);
            ++held;
        }
        Require(held>10 && cold.Options().active && cold.Options().values==inherited &&
                cold.Options().row==0,"Missing inherited options or selection moved during fade");
        step(cold,down);
        const auto first=cold.Options().row;
        step(cold,down);
        const auto second=cold.Options().row;
        std::cout<<"Input options "<<apply<<" held "<<held<<" rows "<<first<<' '<<second<<'\n';
        Require(first==int(held%2==0) && second==1,"Lost hold during Options handoff");
        step(cold);
        cold_key(0x80); cold_key(0x80); // SE 2 -> 0
        cold_key(down); cold_key(0x80); // BGM 1 -> 0
        Require(cold.Options().values==muted,"Live sound preview used the old slot values");
        if (apply) {
            cold_key(circle);
            for (unsigned i=0;i<24;++i) step(cold);
            cold_key(circle);
        } else cold_key(cross);
        for (unsigned i=0;i<100 && cold.Options().visible;++i) step(cold);
        Require(!cold.Options().visible && cold.Options().values==(apply ? muted : inherited) &&
                ReadRetailSlot(slot)==replacement_bytes,"Options preview, cancellation or apply changed the slot");
        report(apply?"apply":"cancel",cold);
    }
    system_menu();
    cold_key(down); cold_key(down); cold_key(circle);
    for (unsigned i=0;i<200 && cold.Title().title_complete();++i) step(cold);
    Require(!cold.Title().title_complete() && cold.Options().values==muted && !cold.Options().visible,
            "Returning to the title unmuted the handoff frame");
    report("handoff",cold);
    ++calendar[2];
    cold.SetUpdateCalendar(calendar);
    bool music=false;
    for (unsigned i=0;i<200 && (!music || cold.Title().menu_variant()!=2);++i) {
        step(cold);
        Require(cold.Options().values==muted,"The title unmuted before or during its slot read");
        music |= cold.RequestedMusic()==0;
    }
    Require(music && cold.Title().menu_variant()==2 &&
            decode(ReadRetailSlot(slot))->profile.Options()==muted &&
            ReadRetailSlot(source)==original_bytes,"Missing muted title music request or incorrect save");
    report("bank0",cold);
    return 0;
}
}

#include "room_readoption_fade_test.inc"

int main(int argc, char** argv) try {
    char audio[5]{};
    std::size_t length=0;
    Require(!getenv_s(&length,audio,sizeof(audio),"DOKODEMO_TEST_AUDIO") &&
            length==sizeof(audio) && std::string_view(audio)=="null","Tests require null audio");
    if (argc==5 && std::string_view(argv[3])=="--return-fade")
        return CheckReturnFade(argv[1],argv[2],argv[4]);
    Require(argc==3,"Usage: room-readoption-tests install completed-slot [--return-fade decoder-directory]");
    if (std::string_view(argv[2])=="--archive-write") return CheckMemorySlot(argv[1],true);
    if (std::string_view(argv[2])=="--archive-cold") return CheckMemorySlot(argv[1],false);
    return CheckReplacementSlot(argv[1],argv[2]);
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
