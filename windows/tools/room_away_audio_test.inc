// Include inside the test executable's RoomAudioFrameTests friend.
// AwayDelivery supplies its live event. Stress supplies a separate controlled
// replay beside an already checked, newly submitted looping music track.
static void Away(TitleEffects& effects, const RoomSound& sound,
                 const audio::Win32Player* music = nullptr, audio::ScopedNullClock* clock = nullptr) {
    const auto verify = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    verify(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
           bool(music) == bool(clock), "Delivery verification needs the null output and a matching clock");
    verify(sound.bank == 5 && sound.group == 1 && sound.sequence == 5 && sound.scaled && sound.volume == 96 &&
           effects.menu_.empty() && !effects.CharacterVoicePlaying(), "Unexpected delivery event or busy queue");
    std::optional<audio::ScopedNullClock> local;
    if (!clock) clock = &local.emplace();
    const auto origin = clock->Microseconds();

    // room_away_audio_reference.py reads both SE_SYS ports from the original ISO.
    // Port 59 plays wave 25 at 44100 Hz (level 2519), port 57 at 43058 Hz
    // (level 755). Only the second continues past the first 49224 frames.
    constexpr std::uint64_t rate = 44100, first_end = 49224, end = 50416;
    constexpr auto first_us = (first_end * 1000000 + rate - 1) / rate;
    constexpr auto end_us = (end * 1000000 + rate - 1) / rate;
    constexpr const char* stereo[] = {
        "b8f604917e6a551c232b1c88bf4de21dee81e3baaa81162f4cc98eb112394ffb",
        "69e6fef0052417232951feb5407b04a7c4a40971710a066c4ed9fc76b5bb9ac3",
        "25e6dc231a6478a5eb82725df5269b09012b70e6edcf7888edc6509002bf5c7f",
        "088687d197ebb2017ee0e92f849ac87e0740d1182a2fa788ecaa5b7074af4eb5",
        "e8cecb267684d02146683188068e3eab0c5d533e4ee20636c316820abc989275"
    };
    const auto digest = [](const std::vector<std::int16_t>& samples) {
        return core::sha256_hex(reinterpret_cast<const std::uint8_t*>(samples.data()), samples.size() * 2);
    };
    const auto silent = [](auto begin, auto last) {
        return std::all_of(begin, last, [](auto v) { return v == 0; });
    };

    audio::NullQueueSnapshot track;
    if (music) {
        track = music->InspectNullQueue().value();
        verify(track.playing && track.generation && !track.elapsed_frames && track.clip && track.loop &&
               track.loop->begin_frame < track.loop->end_frame && track.loop->end_frame == track.clip->FrameCount(),
               "Expected a new loop for the controlled delivery overlap");
    }
    const unsigned original = effects.volume_setting_;
    const audio::Win32Player* channel = nullptr;
    for (unsigned pass = 0; pass < 5; ++pass) {
        // The first submission preserves the caller's setting and event. Replay
        // that exact request at the other four levels after the channel retires.
        const unsigned setting = (original + pass) % 5;
        if (pass) effects.SetVolumeSetting(setting);
        const auto start = clock->Microseconds();
        if (!effects.Play(sound)) throw std::runtime_error(effects.Error());
        verify(effects.menu_.size() == 1 && !effects.CharacterVoicePlaying(), "Wrong delivery effect route");
        if (!pass) {
            channel = effects.menu_.front().get();
            const auto& note = effects.room_notes_.at({5, 1, 5}).value();
            verify(note.rate == rate && note.level == 3274 && note.samples.size() == end &&
                   digest(note.samples) == "2d429998454d953687a95afb04e016414e25865d5fee3d41fcad7b27b7ecae78",
                   "Delivery dry mix differs from the two source ports");
        }
        verify(effects.menu_.front().get() == channel, "Delivery did not reuse the completed channel");
        const auto clip = channel->InspectNullQueue().value().clip;
        verify(clip && clip->channels == 2 && clip->sample_rate == rate && clip->FrameCount() == end &&
               digest(clip->samples) == stereo[setting], "Incorrect delivery stereo PCM");
        const auto split = clip->samples.begin() + 2 * first_end;
        verify(silent(clip->samples.begin(), split) == (setting == 0) &&
               silent(split, clip->samples.end()) == (setting == 0), "Incorrect delivery mute or second-port tail");

        for (auto us : {std::uint64_t{0}, first_us - 1, first_us, end_us - 1, end_us, end_us + 1}) {
            verify(clock->SetMicroseconds(start + us), "Delivery clock reversed");
            const auto state = channel->InspectNullQueue().value();
            const auto frames = us < end_us ? us * rate / 1000000 : end;
            std::string error;
            std::uint32_t elapsed = 0;
            verify(state.generation == pass + 1 && state.clip == clip && !state.loop && !state.paused &&
                   !state.device_unavailable && state.volume == 1.0f && state.playing == (us < end_us) &&
                   channel->IsPlaying() == state.playing && channel->ElapsedPcmFrames(elapsed, error) &&
                   elapsed == frames && state.elapsed_frames == frames && state.cursor_frame == frames,
                   "Delivery voice ended early, overran or restarted");
            if (music) {
                const auto bgm = music->InspectNullQueue().value();
                const auto played = (start + us - origin) * track.clip->sample_rate / 1000000;
                const auto [begin, limit] = *track.loop;
                const auto cursor = played < limit ? played : begin + (played - begin) % (limit - begin);
                verify(bgm.generation == track.generation && bgm.clip == track.clip && bgm.playing &&
                       !bgm.paused && !bgm.device_unavailable && bgm.volume == 1.0f && bgm.loop &&
                       bgm.loop->begin_frame == begin && bgm.loop->end_frame == limit &&
                       bgm.elapsed_frames == played && bgm.cursor_frame == cursor,
                       "Delivery replay interrupted the music queue");
            }
        }
    }
    effects.SetVolumeSetting(original);
    std::cout << (music ? "Audio delivery controlled_overlap" : "Audio delivery event")
              << " ports 59 57 frames " << end << " tail " << end - first_end
              << " settings 5 muted 1 ended 5 reused 4 bgm " << int(music != nullptr) << '\n';
}
