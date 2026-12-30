// Isolate the deadline and command handshakes with independently sampled
// actor frames. CheckRoomNight below exercises the actual packaged actors.
void CheckSleepControls() {
    using namespace dokodemo::gameplay;
    using State=RoomActivityPhase::State;
    const unsigned start=1440u*30+21*60;
    auto now=start+10;
    dokodemo::recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"sleep controls");
    RoomActivityPhase phase;
    phase.Enter(start,rng);
    phase.EnterUnscheduledLoop();
    phase.SetAmbientDeadline(start+120);
    RoomActivityFrame f{5,true,3,0,1,0,true,{},false};
    f.television=true;
    const auto advance=[&](unsigned entered=0,bool ready=false) {
        f.started=entered ? std::optional<unsigned>(entered) : std::nullopt;
        f.ready=ready;
        phase.Advance(now,f,rng);
    };
    auto expected=rng;
    advance();
    Require(phase.state()==State::prepare_control && !phase.control_command(),
            "Sleep interrupted a locked posture");
    // When the actor switches the TV off during the wait, only the light
    // remains. Verify both possibilities from the same paused owner.
    const auto waiting=phase;
    f.locked=f.television=false;
    advance();
    Require(phase.control_command()==154u,"Duplicate TV request after GAME28 changed");
    phase=waiting;
    f.television=true;
    advance();
    Require(phase.control_command()==156u,"Sleep left the TV on");
    advance(154,true);
    Require(phase.state()==State::wait_control,"Lamp receipt returned from the TV request");
    f.television=false;
    advance(156,true);
    advance();
    Require(phase.control_command()==154u && rng.Snapshot().seed==expected.Snapshot().seed,
            "Sleep selected a position before switching the light off");
    f.lamp=false;
    advance(154,true);
    advance();
    const auto place=157u+expected.NextC3234()%5;
    Require(phase.control_command()==place && rng.Snapshot().seed==expected.Snapshot().seed,
            "Wrong position draw");
    advance(place);
    Require(!phase.control_command() && rng.Snapshot().seed==expected.Snapshot().seed,
            "Sleep drew its heading without waiting for the movement");
    advance(0,true);
    advance();
    const auto heading=178u+expected.NextC3234()%8;
    Require(phase.control_command()==heading && rng.Snapshot().seed==expected.Snapshot().seed,
            "Wrong heading draw");
    advance(heading,true);
    advance();
    Require(phase.control_command()==144u,"Expected to sit before lying down");
    f.posture=3;
    advance(144,true);
    advance();
    advance();
    Require(phase.control_command()==145u && !phase.mood_write(),"Sleep began before lying down");
    f.posture=7;
    now+=4; // The timer originates on return, even after a slow movement.
    advance(145,true);
    advance();
    advance();
    const auto deadline=now+5+expected.NextC3234()%6;
    Require(phase.state()==State::select && phase.mood_write()==4 &&
            rng.Snapshot().seed==expected.Snapshot().seed,"Wrong first dream deadline");
    f.mood=4;
    const auto next=[&](unsigned minute) {
        phase.FinishSelection({}, {}, true, rng);
        const auto pause=30u+expected.NextC3234()%31;
        now=minute;
        for (unsigned i=0;i<pause;++i) advance();
        Require(phase.state()==State::select,"Sleeping turn did not complete");
    };
    next(deadline-1);
    Require(!phase.mood_write() && rng.Snapshot().seed==expected.Snapshot().seed,
            "Changed sleep phase before the deadline");
    next(deadline);
    const int mood=expected.NextC3234()%5 ? 4 : 5;
    expected.NextC3234(); // A second draw schedules the following update.
    Require(phase.mood_write()==mood && rng.Snapshot().seed==expected.Snapshot().seed,
            "Sleep phase or timer redraw differs");
}

// Controlled civil minutes enter through PostProfile::Draw. Every transition
// between samples uses the room's own action selector, actor and input gate.
struct NightRoom : ContinuousRoom {
    using ContinuousRoom::ContinuousRoom;
    std::vector<unsigned> controls;
    static constexpr unsigned turn_ticks=9600;

