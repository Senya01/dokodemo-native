// Include after room_effect_voice_test.inc. All cue submissions go through
// the same dispatcher as the window. Measurements stop at the PCM queues.
#include "gameplay/room_audio_frame.h"
#include "gameplay/cold_room_actor.h"
#include "core_hash.h"
#include <cstdio>
#include <windows.h>
#include <mmsystem.h>
#include <Xinput.h>
#include "gameplay/controller_input_win32.h"

namespace dokodemo::gameplay {
struct RoomAudioFrameTests {
    using U64 = std::uint64_t;
    using Queue = audio::NullQueueSnapshot;
    using Player = audio::Win32Player;
    static constexpr unsigned circle = 0x2000;
    static constexpr U64 guide_begin = 77804, guide_end = 1607043;

    // Display 37 is the first submission after the startup worker hands off.
    static U64 Time(unsigned display) { return U64(display - 37) * 1001000 / 30; }
    static U64 Frames(U64 microseconds, unsigned rate) { return microseconds * rate / 1000000; }
    static U64 Due(U64 frames, unsigned rate) { return (frames * 1000000 + rate - 1) / rate; }

    static void Step(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects, unsigned buttons = 0) {
        check(boot.AdvanceTitle(buttons, effects.CharacterVoicePlaying(), RoomPlayback(boot, music)), "Audio scene update failed");
        const auto report = [](const char* format, auto... args) {
            std::fprintf(stderr, format, args...);
            throw std::runtime_error("Unexpected game audio diagnostic");
        };
        check(SubmitRoomAudioFrame(boot, music, effects, report), "Audio dispatcher stopped the scene");
    }

    static Queue Inspect(const Player& player) {
        const auto state = player.InspectNullQueue();
        check(state.has_value(), "Expected an inspectable null voice");
        return *state;
    }

    static void Cursor(const Player& player, U64 generation, U64 us, bool paused = false) {
        const auto state = Inspect(player);
        check(state.generation == generation && state.clip && state.volume == 1.0f,
              "Unexpected PCM replacement or device gain");
        const auto frames = Frames(us, state.clip->sample_rate);
        const auto end = state.clip->FrameCount();
        const bool active = state.loop || frames < end;
        auto cursor = std::min(frames, end);
        if (state.loop && frames >= end) {
            const auto begin = state.loop->begin_frame;
            check(begin < end && state.loop->end_frame == end, "Invalid live loop");
            cursor = begin + (frames - end) % (end - begin);
        }
        std::string error;
        std::uint32_t position = 0;
        check(player.ElapsedPcmFrames(position, error) && position == (active ? frames : end) &&
              state.elapsed_frames == position && state.cursor_frame == cursor &&
              player.IsPlaying() == active && state.playing == active &&
              player.IsPaused() == paused && state.paused == paused, "Incorrect live voice cursor");
    }

    // Compare the actual queued WAV against independently scaled dry samples.
    static U64 Effect(const Player& player, const TitleEffects& reference, unsigned sequence,
                      bool unavailable = false) {
        const auto state = Inspect(player);
        check(state.playing && !state.loop && !state.elapsed_frames &&
              state.generation == 1 && state.device_unavailable == unavailable, "Wrong effect route or start");
        const auto& note = reference.room_notes_.at({5,0,sequence}).value();
        TitleEffectTests::CheckPcm(note, {state.clip, sequence == 3}, 70);
        return Due(note.samples.size(), note.rate);
    }

