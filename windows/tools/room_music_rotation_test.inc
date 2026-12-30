// Included in RoomAudioFrameTests. Follow the actual room voice after
// the gift screen has restored it. Only the test's clocks advance.
    static void Rotate(StartupCoordinator& session, const std::filesystem::path& game) {
        check(Player::UsesNullOutput() && !Player::DeviceCount(), "Rotation requires null output");
        const auto directory = game / "assets/audio";
        TitleEffects reference(directory);
        reference.LoadRoomNotes();
        CheckPicker();
        CheckRotationQueues(session,directory,reference);
        // Use the same one-tick pause on both sides of the deadline.
        // Finishing it early lets the menu defer the invitation until arrival.
        for (const auto scenario : {RotationCase::menu, RotationCase::invitation, RotationCase::expiry}) {
            auto invited = std::make_unique<BootToDisplay>();
            const std::array<std::uint8_t,16> date{0xea,0x07,12,0,28,0,17,0,13,0,6};
            check(invited->Initialize() && invited->InitializeClock(date,1798477986u) &&
                  invited->MountDataArchive(game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
                  invited->PrepareTitle(), "Cannot start the independent rotation scene");
            Natural(session, *invited, directory, reference, scenario);
        }
    }

    static void Rotation(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects,
                         audio::ScopedNullClock& clock, unsigned display, int previous, unsigned since,
                         RotationCase scenario, const TitleEffects& reference) {
        auto calendar = boot.Calendar();
        const auto initial = Inspect(music.player_);
        const auto base = Time(display);
        U64 now = base;
        const auto step = [&](unsigned seconds, unsigned buttons = 0) {
            now += 33367;
            check(clock.SetMicroseconds(now), "Rotation audio clock reversed");
            calendar[1] = seconds % 60;
            calendar[2] = seconds / 60;
            boot.SetUpdateCalendar(calendar);
            Step(boot, music, effects, buttons);
        };
        const auto unchanged = [&] {
            check(boot.RequestedMusic() == -1 && boot.PreloadMusic() == -1 &&
                  music.playing_bank_ == previous && music.Playing() &&
                  Inspect(music.player_).generation == initial.generation,
                  "Room music changed early or during a busy deadline");
        };
        step(599);
        unchanged();
        step(599, 0x20);
        for (unsigned i = 0; i < 30; ++i) step(599);
        check(boot.RoomTeaching().menu_open, "Cannot exercise a busy music deadline");
        step(600);
        unchanged();
        step(600, 0x4000);
        for (unsigned i = 0; i < 60 && boot.RoomTeaching().menu_open; ++i) step(600);
        check(!boot.RoomTeaching().menu_open, "Room menu did not close");
        step(779);
        unchanged();
        step(780);
        const int next = boot.PreloadMusic();
        check(next >= 9 && next <= 14 && next != previous && music.PreparedClip(next),
              "Missing room music preload after 10 minutes and the busy retry");
        check(boot.PendingMusic() == next && boot.RequestedMusic() == -1 && music.Playing() &&
              Inspect(music.player_).generation == initial.generation, "Preload changed the playing voice");
        step(780);
        unchanged();
        step(780);
        check(boot.SceneMusicFade() && boot.RequestedMusic() == -1 && boot.PreloadMusic() == -1,
              "Music did not fade on the update after preparation");
        constexpr audio::SampleLoop noon[]{
            {778,1372984}, {21677,1304239}, {1647,1513704}, {2210,1295383}, {711,1274440}, {1558,1584603}
        };
        auto first = Frames(now - Time(since), 44100);
        const auto [begin,end] = noon[previous - 9];
        while (first >= end) first -= end - begin;
        Music(music, previous, first, 105, 0, noon[previous - 9], 2);
        const auto tail = Inspect(music.player_);
        const auto length = (44100ULL * 1001 * 53 + 29999) / 30000;
        check(tail.generation == initial.generation + 1 && tail.clip->FrameCount() == length,
              "Timed tail must take 53 steps at gain 105");
        const auto drained = now + Due(length, 44100);
        check(clock.SetMicroseconds(drained - 1), "Cannot approach retirement");
        calendar[1] = 1;
        boot.SetUpdateCalendar(calendar);
        Step(boot, music, effects);
        check(music.Playing() && boot.RequestedMusic() == -1 && !boot.SceneMusicFade() &&
              Inspect(music.player_).generation == tail.generation, "Next song replaced a live tail");
        check(clock.SetMicroseconds(drained), "Cannot reach retirement");
        boot.SetUpdateCalendar(calendar, 456789);
        Step(boot, music, effects);
        check(boot.RequestedMusic() == next && boot.PendingMusic() == -1 && music.playing_bank_ == next &&
              Inspect(music.player_).generation == tail.generation + 1, "Next song never started");
        Music(music, next, 0, 0, 105, noon[next - 9], 4, true);

        // A new 10-minute interval begins at the actual start, including
        // its fractional second. Slot 0 sees the old input phase first.
        const auto ticks=boot.RoomActivity().remaining_ticks;
        // A 10-minute calendar jump can also cross the room invitation timer.
        // On the menu path, finish a pause that would end on these two frames
        // before advancing the calendar. No change to either owner's deadline.
        if (scenario==RotationCase::menu && ticks>0 && ticks<=2) {
            for(unsigned i=1;i<=ticks;++i) {
                check(clock.SetMicroseconds(drained+33367*i), "Cannot finish the idle pause");
                boot.SetUpdateCalendar(calendar,456789+33367*i);
                Step(boot,music,effects);
                check(!boot.RoomConversation().running && boot.PreloadMusic()==-1 &&
                      music.playing_bank_==next,"Room changed before the second deadline");
            }
        }
        calendar[2] = 23;
        check(clock.SetMicroseconds(drained + 599999999), "Cannot approach next selection");
        boot.SetUpdateCalendar(calendar, 456788);
        // Right lands on the invitation's dispatch update and stays
        // down through the next poll. The menu trial retains a fresh edge.
        Step(boot, music, effects, scenario==RotationCase::invitation ? 0x20 : 0);
        check(boot.PreloadMusic() == -1 && music.playing_bank_ == next, "Rearmed timer fired early");
        const auto before=boot.RoomConversation();
        std::cout<<"Rearm state invitation "<<(scenario==RotationCase::invitation)
                 <<" ticks "<<ticks<<" running "<<before.running<<" argument "<<before.argument
                 <<" current "<<next<<" activity "<<boot.RoomActivity().started_command.value_or(0)<<'\n';
        check(clock.SetMicroseconds(drained + 600000000), "Cannot reach next selection");
        boot.SetUpdateCalendar(calendar, 456789);
        Step(boot, music, effects, 0x20);
        const int third = boot.PreloadMusic();
        if (scenario==RotationCase::invitation) {
            const auto after=boot.RoomConversation();
            check(before.running && before.argument==6 && after.running && after.argument==6 &&
                  before.serial==after.serial && !boot.RoomTeaching().menu_open,
                  "A due invitation lost the room controls");
            check(third==-1 && boot.PendingMusic()==-1 && !boot.SceneMusicFade() &&
                  music.playing_bank_==next && music.Playing() &&
                  Inspect(music.player_).generation==tail.generation+1,"An invitation failed to postpone music");
            Cursor(music.player_,tail.generation+1,600000000);
            std::cout<<"Invitation held controls "<<after.argument<<" music "<<next<<" menu 0 preload 0\n";
            return;
        }
        check(!before.running, "Menu test reached a busy conversation");
        check(boot.RoomTeaching().menu_open && third >= 9 && third <= 14 && third != next &&
              music.PreparedClip(third) && !boot.SceneMusicFade() && music.playing_bank_ == next,
              "Menu press on the deadline suppressed the earlier music owner");
        std::cout << "Music rotation banks " << previous << ' ' << next << ' ' << third
                  << " waits 600 180 600 outgoing 53 incoming 27 frames " << length
                  << " queues " << tail.generation + 1 << '\n';
        // Use the menu that opened on the deadline. The pending bank first
        // has to take over the room, then yield to the outing and home music.
        TravelMusic(boot, music, effects, clock, drained, next, third, noon, reference);
    }

    static void TravelMusic(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects,
                            audio::ScopedNullClock& clock, U64 previous_start, int current, int pending,
                            const audio::SampleLoop (&bounds)[6], const TitleEffects& reference) {
        auto now = previous_start + 600000000;
        auto queued_at = previous_start;
        auto generation = Inspect(music.player_).generation;
        unsigned fades = 0, loads = 0, starts = 0;
        unsigned silent_ticks[2]{};
        int destination = 0, scene = 0;
        int banks[3]{pending, -1, -1};
        bool offered = false, hidden = false, returned = false;
        // Circle on the outing row lands during the pending 53-step rotation
        // fade. Observe the actual three PCM queues, before host mixing.
        struct Live { std::size_t channel; Queue initial; U64 since, end; };
        std::vector<Live> overlap;
        std::set<U64> edges;
        const auto track = [&](std::size_t index, U64 since, U64 duration) {
            const auto& channel = index ? *effects.menu_.at(index - 1) : music.player_;
            const auto state = Inspect(channel);
            const auto end = since + duration;
            check(state.playing && !state.loop && !state.device_unavailable && end > now + 1,
                  "Missing overlap on outing confirmation");
            Cursor(channel, state.generation, now - since);
            overlap.push_back({index, state, since, end});
            edges.insert(end - 1);
            edges.insert(end);
        };
        const auto frame = [&](unsigned buttons = 0) {
            now += 33367;
            // Observe the last frame and retirement before any slot can be reused.
            while (!edges.empty() && *edges.begin() <= now) {
                const auto at = *edges.begin();
                edges.erase(edges.begin());
                check(clock.SetMicroseconds(at), "Trip voice clock reversed");
                for (const auto& live : overlap) {
                    if (at > live.end) continue;
                    const auto& channel = live.channel ? *effects.menu_.at(live.channel - 1) : music.player_;
                    Cursor(channel, live.initial.generation, at - live.since);
                    const auto state = Inspect(channel);
                    check(state.clip == live.initial.clip && !state.loop && state.playing == (at < live.end),
                          "Trip voice cut off, replaced or still live after its last sample");
                }
            }
            check(clock.SetMicroseconds(now), "Trip audio clock reversed");
            const bool confirming = !starts && buttons == circle;
            std::vector<U64> prior;
            if (confirming)
                for (const auto& channel : effects.menu_) prior.push_back(Inspect(*channel).generation);
            Step(boot, music, effects, buttons);
            check(!boot.RoomConversation().boundary_pc && !boot.RoomActivity().boundary_pc,
                  "Trip stopped at an unsupported command");
            bool requested = false, consumed = false;
            for (const auto& event : boot.DepartureEvents()) {
                const auto field = [&](std::string_view key) {
                    for (const auto& f : event.values) if (f.first == key) return int(f.second);
                    throw std::runtime_error("Missing travel music field");
                };
                const std::string_view name = event.name;
                if (name == "scheduled-navigation") {
                    if (field("show")) {
                        const auto call = boot.RoomConversation();
                        check(scene && scene == destination && call.running && call.argument == 6 && !offered,
                              "Expected one deferred invitation at the destination");
                        offered = true;
                        // The invitation expires in game minutes. Audio keeps its own cursor.
                        auto calendar = boot.Calendar();
                        calendar[2] += 2;
                        boot.SetUpdateCalendar(calendar, 456789);
                    } else {
                        check(offered && !hidden, "Unexpected trip invitation dismissal");
                        hidden = true;
                    }
                } else if (name == "scheduled-room-return") {
                    check(hidden && !returned && field("event") == 0, "Unexpected trip invitation return");
                    returned = true;
                } else if (name == "selected") {
                    check(!destination && field("kind") > 0 && field("kind") <= 19, "Invalid trip choice");
                    destination = field("kind");
                } else if (name == "requested") {
                    check(!requested && starts >= 1 && starts <= 2 && destination &&
                          field("scene") == (starts == 1 ? destination : 0), "Trip fade out of order");
                    requested = true;
                } else if (name == "consumed") {
                    check(!consumed && loads < 2 && field("period") == 2 &&
                          field("scene") == (loads ? 0 : destination) && destination,
                          "Wrong scene on the music prefetch");
                    scene = field("scene");
                    const int bank = field("bank");
                    check(bank >= 9 && bank <= 13, "Outing used a bank outside the noon group");
                    banks[++loads] = bank;
                    consumed = true;
                }
            }
            const int preload = boot.PreloadMusic(), bank = boot.RequestedMusic();
            const bool fade = boot.SceneMusicFade();
            check((preload >= 0) == consumed && (!consumed || (preload == banks[loads] &&
                  loads == starts && loads < fades && music.PreparedClip(preload))),
                  "Music was not prepared on scene transfer");
            if (fade) {
                check(fades == starts && starts <= 2 && !consumed && bank < 0 && current >= 9 &&
                      (requested == (starts > 0)) && music.playing_bank_ == -1, "Extra or missing trip fade");
                const auto loop = bounds[current - 9];
                auto first = Frames(now - queued_at, 44100);
                while (first >= loop.end_frame) first -= loop.end_frame - loop.begin_frame;
                Music(music, current, first, 105, 0, loop, starts ? 4 : 2);
                queued_at = now;
                ++fades;
                ++generation;
                current = -1;
            } else if (bank >= 0) {
                check(!requested && !consumed && current == -1 && starts == loads && starts < 3 &&
                      fades == starts + 1 && bank == banks[starts] && music.playing_bank_ == bank &&
                      music.Playing() && boot.PendingMusic() == -1, "Wrong bank after room transfer");
                Music(music, bank, 0, starts ? 105 : 0, 105, bounds[bank - 9], 4, starts == 0);
                queued_at = now;
                current = bank;
                ++starts;
                ++generation;
            } else check(!requested, "Leaving a scene failed to fade music");
            Cursor(music.player_, generation, now - queued_at);
            if (confirming) {
                // Preload on opening, fade on update 2, Down on 32, Circle on 50.
                const auto& cues = boot.RoomEffects();
                check(overlap.empty() && fades == 1 && !starts && now - queued_at == 48 * 33367 &&
                      cues.size() >= 2, "Outing confirm missed the outgoing song or menu pair");
                track(0, queued_at, Due((44100ULL * 1001 * 53 + 29999) / 30000, 44100));
                // The menu appends its two requests after any motion cues.
                // PlayOneShot fills retired slots in ascending order, then appends.
                std::vector<std::size_t> submitted;
                for (std::size_t i = 0; i < effects.menu_.size(); ++i) {
                    const auto old = i < prior.size() ? prior[i] : 0;
                    const auto next = Inspect(*effects.menu_[i]).generation;
                    if (next == old) continue;
                    check(next == old + 1, "Overwrote a new outing sound");
                    submitted.push_back(i + 1);
                }
                check(submitted.size() >= 2 && submitted.size() <= cues.size(), "Lost simultaneous outing sounds");
                for (unsigned i = 0; i < 2; ++i) {
                    const auto seq = i ? 14u : 4u;
                    const auto& cue = cues[cues.size() - 2 + i];
                    check(cue.bank == 5 && !cue.group && cue.sequence == seq && !cue.scaled && cue.volume == 128,
                          "Wrong outing confirm or menu close request");
                    const auto& note = reference.room_notes_.at({5,0,seq}).value();
                    track(submitted[submitted.size() - 2 + i], now, Due(note.samples.size(), note.rate));
                    TitleEffectTests::CheckPcm(note, {overlap.back().initial.clip, false}, 70);
                }
            }
            if (!music.Playing()) {
                check(current < 0 && starts && starts <= 2 && fades == starts + 1, "Silent interval outside the scene transition");
                ++silent_ticks[starts-1];
            }
        };
        const auto press = [&](unsigned pad) {
            frame();
            frame(pad);
            for (unsigned i = 0; i < 16; ++i) frame();
        };
        const auto choose = [&] {
            for (unsigned i = 0; i < 30; ++i) frame();
            check(boot.RoomTeaching().menu_open && !boot.RoomTeaching().menu_cursor, "Trip menu not ready");
            press(0x40);
            press(circle);
        };
        const auto activity = [&](unsigned serial, unsigned expected) {
            for (unsigned i = 0; i < 6400; ++i) {
                frame();
                const auto& next = boot.RoomActivity();
                if (starts == expected && next.serial > serial && next.started_command &&
                    next.inputs.scene == scene && next.remaining_ticks > 8) return *next.started_command;
            }
            const auto& state=boot.RoomActivity();
            std::cerr << "Trip music starts " << starts << "/" << expected
                      << " scene " << scene << " activity scene " << state.inputs.scene
                      << " activity " << serial << " -> " << state.serial
                      << " selected " << state.selected_command.value_or(0)
                      << " started " << state.started_command.value_or(0)
                      << " delay " << state.remaining_ticks
                      << " menu " << boot.RoomTeaching().menu_open
                      << " questions " << boot.RoomConversation().option_count << '\n';
            throw std::runtime_error("No activity after the music resumed");
        };
        const auto before = boot.RoomActivity().serial;
        choose();
        for (unsigned i = 0; i < 6400 && !boot.RoomConversation().option_count; ++i) frame();
        check(boot.RoomConversation().option_count > 1, "No available destination after music change");
        press(circle);
        const auto away = activity(before, 2);
        check(returned, "Away activity bypassed the deferred invitation");
        check(scene && scene == destination, "Activity not on selected outing");
        const auto prior = boot.RoomActivity().serial;
        for (unsigned i = 0; i < 80 && !boot.RoomTeaching().menu_open; ++i) press(0x20);
        choose();
        const auto home = activity(prior, 3);
        check(overlap.size() == 3 && edges.empty(), "Incomplete outing fade and menu retirements");
        check(!scene && loads == 2 && fades == 3 && starts == 3 && current == banks[2] &&
              music.Playing() && silent_ticks[0] && silent_ticks[1] && !Player::DeviceCount(), "Incomplete trip music return");
        std::cout << "Music outing destination " << destination << " rotation " << banks[0]
                  << " away " << banks[1] << " home " << banks[2] << " activities " << away << ' ' << home
                  << " fades " << fades << " loads " << loads << " starts " << starts
                  << " quiet " << silent_ticks[0] << ' ' << silent_ticks[1] << " devices 0\n";
        // Cancel and then apply each change on the same live room session.
        // The second pair reopens Options after committing the mute.
        for (const int entry : {3, 0})
            for (const bool apply : {false, true})
                PreviewOptions(boot, music, effects, clock, current, bounds[current - 9], entry, apply);
        // The last Apply left BGM at 1. Edit it once with an empty queue.
        PreviewOptions(boot, music, effects, clock, current, bounds[current - 9], 1, true);
        std::cout << "Options audio SE 70 45 15 0 BGM 105 70 35 0 cancel 5 12 home " << current << '\n';
    }

    // Open System after returning home. The setting changed by this pad
    // edge must reach the queues before that edge's own cues are submitted.
    static void PreviewOptions(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects,
                               audio::ScopedNullClock& clock, int home, audio::SampleLoop home_loop,
                               int entry, bool apply) {
        auto generation = Inspect(music.player_).generation;
        check(boot.Options().values == std::array<int,3>{2,3,entry}, "Lost home settings before Options");
        bool stopped = false;
        unsigned ticks = 0, home_due = 0;
        const auto step = [&](unsigned buttons = 0) {
            check(clock.SetMicroseconds(clock.Microseconds() + 33367), "Options clock reversed");
            Step(boot, music, effects, buttons);
            if (!stopped) return;
            ++ticks;
            if (boot.PreloadMusic() >= 0) {
                check(!home_due && boot.PreloadMusic() == home && !boot.Options().visible,
                      "Unexpected preload after stopping Options music");
                home_due = ticks + 36; // The return wipe starts after the view switch.
            }
            check(boot.RequestedMusic() == (ticks == home_due ? home : -1) && !boot.SceneMusicFade(),
                  "Unexpected music request during the silent Options return");
            if (ticks != home_due) {
                const auto queue = Inspect(music.player_);
                check(!queue.clip && !queue.playing && queue.generation == generation,
                      "Options submitted music before the room requested it");
            }
        };
        for (unsigned i = 0; i < 80 && !boot.RoomTeaching().menu_open; ++i) {
            step();
            step(0x20);
        }
        check(boot.RoomTeaching().menu_open && !boot.RoomTeaching().menu_cursor, "Missing home menu");
        for (unsigned i = 0; i < 12; ++i) step();
        step(0x10);
        check(boot.RoomTeaching().menu_cursor == 6, "Missing System row");
        step(circle);
        for (unsigned i = 0; i < 24; ++i) step();
        step(circle);

        constexpr audio::SampleLoop dayori{19733, 1713431};
        U64 since = 0, first = 0;
        for (unsigned i = 0; i < 120 && !boot.Options().active; ++i) {
            step();
            if (boot.RequestedMusic() == 2) {
                check(!since, "Options restarted the music");
                since = clock.Microseconds();
                Cursor(music.player_, ++generation, 0);
                Music(music, 2, 0, entry * 35, entry * 35, dayori);
            }
        }
        check(since && boot.Options().active && !boot.Options().row, "Options music or input missing");
        int prior = entry;
        const auto sample = [&](unsigned key, int se, int bgm, unsigned expected) {
            std::vector<U64> before;
            for (const auto& channel : effects.menu_) before.push_back(Inspect(*channel).generation);
            step(key);
            const bool cancel = key == 0x4000;
            const auto& cues = boot.RoomEffects();
            check(boot.Options().values == std::array<int,3>{2,se,bgm} &&
                  !boot.RequestedEffects() && cues.size() == expected, "Wrong live Options state or cue count");
            constexpr unsigned levels[]{0,15,45,70};
            unsigned heard = 0;
            for (std::size_t i = 0; i < effects.menu_.size(); ++i) {
                const auto voice = Inspect(*effects.menu_[i]);
                const U64 old = i < before.size() ? before[i] : 0;
                if (voice.generation == old) continue;
                check(heard < cues.size() && voice.generation == old + 1 && voice.playing &&
                      !voice.elapsed_frames && !voice.loop, "Unexpected Options voice");
                const unsigned seq = cancel ? (heard ? 12 : 5) : 6;
                const auto& cue = cues[heard++];
                check(cue.bank == 5 && !cue.group && cue.sequence == seq && !cue.scaled && cue.volume == 128,
                      "Wrong Options cue order");
                TitleEffectTests::CheckPcm(effects.room_notes_.at({5,0,seq}).value(), {voice.clip,false}, levels[se]);
            }
            if (stopped) {
                check(heard == cues.size() && music.gain_ == bgm * 35,
                      "Stopped music lost the Options cue or selected gain");
                prior = bgm;
                return;
            }
            check(heard == cues.size() && music.playing_bank_ == 2, "Lost Options cue or song");
            if (bgm != prior) {
                first += Frames(clock.Microseconds() - since, 44100);
                since = clock.Microseconds();
                ++generation;
                Music(music, 2, first, bgm * 35, bgm * 35, dayori);
                prior = bgm;
            }
            Cursor(music.player_, generation, clock.Microseconds() - since);
        };
        const auto edit = [&](unsigned key, int se, int bgm) {
            step();
            sample(key, se, bgm, key == 0x4000 ? 2u : 1u);
        };
        // Feed the native mappers without polling a device. Each sample checks
        // both the event list and every newly queued voice, including quiet ticks.
        WindowsKeyboard keyboard;
        ControllerButtonLatch latch;
        const auto buttons = [&](std::uint16_t pad = 0) {
            return keyboard.Read() | latch.Read(MapXInputGamepad(pad, 0, 0).buttons);
        };
        if (entry == 3 && !apply) {
            sample(buttons(), 3, entry, 0);
            for (unsigned age = 0; age <= 14; ++age) {
                sample(buttons(XINPUT_GAMEPAD_DPAD_DOWN), 3, entry, age == 0 || age == 10);
                check(boot.Options().row == (age < 10 ? 1 : 2), "Held Down wrapped the Options list");
            }
            sample(buttons(), 3, entry, 0);
            sample(buttons(XINPUT_GAMEPAD_DPAD_DOWN), 3, entry, 1);
            check(!boot.Options().row, "Fresh Down did not wrap the Options list");
            sample(buttons(), 3, entry, 0);
        }
        // Only the original cancel pass edits both sliders.
        const int se = entry == 3 && !apply ? 0 : 3;
        edit(0x40, 3, entry);
        if (se == 0) {
            sample(buttons(), 3, entry, 0);
            constexpr int extended = 1 << 24, repeat = 1 << 30;
            for (unsigned age = 0; age <= 16; ++age) {
                check(keyboard.Press(VK_LEFT, extended | (age ? repeat : 0)), "Missing Left mapping");
                // The pad joins the same direction mid-hold. No second edge.
                const auto key = buttons(age >= 7 ? XINPUT_GAMEPAD_DPAD_LEFT : 0);
                const int level = age < 10 ? 2 : age < 12 ? 1 : 0;
                sample(key, level, entry, age == 0 || age == 10 || age == 12);
            }
            check(keyboard.Release(VK_LEFT, extended), "Missing Left release");
            sample(buttons(), 0, entry, 0);
        }
        edit(0x40, se, entry);
        if (entry == 3)
            for (int level = 2; level >= 0; --level) edit(0x80, se, level);
        else {
            if (entry == 1) {
                // A stopped queue is different from a live loop at gain zero.
                music.Stop();
                stopped = true;
            }
            edit(0x20, se, entry + 1);
        }
        if (apply) {
            step();
            step(circle);
            for (unsigned i = 0; i < 24; ++i) step();
            check(boot.Options().prompt_choice == 0, "Missing Options Yes prompt");
            if (entry == 3) {
                // The choice prompt emits cue 6 on repeats constrained at No.
                for (unsigned age = 0; age <= 12; ++age) {
                    sample(buttons(XINPUT_GAMEPAD_DPAD_RIGHT), 3, prior, age == 0 || age == 10 || age == 12);
                    check(boot.Options().prompt_choice == 1, "Held Right wrapped the Yes/No cursor");
                }
                sample(buttons(), 3, prior, 0);
                sample(buttons(XINPUT_GAMEPAD_DPAD_LEFT), 3, prior, 1);
                check(!boot.Options().prompt_choice, "Could not return to Yes");
                sample(buttons(), 3, prior, 0);
            }
            step(circle);
        } else edit(0x4000, 3, entry);
        const int kept = apply ? prior : entry;
        for (unsigned i = 0; i < 90 && boot.RequestedMusic() != home; ++i) step();
        check(!boot.Options().visible && boot.RequestedMusic() == home && music.playing_bank_ == home &&
              boot.Options().values == std::array<int,3>{2,3,kept}, "Wrong home bank or settings");
        Cursor(music.player_, generation + 1, 0);
        Music(music, home, 0, kept * 35, kept * 35, home_loop);
    }

    // Stress the queues at the handoff. These requests cover the catalogue
    // independently of which events a player can cause during a rotation.
    struct RotationEffects {
        using Key = TitleEffectTests::Key;
        const TitleEffects& reference;
        TitleEffects output;
        std::vector<Key> keys;
        std::vector<Queue> active;
        std::set<U64> times;
        U64 start{},frames{},speech{};
        unsigned round{},finished{};

        RotationEffects(const TitleEffects& source,const std::filesystem::path& directory)
            : reference(source),output(directory) {
            output.SetVolumeSetting(3);
            for(const auto& [key,note]:reference.room_notes_) {
                check(note.has_value()==TitleEffectTests::InCatalogue(key),"Wrong simultaneous voice set");
                if(note) keys.push_back(key);
            }
            check(keys.size()==283,"Missing effects at room track changes");
        }

        const Player& Channel(size_t i) const {
            return i?*output.menu_.at(i-1):output.character_;
        }

        void Observe(const TitleEffects::Note& note,unsigned gain) {
            const bool character=active.empty();
            const auto voice=Inspect(Channel(active.size()));
            check(voice.playing && voice.generation==round+1 && !voice.loop &&
                  !voice.elapsed_frames && !voice.device_unavailable,"Unexpected voice generation");
            TitleEffectTests::CheckPcm(note,{voice.clip,character},gain);
            const auto end=Due(note.samples.size(),note.rate);
            check(end>1,"Empty effect at the track change");
            times.insert(end-1);
            times.insert(end);
            (character?speech:frames)+=voice.clip->FrameCount();
            active.push_back(voice);
        }

        void Launch(U64 now) {
            start=now;
            active.clear();
            times.clear();
            check(output.Play(3),"Cannot start the independent character voice");
            Observe(reference.room_notes_.at({5,0,3}).value(),70);
            for(size_t i=round;i<keys.size();i+=84) {
                const auto [bank,group,number]=keys[i];
                check(output.Play({bank,group,number,127,true}),"Cannot submit a rotation effect");
                Observe(reference.room_notes_.at(keys[i]).value(),93);
            }
            check(active.size()==(round<31?5:4) && output.menu_.size()==4,
                  "A live cue was overwritten or a finished channel was lost");
            Positions(now);
        }

        void Positions(U64 now) const {
            for(size_t i=0;i<active.size();++i) {
                const auto& player=Channel(i);
                Cursor(player,active[i].generation,now-start);
                check(Inspect(player).clip==active[i].clip,"Track change replaced an effect buffer");
            }
        }

        void Complete(audio::ScopedNullClock& clock,const Player& music,const Queue& incoming) {
            Positions(start+1);
            for(auto us:times) {
                check(clock.SetMicroseconds(start+us),"Effect clock reversed");
                Positions(start+us);
                Cursor(music,incoming.generation,us-1);
                check(Inspect(music).clip==incoming.clip,"A voice ending replaced the new song");
            }
            for(size_t i=0;i<active.size();++i) {
                check(!Channel(i).IsPlaying(),"An effect survived its final sample");
                ++finished;
            }
            ++round;
        }

        void Summary() const {
            check(round==84 && finished==367 && frames==3716288 && speech>0,
                  "Incomplete effects across rotation boundaries");
            std::cout<<"Timed overlap effects "<<keys.size()<<" frames "<<frames
                     <<" character "<<round<<" frames "<<speech<<" completed "<<finished<<'\n';
        }
    };

    // The title path above exercises real room inputs. Here we enumerate the
    // timer draws with a private sample clock and the same two queued streams.
    static void CheckRotationQueues(StartupCoordinator& session,const std::filesystem::path& directory,
                                    const TitleEffects& reference) {
        RotationEffects voices(reference,directory);
        using Cue = RoomMusicTimer::Cue;
        using Change = TitleBgm::Change;
        audio::ScopedNullClock clock;
        TitleBgm music(session,directory);
        std::set<int> verified;
        const auto bounds = [&](int bank) {
            const auto& want=TitleMusicTests::Bank(bank);
            const auto* source=music.PreparedClip(bank);
            check(bank>=6 && source && source->sample_rate==44100 && source->channels==2 &&
                  source->FrameCount()==want.frames && want.loop_begin>=0 &&
                  U64(want.loop_begin)<want.frames,"Unexpected room soundtrack");
            if(verified.insert(bank).second) {
                check(core::sha256_hex(reinterpret_cast<const std::uint8_t*>(source->samples.data()),
                                       source->samples.size()*2)==want.digest,"Different rotation source PCM");
            }
            return audio::SampleLoop{U64(want.loop_begin),want.frames};
        };

        // Include draws that resolve to the same bank by different routes.
        constexpr int edges[]{6,9,15,18,25};
        constexpr U64 period=600000000, tail_frames=(44100ULL*1001*53+29999)/30000;
        std::set<std::pair<int,int>> pairs;
        std::set<int> started;
        unsigned cases=0,draws=0;
        U64 steady=0,fades=0,arrivals=0;
        for(unsigned group=0;group<4;++group) {
            const int lo=edges[group],hi=edges[group+1];
            for(int old=lo;old<hi;++old) for(int pick=lo;pick+1<hi;++pick) {
                const auto origin=clock.Microseconds();
                check(music.Start(old),"Cannot queue the current room music");
                const auto current=bounds(old);
                Music(music,old,0,105,105,current);
                const auto original=Inspect(music.player_);
                steady+=original.clip->FrameCount();
                RoomMusicTimer timer;
                // Bank 18 reaches its deadline at midnight. Keep sample time
                // monotonic while correcting the calendar on two routes to 19.
                constexpr U64 minute=60000000;
                const U64 wall_start=old==18 ? 1440*minute-period : origin;
                U64 correction=0;
                timer.Arm(wall_start);
                const auto tick=[&] {
                    const U64 wall=wall_start+(clock.Microseconds()-origin)-correction;
                    return timer.Advance(wall,old,true,music.Playing(),
                                         music.PreparedClip(timer.NextBank())!=nullptr,
                                         [&] {++draws;return unsigned(pick-lo);});
                };
                const auto due=origin+period;
                check(clock.SetMicroseconds(due-1) && tick()==Cue::none &&
                      clock.SetMicroseconds(due) && tick()==Cue::preload,"Wrong rotation deadline");
                const int next=timer.NextBank();
                if (old==18 && pick==19) correction=minute; // bank chosen, still loading
                check(next==pick+int(pick==old) && music.Prepare(next) && tick()==Cue::none,
                      "Rotation changed or skipped the selected track");
                const auto incoming=bounds(next);
                Cursor(music.player_,original.generation,period);
                const auto offset=Inspect(music.player_).cursor_frame;
                const auto [begin,end]=current;
                const auto first=begin+(Frames(period,44100)-begin)%(end-begin);
                check(tick()==Cue::fade && music.FadeOut(Change::rotation),"Missing timed rotation fade");
                Music(music,old,first,105,0,current,2);
                const auto tail=Inspect(music.player_);
                fades+=tail.clip->FrameCount();
                const auto drained=due+Due(tail_frames,44100);
                if (old==18 && pick==18) correction=minute; // outgoing fade already queued
                check(tail.generation==original.generation+1 && tail.clip->FrameCount()==tail_frames &&
                      clock.SetMicroseconds(drained-1) && tick()==Cue::none,"Live tail was replaced");
                Cursor(music.player_,tail.generation,drained-due-1);
                voices.Launch(drained-1);
                check(clock.SetMicroseconds(drained) && tick()==Cue::start &&
                      timer.NextBank()==next && draws==cases+1,"Missing or repeated replacement draw");
                Cursor(music.player_,tail.generation,drained-due);
                check(music.Start(next,Change::rotation) && music.playing_bank_==next,"Wrong replacement music");
                Music(music,next,0,0,105,incoming,4,true);
                const auto queued=Inspect(music.player_);
                arrivals+=queued.clip->FrameCount();
                voices.Complete(clock,music.player_,queued);
                const auto wrap=Due(queued.loop->end_frame,44100);
                check(clock.SetMicroseconds(drained+wrap),"Cannot reach the next song loop");
                Cursor(music.player_,tail.generation+1,wrap);
                std::cout<<"Room rotation from "<<old<<" draw "<<pick-lo<<" to "<<music.playing_bank_
                         <<" offset "<<offset<<" fade "<<tail.clip->FrameCount()
                         <<" restart "<<Inspect(music.player_).cursor_frame<<" simultaneous "<<voices.active.size()<<'\n';
                music.Stop();
                check(!music.Playing(),"Rotated song outlived its scene");
                pairs.emplace(old,next);
                started.insert(next);
                ++cases;
            }
        }
        voices.Summary();
        check(verified.size()==19 && started==verified && cases==84 && pairs.size()==73 &&
              draws==cases,"Incomplete rotation coverage");
        std::cout<<"Timed music banks "<<verified.size()<<" draws "<<draws<<" pairs "<<pairs.size()
                 <<" steady "<<steady<<" fades "<<fades<<" arrivals "<<arrivals<<" loops "<<cases<<'\n';
    }

    static void CheckPicker() {
        using Cue = RoomMusicTimer::Cue;
        unsigned cases = 0, draws = 0;
        constexpr int edges[]{6, 9, 15, 18, 25};
        for (int group = 0; group < 4; ++group) {
            const int lo = edges[group], hi = edges[group + 1];
            for (int current = lo; current < hi; ++current) {
                for (int desired = lo; desired < hi - 1; ++desired) {
                    const auto draw = [&] { ++draws; return unsigned(desired - lo); };
                    const unsigned before = draws;
                    RoomMusicTimer timer;
                    timer.Arm(111);
                    const auto tick = [&](U64 now, bool free, bool playing, bool ready = true) {
                        return timer.Advance(now, current, free, playing, ready, draw);
                    };
                    constexpr U64 late = 612345678, retry = late + 180000000;
                    check(tick(600000110, true, true) == Cue::none &&
                          tick(late, false, true) == Cue::none &&
                          tick(retry-1, true, true) == Cue::none && draws == before,
                          "Late busy retry consumed a draw or reused the old deadline");
                    check(tick(retry, true, true) == Cue::preload &&
                          timer.NextBank() == desired + int(desired == current), "Wrong group or repeated bank");
                    check(tick(retry, false, true, false) == Cue::none &&
                          tick(retry, false, true, false) == Cue::none &&
                          tick(retry, false, true) == Cue::none &&
                          tick(retry, false, true) == Cue::fade &&
                          tick(retry, false, true) == Cue::none &&
                          tick(retry, false, false) == Cue::start && draws == before + 1,
                          "Preparation or retirement polled the controller or redrew");
                    timer.Clear();
                    check(timer.NextBank() == -1 && tick(retry, true, true) == Cue::none,
                          "The old request survived a scene change");
                    ++cases;
                }
            }
        }
        check(cases == 84 && draws == cases, "Incomplete room music selection matrix");
        std::cout << "Music picker groups 4 current 19 cases " << cases << " draws " << draws
                  << " alternates 8 14 17 24\n";
    }