    void NextDay() {
        if (++calendar[4]<=unsigned(dokodemo::gameplay::ProfileMonthDays(calendar[6],calendar[5]))) return;
        calendar[4]=1;
        if (++calendar[5]>12) { calendar[5]=1; ++calendar[6]; }
    }

    dokodemo::gameplay::RoomActivitySnapshot Turn(unsigned hour,unsigned minute) {
        calendar[3]=hour;
        calendar[2]=minute;
        controls.clear();
        const auto prior=room.activity_snapshot().serial;
        for (unsigned tick=0;tick<turn_ticks;++tick) {
            Step();
            for (const auto& event:room.departure_events()) {
                const std::string_view name=event.name;
                if (name=="room-control-request") controls.push_back(event.values.at(0).second);
                if (name=="scheduled-navigation" && event.values.at(0).second) {
                    // A newly due morning invitation gets its normal two minutes.
                    Require(hour==8 && minute==1 && calendar[2]==1,"Unexpected overnight invitation");
                    calendar[2]=3;
                }
            }
            const auto current=room.activity_snapshot();
            if (current.boundary_pc || room.conversation_snapshot().boundary_pc) {
                std::cerr<<"Night boundary "<<std::hex<<current.boundary_pc<<" / "
                         <<room.conversation_snapshot().boundary_pc<<std::dec<<" at "<<frames<<std::endl;
                throw std::runtime_error("Unfinished night turn");
            }
            if (current.serial==prior || current.remaining_ticks<=3 || !current.started_command) continue;
            Require(current.selected_command==current.started_command && current.actor_wait_released &&
                    current.pause_ticks>=30 && current.pause_ticks<=60,"Missing actor return and pause");
            std::cout<<"Night "<<hour<<":"<<minute<<" mood "<<current.inputs.mood<<" posture "
                     <<current.inputs.actor_field50<<" activity "<<*current.started_command<<" controls";
            for (auto command:controls) std::cout<<" "<<command;
            std::cout<<" frame "<<frames<<std::endl;
            return current;
        }
        throw std::runtime_error("Night turn never reached a completed activity");
    }

    void FallAsleep() {
        Start(1,1);
        Until([&]{return room.activity_snapshot().remaining_ticks>3;},"No evening activity",6400);
        Require(Turn(21,4).inputs.mood==3,"Missing quiet-hours mood before the sleep deadline");
        const auto asleep=Turn(21,10);
        Require(asleep.inputs.mood==4 && asleep.inputs.actor_field50==7 && !asleep.inputs.game_flag28,
                "Expected sleep posture with TV off");
        const auto place=std::find_if(controls.begin(),controls.end(),[](unsigned c){return c>=157 && c<=161;});
        Require(place!=controls.end() && controls.end()-place>=3 && place[1]>=178 && place[1]<=185 &&
                controls.back()==145,"Sleep position, heading or lying-down action missing");
    }