    // Use the original bank and the expected source cursor, never a second
    // rendering of the submitted program. Advance gain at integer tick edges.
    static void Music(const TitleBgm& music, int bank, U64 first, int gain, int target,
                      audio::SampleLoop bounds = {}, int step = 4, bool first_at_target = false) {
        const auto state = Inspect(music.player_);
        const auto* source = music.PreparedClip(bank);
        if (bank == 0) bounds = {151170, 8921024};
        if (bank == 1) bounds = {guide_begin, guide_end};
        const auto [begin, end] = bounds;
        check(source && source->FrameCount() == end && source->channels == 2 && source->sample_rate == 44100 &&
              state.clip && state.clip->channels == 2 && state.clip->sample_rate == 44100 &&
              music.start_frame_ == first && first < end, "Wrong music bank, format or source cursor");
        const auto boundary = [](unsigned ticks) { return (44100ULL * 1001 * ticks + 29999) / 30000; };
        const U64 ramp = boundary((std::abs(target - gain) + step - 1) / step);
        // A steady muted song still advances its full loop.
        if (target == 0 && gain != 0) {
            check(!state.loop && state.clip->FrameCount() == ramp, "Wrong fade extent");
        } else {
            const auto intro = std::max(ramp, begin > first ? begin - first : U64{0});
            check(state.loop && state.loop->begin_frame == intro && state.loop->end_frame == intro + end - begin &&
                  state.clip->FrameCount() == state.loop->end_frame, "Wrong queued music loop");
        }
        unsigned tick = 1;
        auto next = boundary(tick);
        auto pos = first;
        for (U64 i = 0; i < state.clip->FrameCount(); ++i) {
            if (i == next) {
                gain = gain > target ? std::max(target, gain - step) : std::min(target, gain + step);
                next = boundary(++tick);
            }
            if (pos == end) pos = begin;
            for (unsigned ch = 0; ch < 2; ++ch) {
                const int raw = source->samples[2 * pos + ch];
                const int level = first_at_target && i < boundary(1) ? target : gain;
                const int scaled = (std::abs(raw) * level) >> 7;
                if (state.clip->samples[2 * i + ch] != (raw < 0 ? -scaled : scaled))
                    throw std::runtime_error("Queued music differs from the original bank at the expected gain");
            }
            ++pos;
        }
    }

    enum class RotationCase { none, menu, invitation, expiry };
    static void Arrival(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects, const TitleEffects& reference,
                        audio::ScopedNullClock& clock, unsigned display, unsigned release, RotationCase rotation);

#include "room_music_rotation_test.inc"

#include "room_away_audio_test.inc"
#include "room_absent_notes_test.inc"

