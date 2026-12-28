// Included in RoomAudioFrameTests. Follow the actual room voice after
// the gift screen has restored it. Only the test's clocks advance.
    static void Rotate(StartupCoordinator& session, BootToDisplay& boot, const std::filesystem::path& game) {
        check(Player::UsesNullOutput() && !Player::DeviceCount(), "Rotation requires null output");
        const auto directory = game / "assets/audio";
        TitleEffects reference(directory);
        reference.LoadRoomNotes();
        CheckPicker();
        CheckRotationQueues(session,directory,reference);
        Natural(session, boot, directory, reference, RotationCase::menu);

        // Independent local calendar input. The first idle pause expires just
        // before the next deadline, so an invitation owns the room controls.
        auto invited = std::make_unique<BootToDisplay>();
        const std::array<std::uint8_t,16> date{0xea,0x07,12,0,28,0,17,0,13,0,6};
        check(invited->Initialize() && invited->InitializeClock(date,1798477986u) &&
              invited->MountDataArchive(game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
              invited->PrepareTitle(), "Cannot start the independent rotation scene");
        Natural(session, *invited, directory, reference, RotationCase::invitation);
    }

    static void Rotation(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects,
                         audio::ScopedNullClock& clock, unsigned display, int previous, unsigned since,
                         RotationCase scenario) {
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
        Step(boot, music, effects);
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
                timer.Arm(origin);
                const auto tick=[&] {
                    return timer.Advance(clock.Microseconds(),old,true,music.Playing(),
                                         music.PreparedClip(timer.NextBank())!=nullptr,
                                         [&] {++draws;return unsigned(pick-lo);});
                };
                const auto due=origin+period;
                check(clock.SetMicroseconds(due-1) && tick()==Cue::none &&
                      clock.SetMicroseconds(due) && tick()==Cue::preload,"Wrong rotation deadline");
                const int next=timer.NextBank();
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