    // The two existing wake sessions start in separate processes from the
    // same donor. Advance the clock only between natural sleep selections.
    enum class DreamAction { talk, lesson, decline };
    void CheckDream(DreamAction action,unsigned since) {
        auto prior=room.activity_snapshot().serial;
        unsigned minute=calendar[3]*60+calendar[2]+10, start=0, serial=0;
        calendar[3]=minute/60;
        calendar[2]=minute%60;
        // Share the existing turn budget across all draws.
        // Stop before midnight to retain the day-one save assertions.
        while (frames-since<turn_ticks) {
            Step();
            const auto a=room.activity_snapshot();
            Require(!a.boundary_pc && !room.conversation_snapshot().boundary_pc,"Night scheduler stopped");
            if (a.serial==prior || !a.started_command) continue;
            const auto command=*a.started_command;
            Require(a.selected_command==command && !a.inputs.scene && a.inputs.actor_field50==7,
                    "Sleep selector did not start its command at home");
            if (command!=315) {
                Require(!start && (command==313 || command==314) && a.inputs.mood==4,
                        "Unexpected activity while waiting for a dream");
                if (!a.actor_wait_released || !a.remaining_ticks) continue;
                prior=a.serial;
                minute+=10;
                Require(minute<1440,"No scheduled dream before midnight");
                calendar[3]=minute/60;
                calendar[2]=minute%60;
                continue;
            }
            Require(a.inputs.mood==5,"Dream did not start in mood 5");
            if (!start) {
                Require(!a.actor_wait_released,"Missed dream admission");
                start=frames;
                serial=a.serial;
            }
            Require(a.serial==serial,"Another activity replaced the dream");
            // Menu opening consumes ticks. Use it during the live dream,
            // and press Circle directly in the pause after release.
            const bool live=action!=DreamAction::talk;
            if (live ? frames<start+20 : !a.actor_wait_released || a.remaining_ticks<=3) continue;
            Require(a.actor_wait_released!=live,"Wrong dream input window");
            sleep_events.clear();
            if (action==DreamAction::decline) {
                DeclineWake(true);
                // Keep confirmation down as the controller returns to the room.
                for (unsigned i=0;i<8;++i) Step(0x2000);
                const auto next=room.activity_snapshot();
                const auto& e=sleep_events;
                Require(sleep_serial==serial && !sleep_released && e.size()==2 &&
                        std::string_view(e[0].name)=="sleep-check" && e[0].values.at(1).second==5 &&
                        std::string_view(e[1].name)=="sleep-check-return" && !e[1].values.at(0).second &&
                        e[1].values.at(1).second==4,"Missed dream completion under the wake question");
                Require(room.room_controller_free() && room.conversation_snapshot().wake_accepted==false &&
                        !next.boundary_pc && next.serial==serial+1 && !next.inputs.scene &&
                        next.inputs.mood==4 && next.inputs.actor_field50==7 && !next.inputs.game_flag28 &&
                        next.selected_command==next.started_command &&
                        (next.started_command==313u || next.started_command==314u),
                        "Held decline did not resume ordinary sleep");
                std::cout<<"Held dream decline resumed activity "<<*next.started_command<<std::endl;
                return;
            }
            const bool lesson=action==DreamAction::lesson;
            Contact(lesson,true);
            const auto& e=sleep_events;
            Require(sleep_serial==serial && sleep_released==a.actor_wait_released && e.size()==3 &&
                    std::string_view(e[0].name)=="sleep-check" &&
                    e[0].values.at(0).second==int(lesson) && e[0].values.at(1).second==(lesson?5:4) &&
                    std::string_view(e[1].name)=="wake-posture" && e[1].values.at(0).second==(lesson?150:146) &&
                    std::string_view(e[2].name)=="sleep-check-return" && e[2].values.at(0).second==1 &&
                    e[2].values.at(1).second==0,"Wrong live mood, wake motion or sleep return");
            std::cout<<"Dream 315 serial "<<a.serial<<" start "<<start<<" released "<<int(a.actor_wait_released)
                     <<" mood "<<e[0].values.at(1).second<<" wake "<<e[1].values.at(0).second<<std::endl;
            return;
        }
        throw std::runtime_error("No scheduled dream input window");
    }

    void DeclineWake(bool held) {
        const auto expected=room.conversation_snapshot().serial+1;
        Step();
        Step(0x2000);
        bool answered=false;
        unsigned replies=0;
        for (unsigned tick=0;tick<6400;++tick) {
            // Keep Circle down across all three 80-sample passes of
            // ASC 315, well short of the question's 5400-update timeout.
            const bool waiting=held && tick<320;
            Step(waiting || (held && answered) ? 0x2000u : 0u);
            const auto state=room.conversation_snapshot();
            Require(!state.boundary_pc,"Sleep question stopped");
            if (waiting) {
                if (tick==319) Require(state.serial==expected && state.option_count==2 &&
                                       !state.wake_accepted.has_value(),"Held Circle answered the wake question");
                continue;
            }
            if (state.serial<expected) continue;
            Require(state.serial==expected && !state.argument && !state.topic_pc && !state.word_entry_interactive,
                    "Declining a wake-up started a normal conversation");
            if (!answered && state.option_count) {
                Require(state.option_count==2,"Wake-up question lacks its second answer");
                Step(0x40); Step(); Step(0x2000);
                answered=true;
            } else if (answered && state.message_revealed && !state.message.empty()) ++replies;
            if (!state.completed) continue;
            Require(answered && replies && !state.running && state.wake_accepted==false,
                    "Missing sleep response to the second answer");
            return;
        }
        throw std::runtime_error("No return to the room after declining a wake-up");
    }