    static void Natural(StartupCoordinator& session, BootToDisplay& boot, const std::filesystem::path& directory,
                        const TitleEffects& reference, RotationCase rotation = RotationCase::none) {
        audio::ScopedNullClock clock;
        TitleBgm music(session, directory);
        TitleEffects effects(directory);
        check(!boot.TitleFrame() && music.Prepare(0) && music.Prepare(1), "Need a fresh title and two banks");
        const auto& voice = reference.room_notes_.at({5,0,3}).value();
        const U64 end_us = Time(621) + Due(voice.samples.size(), voice.rate);
        const unsigned release = 37 + static_cast<unsigned>((end_us * 30 + 1000999) / 1001000);
        const unsigned close = std::max(621u + 62, release);
        const auto duck = Frames(Time(621) - Time(585), 44100);
        unsigned silent = 0;
        for (unsigned d = 37; d <= close + 36; ++d) {
            check(clock.SetMicroseconds(Time(d)), "Title clock reversed");
            Step(boot, music, effects, (d >= 512 && d < 515) || d == 621 ? circle : 0);
            const auto& title = boot.Title();
            check(boot.RequestedMusic() == (d == 393 ? 0 : d == 585 ? 1 : -1) &&
                  title.bgm_fade_requested() == (d == 512) &&
                  boot.RequestedEffects() == (d == 512 ? 17u : d == 621 ? 8u : 0u) &&
                  boot.RoomEffects().empty(), "Unexpected title cue or event time");
            if (d < 393) {
                check(!Inspect(music.player_).generation && !Inspect(effects.character_).generation &&
                      effects.menu_.empty(), "Early title audio");
                ++silent;
                continue;
            }
            if (d == 393) Music(music, 0, 0, 105, 105);
            if (d == 512) {
                Music(music, 0, Frames(Time(512) - Time(393), 44100), 105, 0);
                check(effects.menu_.size() == 2, "Confirmation and panel sounds collided");
                Effect(*effects.menu_[0], reference, 4);
                Effect(*effects.menu_[1], reference, 0);
            }
            if (d >= 512) {
                check(effects.menu_.size() == 2, "Extra title one-shot");
                for (const auto& channel : effects.menu_) Cursor(*channel, 1, Time(d) - Time(512));
            }
            if (d == 585) Music(music, 1, 0, 105, 105);
            if (d == 621) {
                Effect(effects.character_, reference, 3);
                Music(music, 1, duck, 52, 52);
            }
            if (d == release) Music(music, 1, duck + Frames(Time(d) - Time(621), 44100), 52, 105);
            const unsigned start = d < 512 ? 393 : d < 585 ? 512 : d < 621 ? 585 : d < release ? 621 : release;
            Cursor(music.player_, d < 512 ? 1 : d < 585 ? 2 : d < 621 ? 3 : d < release ? 4 : 5,
                   Time(d) - Time(start));
            const bool speaking = d >= 621 && d < release;
            check(effects.CharacterVoicePlaying() == speaking && title.duck_bgm() == speaking,
                  "Voice retirement and ducking diverged");
            if (d >= 621) Cursor(effects.character_, 1, Time(d) - Time(621));
            if (d >= 621 && d < close + 36) {
                const auto& actor = title.actor(0);
                const unsigned pose = d <= 629 ? 0 : std::min(8640u, (d - 629) * 160);
                check(title.panel() == 2 && title.selected_actor() == 0 && title.selection_in_progress() &&
                      actor.visible && actor.motion == 3 && actor.time == pose && title.interactive() == (d < close),
                      "Selection did not wait for both the pose and the voice");
            }
        }
        check(silent == 356 && boot.Title().panel() == 3 && !effects.CharacterVoicePlaying(),
              "Missing nickname panel after the character voice");
        std::cout << "Audio title silence " << silent << " title 393 confirm 512 cues 4 0 fade 27 guide 585 voice 621 pose 62\n"
                  << "Audio title gains 105 52 105 recovery 14 voice_ends 1 music_queues 5\n";
        Arrival(boot, music, effects, reference, clock, close + 36, release, rotation);
    }

