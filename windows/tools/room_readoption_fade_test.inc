// Separate from the muted replacement path. Start with a private empty
// installation and mount the completed stay before the title's slot query.
#include "gameplay/room_audio_frame.h"
#include "platform/audio_ffmpeg_win32.h"
#include "startup_runtime_win32.h"
#include <chrono>
#include <cstdio>
#include <thread>

namespace dokodemo::gameplay {
struct RoomAudioFrameTests {
    static audio::NullQueueSnapshot Inspect(const TitleBgm& music) {
        return music.player_.InspectNullQueue().value();
    }
    static audio::NullQueueSnapshot Character(const TitleEffects& effects) {
        return effects.character_.InspectNullQueue().value();
    }
};
}

static int CheckReturnFade(const std::filesystem::path& install, const std::filesystem::path& source,
                           const std::filesystem::path& decoder) {
    using namespace dokodemo;
    using namespace dokodemo::gameplay;
    using namespace std::chrono_literals;
    namespace fs = std::filesystem;
    const auto slot = install / "savedata" / "UCJS10002000";
    Require(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
            fs::canonical(install) != fs::canonical(source.parent_path().parent_path()) &&
            !fs::exists(slot.parent_path()), "Return fade needs null audio and a fresh private installation");
    const auto original = ReadRetailSlot(source);
    auto saved = DecodeRetailUtilityRequest(original, RetailSaveProfile{});
    auto calendar = saved.profile.SavedAt();
    AdvanceTestDate(calendar);
    calendar[3] = 12;
    calendar[2] = 0;
    saved.profile.SetOptions({2,3,3});

    StartupRuntimeOptions options{(install / "assets/iso").wstring()};
    options.atrac_decoder_factory = audio::LoadFfmpegAtracDecoder(
        decoder / "avcodec-63-2756d4fffb772585dcdece87427716a4.dll",
        decoder / "avutil-61-e540ec7976bbd26a4a94dc737be3001c.dll");
    StartupRuntimeStatus status;
    auto session = StartupCoordinator::Create(options, status);
    Require(session && status && session->Start(), "Cannot start the return fade worker");
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (!session->BootDisplay() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(2ms);
    auto boot = session->BootDisplay();
    Require(boot && !boot->TitleFrame(), "Missing fresh title for the return fade");
    boot->SetUpdateCalendar(calendar);
    WriteRetailSlot(slot, install, BuildRetailUtilityRequest(saved.profile, saved.actor, saved.word_history));
    audio::ScopedNullClock clock;
    TitleBgm music(*session, install / "assets/audio");
    TitleEffects effects(install / "assets/audio");
    const auto inspect = [&] { return RoomAudioFrameTests::Inspect(music); };
    const auto error = [](const char* format, auto... args) {
        std::fprintf(stderr, format, args...);
        throw std::runtime_error("Unexpected System menu audio diagnostic");
    };
    std::uint64_t frame = 0;
    audio::NullQueueSnapshot room;
    const auto step = [&](unsigned buttons = 0) {
        Require(clock.SetMicroseconds(++frame * 1001000 / 30), "Return clock reversed");
        if (!boot->AdvanceTitle(buttons, effects.CharacterVoicePlaying(), RoomPlayback(*boot, music)))
            throw std::runtime_error(boot->SaveReadBoundary() ? boot->SaveReadBoundary() : "Return frame failed");
        Require(SubmitRoomAudioFrame(*boot, music, effects, error), "Return audio dispatch failed");
        if (room.clip && boot->Title().title_complete()) {
            const auto state = inspect();
            Require(!boot->SceneMusicFade() && !boot->Title().bgm_fade_requested() &&
                    state.generation == room.generation && state.clip == room.clip && state.playing,
                    "Room music changed before the successful title handoff");
        }
    };
    const auto wait = [&](unsigned n) { while (n--) step(); };
    const auto press = [&](unsigned button) { step(button); step(); };
    std::uint64_t title_start = 0;
    for (unsigned i = 0; i < 670 && boot->Title().menu_variant() != 2; ++i) {
        step();
        if (boot->RequestedMusic() == 0) {
            Require(!title_start && inspect().generation == 1, "Duplicate title intro before Continue");
            title_start = clock.Microseconds();
        }
    }
    Require(boot->Title().interactive() && boot->Title().menu_variant() == 2, "Missing Continue command");
    wait(12);
    Require(title_start && music.Playing() && inspect().generation == 1, "Missing title before Continue");
    step(0x2000);
    const auto title_cursor = (clock.Microseconds() - title_start) * 44100 / 1000000;
    const auto outgoing = inspect();
    Require(boot->RequestedEffects() == (1u << 4) && boot->Title().bgm_fade_requested() &&
            !boot->SceneMusicFade() && boot->PreloadMusic() == -1 && boot->RequestedMusic() == -1 &&
            outgoing.generation == 2, "Continue did not confirm and fade the title together");
    int announced = -1;
    // The first room update coincides with the end of the title wipe.
    for (unsigned i = 1; i <= 71; ++i) {
        step();
        if (i == 36) {
            announced = boot->PreloadMusic();
            Require(announced >= 9 && announced <= 13 && music.PreparedClip(announced),
                    "Continue did not prepare a midday song");
        }
        Require(boot->Title().title_complete() == (i >= 36) &&
                !boot->Title().bgm_fade_requested() && !boot->SceneMusicFade() &&
                boot->PreloadMusic() == (i == 36 ? announced : -1) &&
                boot->RequestedMusic() == (i == 71 ? announced : -1), "Mistimed Continue music");
        if (i < 71) {
            const auto state = inspect();
            Require(state.generation == outgoing.generation && state.clip == outgoing.clip &&
                    state.playing == (i <= 27), "Continue replaced or prolonged the title fade");
        }
    }
    const int bank = boot->RequestedMusic();
    const auto started = clock.Microseconds();
    room = inspect();
    Require(boot->Title().title_complete() && bank >= 9 && bank <= 13 && boot->Options().values[2] == 3 &&
            room.clip && room.loop && room.playing && !room.elapsed_frames, "Missing midday room music");
    constexpr std::uint64_t loop_starts[]{778, 21677, 1647, 2210, 711};
    const auto* dry = music.PreparedClip(bank);
    Require(room.generation == outgoing.generation + 1 && dry && dry->channels == 2 &&
            room.clip->channels == 2 && room.clip->sample_rate == 44100 &&
            room.loop->begin_frame == loop_starts[bank - 9] && room.loop->end_frame == dry->FrameCount() &&
            room.clip->samples.size() == dry->samples.size(), "Wrong Continue room loop or queue");
    for (std::size_t n = 0; n < dry->samples.size(); ++n)
        Require(room.clip->samples[n] == int(dry->samples[n]) * 105 / 128,
                "Continue lost the first room bank or its gain");
    wait(4);
    const auto system = [&](bool select_save = true) {
        press(0x20); wait(14); press(0x10);
        Require(boot->RoomTeaching().menu_open && boot->RoomTeaching().menu_cursor == 3,
                "Missing System row in the departed room");
        press(0x2000); wait(25);
        if (select_save) press(0x40);
    };
    // Result 14 saves without returning. Its successful write must leave
    // exactly the same looping music on the original timeline.
    system();
    press(0x2000);
    bool written = false;
    for (unsigned i = 0; i < 60 && !written; ++i) {
        step();
        for (const auto& event : boot->DepartureEvents())
            if (std::string_view(event.name) == "system-save-written") written = true;
    }
    Require(written && boot->Title().title_complete(), "Ordinary save did not preserve the room");
    ++calendar[2];
    boot->SetUpdateCalendar(calendar);
    system();
    press(0x40); press(0x2000); // Result 15 saves and returns.
    for (unsigned i = 0; i < 60 && boot->Title().title_complete(); ++i) step();
    const auto handoff = clock.Microseconds();
    const auto tail = inspect();
    constexpr std::uint64_t length = 39730; // 27 steps from 105 at 44100 Hz.
    const auto first = (handoff - started) * 44100 / 1000000;
    const auto check_fade = [&](const audio::NullQueueSnapshot& voice, int from, std::uint64_t cursor) {
        const auto* decoded = music.PreparedClip(from);
        Require(decoded && decoded->channels == 2 && cursor + length <= decoded->FrameCount() &&
                voice.playing && !voice.loop && !voice.elapsed_frames && voice.clip &&
                voice.clip->sample_rate == 44100 && voice.clip->channels == 2 &&
                voice.clip->FrameCount() == length, "Missing 27-tick fade or invalid source interval");
        int level = 105;
        unsigned tick = 1;
        bool nonzero = false;
        for (std::uint64_t i = 0; i < length; ++i) {
            if (i == (44100ULL * 1001 * tick + 29999) / 30000) { level -= 4; ++tick; }
            for (unsigned ch = 0; ch < 2; ++ch) {
                const int sample = decoded->samples[2 * (cursor + i) + ch] * level / 128;
                Require(voice.clip->samples[2 * i + ch] == sample, "Fade lost its source position or gain");
                nonzero |= sample != 0;
            }
        }
        Require(level == 1, "Wrong final fade gain");
        return nonzero;
    };
    Require(!boot->Title().title_complete() && boot->Title().panel() == 0 && boot->RequestedMusic() == -1 &&
            tail.generation == room.generation + 1 && boot->SceneMusicFade() &&
            !boot->Title().bgm_fade_requested(), "System exit did not request one fade");
    check_fade(outgoing, 0, title_cursor);
    Require(check_fade(tail, bank, first), "Missing audible room fade");
    ++calendar[2];
    boot->SetUpdateCalendar(calendar);
    constexpr auto end_us = (length * 1000000 + 44099) / 44100;
    for (unsigned i = 1; i <= 37; ++i) {
        if (i == 28) {
            // The final sample is still playing at the 27th game update.
            for (auto us : {end_us - 1, end_us, end_us + 1}) {
                Require(clock.SetMicroseconds(handoff + us), "Missed the fade deadline");
                const auto state = inspect();
                Require(state.generation == tail.generation && state.playing == (us < end_us) &&
                        music.Playing() == state.playing && state.cursor_frame == length - (us < end_us),
                        "Incorrect end of the System fade");
            }
        }
        step();
        Require(!boot->SceneMusicFade() && !boot->Title().bgm_fade_requested() &&
                boot->RequestedMusic() == (i == 37 ? 0 : -1), "Repeated fade or mistimed title bank");
        const auto state = inspect();
        if (i < 37) {
            Require(state.generation == tail.generation && state.clip == tail.clip && state.playing == (i <= 27),
                    "Room audio continued through the title reveal");
        } else {
            Require(state.generation == tail.generation + 1 && state.playing && !state.elapsed_frames &&
                    state.loop && state.loop->begin_frame == 151170 && state.loop->end_frame == 8921024,
                    "Title music did not start once from its own intro");
        }
    }
    // Continue on the same returned title. In the first trial the still
    // pending guide and Cross reach the audio dispatcher on one update.
    auto revealed = clock.Microseconds();
    for (unsigned delay : {0u, 1u}) {
        wait(12);
        if (boot->Title().menu_variant() == 2) press(0x40);
        Require(boot->Title().menu_variant() == 3, "Missing replacement row");
        press(0x2000);
        wait(20);
        Require(boot->Title().overwrite_requested(), "Missing replacement question");
        const auto title_generation = inspect().generation;
        step(0x2000);
        for (unsigned i = 0; i < 24 && !boot->Title().bgm_fade_requested(); ++i) step();
        const auto leaving = inspect();
        Require(boot->Title().replacing_slot() && boot->Title().bgm_fade_requested() &&
                leaving.generation == title_generation + 1, "Missing title fade into replacement");
        check_fade(leaving, 0, (clock.Microseconds() - revealed) * 44100 / 1000000);
        wait(72);
        Require(boot->Title().panel() == 2 && boot->Title().interactive() &&
                boot->RequestedMusic() == -1 && !music.Playing(), "Wrong carousel opening time");
        if (delay) {
            step();
            Require(boot->RequestedMusic() == 1 && inspect().loop && music.Playing(),
                    "Guide did not start before the delayed cancel");
        }
        const auto prior = clock.Microseconds();
        step(0x4000);
        const auto guide = inspect();
        Require(boot->RequestedMusic() == (delay ? -1 : 1) && boot->RequestedEffects() == (1u << 5) &&
                boot->Title().bgm_fade_requested() && guide.generation == leaving.generation + 2,
                "Guide start and Back did not both reach the queue");
        check_fade(guide, 1, delay ? (clock.Microseconds() - prior) * 44100 / 1000000 : 0);
        for (unsigned i = 1; i <= 73; ++i) {
            step();
            const auto state = inspect();
            Require(!boot->Title().bgm_fade_requested() && boot->RequestedMusic() == (i == 73 ? 0 : -1),
                    "Unexpected music request during carousel return");
            if (i < 73)
                Require(state.generation == guide.generation && state.clip == guide.clip &&
                        state.playing == (i <= 27), "Guide outlived its fade or ended early");
            else Require(state.generation == guide.generation + 1 && state.playing && !state.elapsed_frames &&
                         state.loop && state.loop->begin_frame == 151170 && state.loop->end_frame == 8921024,
                         "Missing title intro after carousel cancel");
        }
        revealed = clock.Microseconds();
    }
    // Keep both audio owners alive. Return to the departed room and change
    // both sliders through System before accepting a different companion.
    room = {};
    constexpr unsigned circle = 0x2000, down = 0x40, left = 0x80;
    const auto& title = boot->Title();
    const auto until = [&](auto ready, const char* message) {
        for (unsigned i = 0; i < 300 && !ready(); ++i) step();
        Require(ready(), message);
    };
    wait(12);
    if (title.menu_variant() == 3) press(0x10);
    Require(title.menu_variant() == 2, "Cannot Continue after carousel cancel");
    step(circle); wait(71);
    const int home = boot->RequestedMusic();
    Require(home >= 9 && home <= 13 && title.title_complete(), "Missing second Continue");
    wait(4); system(false); press(circle);
    until([&] { return boot->Options().active; }, "No Options in the departed room");
    press(down); press(left); press(left); press(left);
    press(down); press(left); press(left);
    constexpr std::array<int,3> inherited{2,0,1};
    Require(boot->Options().values == inherited, "Cannot set independent SE and BGM levels");
    press(circle); wait(24); press(circle);
    until([&] { return boot->RequestedMusic() == home; }, "No song after applying Options");
    const auto check_gain = [&](int expected) {
        const auto state = inspect();
        const auto* source_clip = music.PreparedClip(expected);
        Require(boot->RequestedMusic() == expected && boot->Options().values == inherited &&
                source_clip && state.playing && state.loop && state.clip && !state.elapsed_frames &&
                state.clip->samples.size() == source_clip->samples.size(), "Missing inherited music intro");
        bool audible = false;
        for (std::size_t n = 0; n < source_clip->samples.size(); ++n) {
            const int sample = int(source_clip->samples[n]) * 35 / 128;
            Require(state.clip->samples[n] == sample, "A profile transition lost BGM setting 1");
            audible |= sample != 0;
        }
        Require(audible, "Muted SE also muted music");
    };
    check_gain(home);
    wait(4); system(); press(down); press(circle);
    until([&] { return !title.title_complete(); }, "Second System return failed");
    ++calendar[2];
    boot->SetUpdateCalendar(calendar);
    until([&] { return boot->RequestedMusic() == 0; }, "Missing title after applying Options");
    check_gain(0);
    wait(12);
    Require(title.menu_variant() == 2 && title.selected_actor() == 0, "Missing saved Toro");
    press(down); press(circle); wait(20); press(circle);
    until([&] { return boot->RequestedMusic() == 1; }, "Missing replacement guide");
    check_gain(1);
    press(0x20); wait(14);
    Require(title.replacing_slot() && title.selected_actor() == 1 && title.actor_x(1) == 0,
            "Cannot choose Robo");
    step(circle);
    const auto voice = RoomAudioFrameTests::Character(effects);
    Require(boot->RequestedEffects() == (1u << 3) && voice.clip && voice.playing &&
            !voice.elapsed_frames && !voice.clip->samples.empty() &&
            std::all_of(voice.clip->samples.begin(), voice.clip->samples.end(),
                        [](auto sample) { return sample == 0; }), "Robo selection ignored muted SE");
    until([&] { return title.panel() == 3 && title.interactive(); }, "Missing Robo nickname");
    wait(12); press(0x8000); press(circle);
    until([&] { return title.panel() == 4 && title.interactive(); }, "Missing replacement form");
    wait(24); press(circle);
    until([&] { return title.title_complete(); }, "Cannot accept Robo");
    const int robo = boot->PreloadMusic();
    Require(robo >= 9 && robo <= 13 && boot->Options().values == inherited,
            "Robo lost the saved Options on the first update");
    wait(35);
    check_gain(robo);
    std::cout << "Robo music title 0 guide 1 room " << robo << " gain 35 selection SE 0\n";
    Require(ReadRetailSlot(source) == original && bool(session->Close()), "Changed source or failed audio shutdown");
    std::cout << "System music room " << bank << " save_fades 0 return_fades 1 fade_frames " << length
              << " silent_updates 9 title_bank 0 title_update 37\n";
    return 0;
}