    void DeclineThenWake(bool lesson) {
        DeclineWake(false);
        const auto after_decline=frames;
        const auto asleep=Turn(21,10);
        Require(asleep.inputs.mood==4 && asleep.inputs.actor_field50==7 && controls.empty(),
                "Declined wake-up changed the actor's rest");
        CheckDream(lesson ? DreamAction::lesson : DreamAction::talk,after_decline);
    }
};

enum class NightRoute { morning, talk, lesson };

int CheckRoomNight(const std::filesystem::path& game,const std::filesystem::path& slot,
                   NightRoute route=NightRoute::morning) {
    using namespace dokodemo::gameplay;
    Require(!std::filesystem::exists(game/"savedata"),"Use an isolated installation for night testing");
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    const auto before=RoomSaveOwners::FromActorGraph(saved.actor);
    auto clock=saved.profile.SavedAt();
    clock[3]=21;
    clock[2]=0;
    auto run=std::make_unique<NightRoom>(game,saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing night keyboard");
    run->FallAsleep();
    if (route!=NightRoute::morning) {
        const bool lesson=route==NightRoute::lesson;
        run->DeclineThenWake(lesson);
        const auto contact=run->room.conversation_snapshot();
        Require(contact.wake_accepted==true && run->wake_prompts==unsigned(!lesson),
                "A new action did not follow its own wake-up path");
        Require(run->room.activity_snapshot().inputs.actor_field50!=7,"Room remained asleep after waking up");
        run->Save();
        const auto stored=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
        const auto after=RoomSaveOwners::FromActorGraph(stored.actor);
        Require(run->restored==1 && !run->clears && stored.profile.ReadProfile().actor==actor &&
                stored.profile.SavedAt()==run->calendar &&
                after.day_words[0].children.at(0).word==before.day_words[0].children.at(0).word &&
                after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+unsigned(!lesson),
                "Rejected wake-up or cancelled lesson counted as a conversation");
        std::cout<<"Actor "<<actor<<" stayed asleep then woke for "<<(lesson?"lesson":"talk")
                 <<" prompts "<<run->wake_prompts<<" saved contacts delta "<<unsigned(!lesson)<<std::endl;
        return 0;
    }
    const auto dream=run->Turn(21,20);
    Require((dream.inputs.mood==4 || dream.inputs.mood==5) && dream.inputs.actor_field50==7,
            "A dream update unexpectedly woke the actor");
    run->CheckDream(NightRoom::DreamAction::decline,run->frames);
    run->NextDay();
    const auto last=run->Turn(7,0);
    Require((last.inputs.mood==4 || last.inputs.mood==5) && last.inputs.actor_field50==7 &&
            run->clears==1 && !run->scheduled,"Sleep ended before the inclusive 07:00 boundary");
    const auto awake=run->Turn(7,1);
    // Turn waited for the dream to finish, including its return to mood 4.
    Require((last.inputs.mood!=5 || last.started_command==315u) && awake.inputs.mood==3 &&
            !run->controls.empty() && run->controls.front()==146u,"Wrong wake-up after completed sleep activity");
    Require(run->Turn(8,1).inputs.mood==0,"Quiet-hours mood survived the morning");
    run->Contact(true);
    run->Save();
    const auto stored=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(stored.actor);
    Require(run->restored==1 && run->clears==1 && stored.profile.SavedAt()==run->calendar &&
            after.day_words[0].children.at(0).word==0x20000002 &&
            after.day_words[1].children.at(0).word==before.day_words[1].children.at(0).word+1440 &&
            after.contact_count.children.at(0).word==before.contact_count.children.at(0).word,
            "Overnight save lost a day or counted a cancelled lesson");
    std::cout<<"Actor "<<actor<<" woke, cancelled a lesson and saved day 2"<<std::endl;
    return 0;
}