    // Deliberately hold the audio clock while the game processes a backlog.
    // This overlap is a stress case, not a claim about ordinary scene timing.
    static void Stress(StartupCoordinator& session, const std::filesystem::path& game,
                       const TitleEffects& reference) {
        audio::ScopedNullClock clock;
        auto boot = std::make_unique<BootToDisplay>();
        const std::array<std::uint8_t,16> date{0xea,0x07,11,0,30,0,12};
        check(boot->Initialize() && boot->InitializeClock(date, 168) &&
              boot->MountDataArchive(game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
              boot->PrepareTitle(), "Cannot start the independent audio stress scene");
        TitleBgm music(session, game / "assets/audio");
        TitleEffects effects(game / "assets/audio");
        check(music.Prepare(0) && music.Prepare(1), "Missing stress scene audio");
        const auto origin = Time(512);
        for (unsigned d = 37; d <= 683; ++d) {
            check(clock.SetMicroseconds(std::min(Time(d), origin)), "Stress clock reversed");
            // A stale setting must be corrected before the menu cues are submitted.
            if (d == 512) effects.SetVolumeSetting(0);
            if (d == 621) check(effects.character_.SetNullOpenResult(MMSYSERR_NODRIVER),
                                "Could not exercise the missing-device voice path");
            const auto buttons = d == 512 || d == 621 ? circle : d == 590 ? 0x20u : d == 603 ? 0x80u : 0u;
            Step(*boot, music, effects, buttons);
        }
        const auto& title = boot->Title();
        check(title.interactive() && title.panel() == 2 && title.selected_actor() == 0 &&
              title.actor(0).time == 8640 && title.duck_bgm() && effects.menu_.size() == 4,
              "Held voice did not keep the finished pose on the selection panel");
        Music(music, 1, 0, 52, 52);
        constexpr std::array<unsigned,5> sequences{4,0,2,2,3};
        const std::array<const Player*,5> voices{effects.menu_[0].get(), effects.menu_[1].get(),
            effects.menu_[2].get(), effects.menu_[3].get(), &effects.character_};
        std::array<U64,5> ends{};
        for (std::size_t i = 0; i < voices.size(); ++i)
            ends[i] = Effect(*voices[i], reference, sequences[i], sequences[i] == 3);
        const auto release = ends.back();
        std::sort(ends.begin(), ends.end());
        const auto positions = [&](U64 elapsed, bool paused) {
            const bool recovered = elapsed >= release;
            Cursor(music.player_, recovered ? 5 : 4, recovered ? elapsed - release : elapsed, paused);
            for (auto* voice : voices) Cursor(*voice, 1, elapsed, paused);
        };
        const auto stop = ends.front() / 2;
        constexpr U64 pause = 10000000;
        check(stop > 0 && clock.SetMicroseconds(origin + stop), "No shared playback interval");
        positions(stop, false);
        check(music.SetSuspended(true) && effects.SetSuspended(true) &&
              clock.SetMicroseconds(origin + stop + pause), "Cannot suspend all audio channels");
        positions(stop, true);
        check(music.SetSuspended(false) && effects.SetSuspended(false), "Cannot resume the audio scene");
        positions(stop, false);

        const auto resumed = origin + pause;
        const auto first = Frames(release, 44100);
        for (auto it = ends.begin(); it != ends.end(); ++it) {
            if (it != ends.begin() && *it == *(it - 1)) continue;
            check(clock.SetMicroseconds(resumed + *it - 1), "Reversed one-shot deadline");
            positions(*it - 1, false);
            if (*it == release) {
                Step(*boot, music, effects);
                check(title.interactive() && title.duck_bgm(), "Selection left one microsecond early");
            }
            check(clock.SetMicroseconds(resumed + *it), "Missing one-shot deadline");
            if (*it == release) {
                Step(*boot, music, effects);
                check(!title.interactive() && !title.duck_bgm(), "Retired voice still blocked the next panel");
                Music(music, 1, first, 52, 105);
            }
            positions(*it, false);
        }
        for (const auto* voice : voices) check(!voice->IsPlaying(), "An effect outlived its own sample clock");

        // Check the last sample and first repeated sample on two consecutive
        // traversals, then force a stale mute and let the next live frame restore it.
        const auto loop = Inspect(music.player_).loop.value();
        const auto period = loop.end_frame - loop.begin_frame;
        U64 elapsed = 0;
        for (unsigned wrap = 0; wrap < 2; ++wrap) {
            elapsed = Due(loop.end_frame + wrap * period, 44100);
            for (auto us : {elapsed - 1, elapsed}) {
                check(clock.SetMicroseconds(resumed + release + us), "Loop clock reversed");
                Cursor(music.player_, 5, us);
            }
        }
        check(music.SetVolumeSetting(0), "Cannot mute the running music");
        const auto silent = Inspect(music.player_);
        check(silent.generation == 6 && silent.playing && silent.clip &&
              std::all_of(silent.clip->samples.begin(), silent.clip->samples.end(),
                          [](std::int16_t sample) { return sample == 0; }), "Mute emitted nonzero PCM");
        Step(*boot, music, effects);
        Cursor(music.player_, 7, 0);
        Music(music, 1, guide_begin + (first + Frames(elapsed, 44100) - guide_begin) % period, 105, 105);
        std::cout << "Audio stress channels 6 music 1 menu 4 character 1 paused 6 ended 5 loop_wraps 2 unavailable 1\n";
        TitleEffects overlap(game / "assets/audio");
        Away(overlap, {5, 1, 5, 96, true}, &music.player_, &clock);
    }

    static void ClosingMusic(StartupCoordinator& session, const std::filesystem::path& directory) {
        audio::ScopedNullClock clock;
        TitleBgm music(session, directory);
        // The last room normally plays a period bank. Exercise both sides
        // of a loop boundary and all five settings before the staff roll.
        check(music.Prepare(9) && music.Prepare(4), "Missing late-room or ending music");
        const auto room = music.PreparedClip(9);
        const auto staff = music.PreparedClip(4);
        check(room && staff && room->FrameCount() == 1372984 && staff->FrameCount() == 9416482,
              "Wrong final-room or ending bank");
        unsigned ramps = 0, muted = 0, completed = 0;
        constexpr int levels[]{0, 35, 70, 105, 128};
        for (unsigned setting = 0; setting < std::size(levels); ++setting) {
            const int gain = levels[setting];
            music.Stop();
            const auto begin = clock.Microseconds();
            check(music.SetVolumeSetting(setting) && music.Start(9), "Cannot start final-room music");
            const auto at = room->FrameCount() + 2 * setting - 5;
            const auto fade = begin + Due(at, 44100);
            check(clock.SetMicroseconds(fade) && music.Playing() && music.FadeOut(),
                  "Cannot fade final-room music");
            if (gain) {
                const auto attack = at < room->FrameCount() ? at : 778 + at - room->FrameCount();
                Music(music, 9, attack, gain, 0, {778, room->FrameCount()});
                const auto state = Inspect(music.player_);
                const auto due = Due(state.clip->FrameCount(), 44100);
                check(clock.SetMicroseconds(fade + due - 1) && music.Playing(), "Room fade ended early");
                Cursor(music.player_, state.generation, due - 1);
                check(clock.SetMicroseconds(fade + due) && !music.Playing(), "Room fade overran");
                Cursor(music.player_, state.generation, due);
                ++ramps;
            } else {
                check(!music.Playing(), "Muted room queued a fade");
                ++muted;
            }
            const auto handoff = fade + Time(37 + 40);
            check(clock.SetMicroseconds(handoff) && !music.Playing() && music.Start(4),
                  "The score cut off the room music");
            const auto state = Inspect(music.player_);
            check(!state.loop && state.clip && state.clip->channels == 2 &&
                  state.clip->FrameCount() == staff->FrameCount() && state.clip->sample_rate == 44100,
                  "The score repeated or lost its tail");
            for (std::size_t n = 0; n < staff->samples.size(); ++n) {
                const int reference = int(staff->samples[n]) * gain / 128;
                check(state.clip->samples[n] == reference, "Incorrect closing song level");
            }
            const auto end = Due(staff->FrameCount(), 44100);
            for (auto us : {end - 1, end, Time(37 + 6725)}) {
                check(clock.SetMicroseconds(handoff + us), "Closing song clock reversed");
                Cursor(music.player_, state.generation, us);
            }
            ++completed;
        }
        std::cout << "Audio ending levels 5 ramps " << ramps << " muted " << muted
                  << " fade_lead 40 staff " << completed << " frames " << staff->FrameCount()
                  << " loops 0\n";
    }

    static void Run(StartupCoordinator& session, BootToDisplay& boot, const std::filesystem::path& game) {
        check(Player::UsesNullOutput() && !Player::DeviceCount(), "Audio frame checks require null output");
        const auto directory = game / "assets/audio";
        TitleEffects reference(directory);
        reference.LoadRoomNotes();
        Natural(session, boot, directory, reference);
        Stress(session, game, reference);
        ClosingMusic(session, directory);
        AbsentNotes(session, game);
    }
};
#include "room_audio_arrival_test.inc"
} // namespace dokodemo::gameplay

static void CheckRoomAudioFrame(dokodemo::StartupCoordinator& session, dokodemo::gameplay::BootToDisplay& boot,
                                const std::filesystem::path& game) {
    dokodemo::gameplay::RoomAudioFrameTests::Run(session, boot, game);
}
