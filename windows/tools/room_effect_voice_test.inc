// Compare the PCM supplied to the voice queue, before host mixing.
// All voice operations in this test require the null sink.
namespace dokodemo::gameplay {
struct TitleEffectTests {
    using Effects = TitleEffects;
    using Voice = Effects::Voice;

    static void CheckPcm(const Effects::Note& source, const Voice& prepared, unsigned gain) {
        const auto& clip = prepared.clip;
        check(clip && clip->channels == 2 && clip->sample_rate == source.rate &&
              clip->samples.size() == 2 * source.samples.size(), "Effect format changed");
        // BOOT first applies the event gain to the region level and then
        // places a dry mono note at the center of the stereo field.
        const auto scale = int((source.level * gain >> 7) * 2896 >> 12);
        for (size_t i = 0; i < source.samples.size(); ++i) {
            const int v = int(source.samples[i]) * scale;
            const int expected = v / 4096 - int(v < 0 && v % 4096 != 0);
            if (clip->samples[2*i] != expected || clip->samples[2*i+1] != expected)
                throw std::runtime_error("Effect PCM differs from centered dry note");
        }
    }

    static void CheckCardPreview(Effects& effects) {
        // The meeting test checks the actual request. Replay its unscaled
        // 41FC0 arguments here at every SE setting, including the default.
        constexpr unsigned gains[]{0,15,45,70,105};
        constexpr int nonzero[]{0,13293,13333,13344,13347};
        constexpr std::uint64_t rate = 15382, frames = 13412;
        constexpr auto end_us = (frames * 1000000 + rate - 1) / rate;
        const auto& note = effects.room_notes_.at({5,1,6}).value();
        check(note.rate == rate && note.level == 2267 && note.samples.size() == frames,
              "Unexpected card preview wave 11");
        audio::ScopedNullClock clock;
        for (unsigned setting = 0; setting < 5; ++setting) {
            const auto start = clock.Microseconds();
            effects.SetVolumeSetting(setting);
            check(effects.Play({5,1,6,128,false}) && effects.menu_.size() == 1 &&
                  !effects.CharacterVoicePlaying(), "Wrong card preview route");
            const auto& channel = *effects.menu_.front();
            const auto state = channel.InspectNullQueue().value();
            check(state.playing && !state.paused && !state.loop && !state.cursor_frame &&
                  state.generation == setting + 1 && state.volume == 1.f, "Card preview failed to start");
            CheckPcm(note, {state.clip,false}, gains[setting]);
            check(std::count_if(state.clip->samples.begin(),state.clip->samples.end(),
                                [](auto sample) { return sample != 0; }) == 2 * nonzero[setting],
                  "Card preview waveform or mute changed");
            check(clock.SetMicroseconds(start + end_us - 1) && channel.IsPlaying() &&
                  channel.InspectNullQueue().value().cursor_frame == frames - 1 &&
                  clock.SetMicroseconds(start + end_us) && !channel.IsPlaying() &&
                  channel.InspectNullQueue().value().cursor_frame == frames, "Card preview duration changed");
        }
    }

