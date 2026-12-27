// Included in RoomAudioFrameTests. Drive the packaged actor commands directly.
// The selector and room visibility gate are outside this check. Only sounds
// emitted by Advance reach TitleEffects, including during the approach.
static void AbsentNotes(StartupCoordinator& session, const std::filesystem::path& game) {
    check(Player::UsesNullOutput() && !Player::DeviceCount(), "Motion notes require null output");
    audio::ScopedNullClock clock;
    TitleBgm music(session, game / "assets/audio");
    TitleEffects effects(game / "assets/audio");
    effects.SetVolumeSetting(3);
    effects.LoadRoomNotes();
    check(music.SetVolumeSetting(3) && music.Start(9), "Cannot start daytime motion music");
    Music(music, 9, 0, 105, 105, {778, 1372984});

    // Independent source DAK positions in 160-unit updates, after the blend.
    struct Motion {
        unsigned actor, command, length, step, group, sequence, volume;
    };
    constexpr Motion cases[]{
        {0, 309, 40, 30, 1,  11,  80}, // TORO_SD_A03
        {1, 445, 40, 18, 0, 228,   3}, // SUZUKI_SD_A01
        {3, 444, 12,  1, 0,   1, 255}, // PIERRE_PI00
        {5,  39, 30, 12, 3,  23,  50}, // KURO_TE01
    };
    unsigned display = 37, absent = 0, audible = 0;
    for (const auto& test : cases) {
        ColdRoomActor actor;
        std::string error;
        if (!actor.Load(game, test.actor, 2, error)) throw std::runtime_error(error);
        const auto advance = [&] {
            check(clock.SetMicroseconds(Time(++display)), "Motion clock reversed");
            if (!actor.Advance()) throw std::runtime_error("Motion update failed " + actor.error());
            Cursor(music.player_, 1, clock.Microseconds());
        };
        const auto approach = [&] {
            advance();
            for (const auto& cue : actor.sounds()) {
                check(effects.room_notes_.at({cue.bank, cue.group, cue.sequence}).has_value() &&
                      effects.Play(cue), "Unexpected missing sound before the target motion");
            }
        };
        if (test.actor == 0) {
            check(actor.RequestActivity(445), "Cannot seat Toro");
            for (unsigned i = 0; i < 2000 && !actor.command_ready(); ++i) approach();
            check(actor.command_ready() && actor.source_field50() == 3, "Toro did not sit down");
        }
        if (test.actor == 5) {
            check(actor.Request(test.command), "Missing guest reaction");
            approach(); // ASC 39 enters its first 8010 immediately.
        } else {
            check(actor.RequestActivity(test.command), "Missing room activity");
            approach();
            check(actor.started_activity() == test.command, "Wrong activity admitted");
            // 8040 sets the lock after any walk and turn. For Toro and Robo,
            // 8030 then writes posture 2 and yields before 8010. Pierre's
            // 8010 starts on the lock update itself.
            for (unsigned i = 0; i < 2000 && !actor.source_flag25a(); ++i) approach();
            check(actor.source_flag25a(), "Actor did not reach the motion lock");
            if (test.actor != 3) {
                check(actor.source_field50() == 2, "Wrong posture before the motion");
                approach();
            }
        }

        constexpr unsigned blend = 8;
        for (unsigned tick = 1; tick <= blend + test.length; ++tick) {
            advance();
            check(actor.command() == test.command && !actor.command_ready(), "Motion released early");
            const bool positive = test.actor == 0 && tick == blend + 8;
            const bool missing = tick == blend + test.step;
            check(actor.sounds().size() == (positive || missing ? 1u : 0u), "Wrong motion sound timing");
            if (!positive && !missing) continue;

            const auto& cue = actor.sounds().front();
            check(cue.scaled && cue.bank == test.actor &&
                  cue.group == (positive ? 3u : test.group) &&
                  cue.sequence == (positive ? 0u : test.sequence) &&
                  cue.volume == (positive ? 70u : test.volume), "Wrong motion sound command");
            const auto& note = effects.room_notes_.at({cue.bank, cue.group, cue.sequence});
            check(note.has_value() == positive, "Wrong packaged motion note presence");
            if (missing) {
                TitleEffects::Voice voice;
                check(effects.Prepare(cue, voice) && !voice.clip, "Missing motion note produced PCM");
            }
            std::vector<Queue> before;
            for (const auto& voice : effects.menu_) before.push_back(Inspect(*voice));
            check(effects.Play(cue) && effects.Error().empty(), "Motion sound was rejected");
            check(Inspect(effects.character_).generation == 0, "Motion used the character voice");
            U64 submissions = 0;
            for (std::size_t i = 0; i < effects.menu_.size(); ++i) {
                const auto after = Inspect(*effects.menu_[i]);
                const U64 previous = i < before.size() ? before[i].generation : 0;
                check(after.generation >= previous, "Motion voice generation reversed");
                submissions += after.generation - previous;
                if (missing) {
                    check(i < before.size() && after.clip == before[i].clip &&
                          after.playing == before[i].playing && after.cursor_frame == before[i].cursor_frame &&
                          after.paused == before[i].paused && after.volume == before[i].volume,
                          "Missing note changed an existing voice");
                }
            }
            check(submissions == unsigned(positive), "Wrong motion voice submission count");
            if (positive) {
                std::size_t slot = 0;
                while (slot < before.size() && before[slot].playing) ++slot;
                const auto queued = Inspect(*effects.menu_.at(slot));
                const U64 previous = slot < before.size() ? before[slot].generation : 0;
                check(queued.playing && !queued.loop && !queued.elapsed_frames &&
                      queued.generation == previous + 1, "Toro did not start a one-shot");
                TitleEffectTests::CheckPcm(*note, {queued.clip, false}, 51); // (70 / 4) * 3
                check(std::any_of(queued.clip->samples.begin(), queued.clip->samples.end(),
                                  [](auto sample) { return sample != 0; }), "Toro note was silent");
                ++audible;
            } else {
                check(effects.menu_.size() == before.size(), "Missing note allocated a voice");
                ++absent;
            }
            Cursor(music.player_, 1, clock.Microseconds());
            std::cout << "Motion ASC " << actor.command() << " step " << tick - blend
                      << " key " << cue.bank << '/' << cue.group << '/' << cue.sequence
                      << " volume " << cue.volume << " queued " << submissions << '\n';
        }
    }
    check(absent == 4 && audible == 1, "Incomplete motion sound coverage");
    std::cout << "Motion absent " << absent << " audible " << audible
              << " bgm_queues " << Inspect(music.player_).generation << '\n';
}