    static void CheckChannels(Effects& effects) {
        using namespace std::chrono_literals;
        effects.SetVolumeSetting(3);
        check(effects.Play(3) && effects.CharacterVoicePlaying(), "Character voice did not start");
        check(effects.Play(1) && effects.Play({4,4,22,100,true}) && effects.Play({5,0,3,100,true}),
              "Concurrent room or menu request failed");
        check(effects.menu_.size() == 3 && effects.SetSuspended(true), "One-shot channels collided");
        std::array<audio::Win32Player*,4> voices{&effects.character_, effects.menu_[0].get(),
                                                effects.menu_[1].get(), effects.menu_[2].get()};
        auto positions = [&] {
            std::array<std::uint32_t,4> frames{};
            for (size_t i = 0; i < voices.size(); ++i) {
                std::string error;
                check(voices[i]->IsPlaying() && voices[i]->IsPaused() &&
                      voices[i]->ElapsedPcmFrames(frames[i], error), "Lost suspended voice");
            }
            return frames;
        };
        const auto paused = positions();
        std::this_thread::sleep_for(40ms);
        check(positions() == paused && effects.SetSuspended(false), "Paused PCM advanced");
        for (const auto* voice : voices) check(!voice->IsPaused(), "Voice did not resume");
        const auto deadline = std::chrono::steady_clock::now() + 8s;
        for (const auto* voice : voices) {
            while (voice->IsPlaying() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(10ms);
            check(!voice->IsPlaying(), "Effect did not end");
        }
        check(effects.Play(1) && effects.menu_.size() == 3 && effects.menu_[0]->IsPlaying(),
              "Finished voice did not return to the queue");
    }

    static void Run(const std::filesystem::path& directory) {
        check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount(), "Null audio required");
        Effects effects(directory);
        effects.LoadRoomNotes();
        std::array<unsigned,6> banks{};
        std::array<unsigned,6> samples{}, absent{};
        unsigned missing = 0, dry = 0, menu = 0;
        std::uint64_t frames = 0;
        Voice voice;
        for (const auto& entry : effects.room_notes_) {
            const auto [b, group, seq] = entry.first;
            RoomSound request{b,group,seq,100,true};
            if (!entry.second) {
                check(effects.Prepare(request,voice) && !voice.clip && effects.Play(request) &&
                      effects.menu_.empty() && !effects.CharacterVoicePlaying(),
                      "Absent motion key opened a voice");
                ++absent.at(b);
                ++missing;
                continue;
            }
            ++banks.at(b);
            samples.at(b) += static_cast<unsigned>(entry.second->samples.size());
            for (unsigned setting = 0; setting < 5; ++setting) {
                effects.SetVolumeSetting(setting);
                // 4AD30. Include both sides of integer truncation and clamping.
                for (auto v : {0u,3u,4u,99u,100u,127u,128u,171u,172u,255u}) {
                    request.volume = v;
                    check(effects.Prepare(request,voice) && !voice.character, "Wrong scaled effect route");
                    CheckPcm(*entry.second,voice,std::min(128u, setting * (v >> 2)));
                    frames += voice.clip->FrameCount();
                    ++dry;
                }
                if (b == 5 && group == 0 && seq < 15) {
                    // 14834 uses D85B8 for these menu sounds, irrespective of
                    // the DAK volume argument. Level 3 reads the separate WAV.
                    constexpr unsigned gains[]{0,15,45,70,105};
                    check(effects.Prepare({b,group,seq,0,false},voice) && voice.character == (seq == 3),
                          "Wrong menu effect route");
                    CheckPcm(*entry.second,voice,gains[setting]);
                    frames += voice.clip->FrameCount();
                    ++menu;
                }
            }
        }
        check(banks == std::array<unsigned,6>{42,36,35,36,36,23} && missing == 4 && menu == 75,
              "Incomplete effect bank");
        for (size_t i = 0; i < banks.size(); ++i)
            std::cout << "Effect bank " << i << " dry " << banks[i] << " samples " << samples[i]
                      << " absent " << absent[i] << '\n';
        bool invalid = false;
        try { effects.SetVolumeSetting(5); } catch (const std::out_of_range&) { invalid = true; }
        check(invalid && !effects.Play(-1) && !effects.Play(15) && !effects.Play({0,0,0,256,true}) &&
              !effects.Play({4,0,0,127,false}) && !effects.Play({5,1,5,128,false}) &&
              !effects.Play({5,255,255,0,true}) &&
              !effects.Error().empty() && effects.menu_.empty(), "Unknown note passed as silence");
        CheckCardPreview(effects);
        CheckChannels(effects);
        check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
              effects.Error().empty(), "Effect queue left an error");
        std::cout << "Effects banks 6 notes " << effects.room_notes_.size()-missing << " absent " << missing
                  << " scaled " << dry << " menu " << menu << " stereo " << frames
                  << " concurrent 4 ended 4 reused 1\n";
    }
};
} // namespace dokodemo::gameplay
