// Build the day-12 profile in memory. All movement, menu closure, day-13
// registration and the invitation run through ordinary PostProfile updates.
int CheckMidnightTravel(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    constexpr unsigned right=0x20,down=0x40,circle=0x2000,back=0x4000;
    auto source=std::make_unique<room_save_field_checks::Live>(game,0);
    const auto first=room_save_field_checks::Minute(2026,11,18);
    source->topics.StartActorScript(first);
    source->topics.FinishIntroduction(first);
    auto flags=source->talk.ProgressFlagWords();
    flags[0].word|=1u; // Completed introduction, no scheduled visit yet.
    source->talk.RestoreContactHistory(source->talk.ContactHistoryTables(),flags);
    for (unsigned i=0;i<12;++i) {
        const auto date=first+1440u*i;
        Require(source->day.RegisterDay(date),"Missing day before travel");
        if (i) source->topics.ResetMessageDay(date);
    }
    auto profile=std::make_unique<RetailUtilityContents>();
    profile->profile.Adopt(source->profile);
    profile->actor=RoomSaveOwners::Export(source->talk,source->scene,source->day,
                                         source->inventory,source->topics).ToActorGraph();
    source.reset();

    for (const unsigned close : {circle,back}) {
        const ResumeDayRoom::Calendar start{0,0,59,23,29,11,2026};
        ResumeDayRoom run(game,*profile,start);
        run.Start(12,12);
        run.Until([&]{return run.room.room_controller_free() && run.room.activity_snapshot().remaining_ticks>=30;},
                  "No day-12 pause before travel",6000);
        const auto activity=run.room.activity_snapshot().serial;
        const auto serial=run.room.conversation_snapshot().serial;
        run.Step(right);
        run.Rest(10);
        run.Step(down);
        Require(run.room.teaching_snapshot().menu_cursor==1,"No home outing row");
        run.Until([&]{return run.room.activity_snapshot().remaining_ticks==11;},"Missed close window",60);
        // One edge, then ten closing updates. The last update also ends
        // the actor's pause, before the manager polls the closed menu.
        run.Step(close);
        run.Rest(9);
        Require(run.room.teaching_snapshot().menu_open && run.room.activity_snapshot().remaining_ticks==1,
                "Menu and room pause did not reach their last update together");
        run.calendar={0,0,0,0,30,11,2026};
        run.Step();
        const auto menu=run.room.teaching_snapshot();
        Require(!menu.menu_open && menu.menu_result==(close==circle ? 2 : -1) &&
                !run.room.activity_snapshot().remaining_ticks && !run.clears && !run.scheduled,
                "Midnight did not fall on the travel result poll");

        unsigned input=0,shown=0,hidden=0,offers=0,press=0,confirms=0,choices=0,returns=0;
        bool dialogue=false;
        unsigned entering=0,meeting=0,flashes=0;
        for (unsigned tick=0;tick<6000 && !returns;++tick) {
            const auto held=std::exchange(input,0u);
            run.Step(held);
            const auto view=run.room.conversation_snapshot();
            if (view.message_revealed && !view.displayed_lines.empty()) dialogue=true;
            Require(run.clears==1 && run.scheduled==1 && view.serial==serial && !view.running && !view.boundary_pc &&
                    run.room.activity_snapshot().serial==activity && !run.destination,
                    "Travel or an ambient contact displaced the day-13 visit");
            for (const auto& effect:run.room.requested_effects()) {
                if (!choices && effect.bank==5 && !effect.group && effect.sequence==4 && effect.scaled && effect.volume==128) {
                    Require(press && run.frames==press+1,"Confirmation missed the first posted Circle");
                    ++confirms;
                }
            }
            for (const auto& event:run.room.departure_events()) {
                const std::string_view name=event.name;
                if(name=="scheduled-actor-command" && event.values.at(1).second==1) {
                    const auto action=event.values.at(0).second;
                    if(action==280) entering=run.frames;
                    if(action==39 && !meeting) meeting=run.frames;
                }
                if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                    Require(event.values.at(0).second==2 && event.values.at(1).second==13,
                            "Incorrect day or scheduled callback");
                    if (name=="scheduled-room-return") ++returns;
                } else if (name=="scheduled-navigation") {
                    ++(event.values.at(0).second ? shown : hidden);
                } else if (name=="scheduled-actor-command" && event.values.at(0).second==79 && !hidden) {
                    ++offers;
                } else if (name=="scheduled-room-choice") {
                    Require(!held && confirms==1 && view.option_count==2,"Unexpected visit question");
                    ++choices;
                    input=circle;
                }
            }
            // The camera is still during the setup of ASC 280. The left
            // cabinet must not show a clipped guest for a few frames.
            if (entering && run.frames-entering<4) {
                const auto before=(run.frames%2)*surface;
                const auto now=((run.frames-1)%2)*surface;
                for (unsigned y=128;y<208;++y) for (unsigned x=0;x<40;++x) {
                    const auto at=4*(512*y+x);
                    if (std::memcmp(run.frame.data()+before+at,run.frame.data()+now+at,3)) ++flashes;
                }
            }
            Require(run.room.activity_snapshot().secondary_loaded==(returns==0),"Incorrect visitor lifetime");
            if (!returns) Require(!run.room.room_controller_free(),"Menu released the visit's input");
            // The visit opens on tick 0. The first three gate polls enter
            // await_request, begin_action and action. Queue one fresh Circle
            // for tick 3, the first poll that can post (12,5) to tick 4.
            if (tick<=2)
                Require(shown==1 && offers==1 && !hidden && !view.message_pc && !held,
                        "Invitation missing during the scheduled input handoff");
            if (tick==2) {
                press=run.frames+1;
                input=circle;
            }
            if (press && run.frames==press+1) Require(confirms==1,"Visit ignored the first eligible Circle");
        }
        Require(entering && meeting>entering+3 && flashes==0,
                "Kuro appeared behind the cabinet before his hall entrance");
        Require(dialogue && shown==1 && hidden==1 && offers==1 && confirms==1 && choices==4 && returns==1,
                "Incomplete day-13 travel interruption");
        run.Until([&]{return run.room.room_controller_free();},"Visit retained input after return",55);
        Require(run.room.activity_snapshot().serial==activity && !run.room.activity_snapshot().secondary_loaded,
                "Visitor or activity crossed the cleanup wait");
        run.Step(right);
        Require(run.room.teaching_snapshot().menu_open && run.room.teaching_snapshot().menu_cursor==0 &&
                !run.saves && run.clears==1 && run.scheduled==1 && !run.destination,
                "The first free Right failed or replayed travel");
        std::cout << "Day 13 after " << (close==circle ? "outing" : "cancel") << " at " << press
                  << " confirmations " << confirms << " answers " << choices << " returns " << returns << '\n';
    }
    return 0;
}

// Cross midnight after Circle has admitted an ordinary action, before its
// topic is selected. Only the day-12 variant advances the stay in memory.
int CheckMidnightContact(const std::filesystem::path& game, const std::filesystem::path& slot,
                         unsigned previous_day) {
    using namespace dokodemo::gameplay;
    namespace fs=std::filesystem;
    const auto output=game/"savedata"/"UCJS10002000";
    Require((previous_day==1 || previous_day==12) && slot.filename()==output.filename() &&
            !fs::exists(output.parent_path()) && !fs::is_symlink(fs::symlink_status(output.parent_path())),
            "Midnight contact needs a separate day-one slot and an empty installation");
    const auto donor=ReadRetailSlot(slot);
    auto saved=DecodeRetailUtilityRequest(donor,RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    if(actor==0 && previous_day==12) CheckMidnightTravel(game);
    auto before=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto flags=before.progress_flags[0].children.at(0).word;
    const auto midnight=before.day_words[1].children.at(0).word+1440u;
    const bool penultimate=previous_day==12;
    Require(actor<5 && before.day_words[0].children.at(0).word==0x20000001 &&
            before.progression_words[0].children.at(0).word==0x2000000e &&
            (flags&0x207u)==1 && (midnight>>28)==3,"Expected a completed first day and a normal stay");
    if (penultimate) {
        before.day_words[0].children.at(0).word=0x2000000c;
        saved.actor=before.ToActorGraph();
    }

    auto clock=saved.profile.SavedAt();
    clock[3]=23; clock[2]=59; clock[1]=0;
    auto run=std::make_unique<ContinuousRoom>(game,saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing midnight contact keyboard");
    run->Start(int(previous_day),int(previous_day));
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity before midnight");
    const auto activity=run->room.activity_snapshot().serial;
    const auto serial=run->room.conversation_snapshot().serial+1;
    run->Step();
    run->Step(0x2000);
    run->Rest(5);
    const auto approach=run->room.conversation_snapshot();
    Require(approach.serial==serial && !approach.argument && approach.running && !approach.completed &&
            !approach.topic_pc && !approach.boundary_pc && !run->clears && !run->scheduled &&
            !run->room.room_controller_free(),"Circle did not start a pre-midnight approach");

    if (++clock[4]>unsigned(ProfileMonthDays(clock[6],clock[5]))) {
        clock[4]=1;
        if (++clock[5]>12) { clock[5]=1; ++clock[6]; }
    }
    clock[3]=clock[2]=0;
    run->calendar=clock;
    unsigned topic=0, buttons=0, cleanups=0, choices=0, returns=0, shown=0, hidden=0;
    bool visible=false, offered=false;
    std::vector<int> companion;
    unsigned switches=0;
    for (unsigned tick=0;tick<20000 && (!cleanups || (penultimate && !returns));++tick) {
        const auto held=std::exchange(buttons,0u);
        run->Step(held);
        const auto state=run->room.conversation_snapshot();
        if (state.boundary_pc)
            throw std::runtime_error("Midnight contact stopped at PC "+std::to_string(state.boundary_pc));
        Require(state.serial==serial && !state.argument && run->room.activity_snapshot().serial==activity,
                "Another room turn interrupted the midnight contact");
        if (state.running) {
            Require(!state.completed && !run->clears && !run->scheduled,
                    "Calendar registration ran before the contact returned");
            if (state.topic_pc) topic=state.topic_pc;
            if (state.message_revealed && state.message_pc && !state.displayed_lines.empty()) visible=true;
        } else {
            Require(state.completed && topic && visible,"Missing ordinary dialogue before midnight cleanup");
            if (!cleanups) {
                Require(run->clears==1 && run->scheduled==unsigned(penultimate),
                        "Daily registration or event dispatch missed the contact return");
                ++cleanups;
            }
        }
        for (const auto& event:run->room.departure_events()) {
            const std::string_view name=event.name;
            Require(name!="scene-rows-updated","Live day registration rolled the home decorations");
            if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                Require(penultimate && state.completed && event.values.at(0).second==2 &&
                        event.values.at(1).second==13,"Unexpected midnight event or day");
                if (name=="scheduled-room-return") ++returns;
            } else if (name=="scheduled-navigation") {
                if (event.values.at(0).second) ++shown;
                else ++hidden;
            } else if (name=="scheduled-actor-selection") {
                Require(penultimate && event.values.at(0).second==int((switches+1)%2),
                        "Wrong speaker during the scheduled visit");
                ++switches;
            } else if (name=="scheduled-actor-command") {
                const int command=event.values.at(0).second;
                if (event.values.at(1).second) companion.push_back(command);
                if (command==79) offered=true;
            } else if (name=="scheduled-room-choice") {
                Require(event.values.at(0).second==2,"Unexpected penultimate answer menu");
                ++choices;
            }
        }
        // Scheduled visits preload a hidden actor, unlike the lazy
        // delivery load. Both speakers stay on stage through the last line.
        const auto actors=run->room.activity_snapshot();
        const bool visiting=run->scheduled>returns;
        Require(actors.secondary_loaded==visiting && actors.secondary_visible==(visiting && switches!=0),
                "Scheduled visitor did not follow the enclosing event");
        if (!held) {
            if (state.word_entry_interactive) buttons=0x8000;
            else if (state.option_count || (offered && !choices && shown>hidden && tick%4==0)) buttons=0x2000;
        }
    }
    Require(cleanups==1 && run->clears==1 && returns==unsigned(penultimate) &&
            run->scheduled==returns && shown==returns && hidden==returns &&
            (penultimate ? switches==8 && offered && choices && companion==std::vector<int>{280,39,281,282} :
                           !choices && companion.empty()),"Incomplete midnight contact or penultimate scene");

    // The application must release its action gate before the 60-tick
    // re-entry delay ends. Use a second real Circle during that delay.
    unsigned release=0;
    for (; release<56 && !run->room.room_controller_free(); ++release) run->Step();
    std::cout<<"After midnight actor "<<actor<<" day "<<previous_day+1<<" released "<<release
             <<" free "<<run->room.room_controller_free()<<" before "<<activity<<" after "
             <<run->room.activity_snapshot().serial<<std::endl;
    Require(run->room.room_controller_free(),"The completed action retained its input gate");
    Require(run->room.activity_snapshot().serial==activity,"Room activity skipped the cleanup delay");
    const auto next=run->Contact();
    const auto resumed=run->room.activity_snapshot();
    Require(!resumed.secondary_loaded && !resumed.secondary_visible,"Ordinary contact restored the visitor");
    Require(run->room.conversation_snapshot().serial==serial+1 && run->clears==1 &&
            run->scheduled==returns,"The following contact repeated day registration or the event");
    run->Save();
    Require(run->saves==1 && run->clears==1 && run->scheduled==returns,"Unexpected reset during System save");
    run.reset();

    const auto bytes=ReadRetailSlot(output);
    const auto stored=DecodeRetailUtilityRequest(bytes,RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(stored.actor);
    const auto& timer=after.message_counter.children.at(0).children;
    const auto day=previous_day+1;
    // The following Circle can also set 0x200 when a category-200 topic
    // succeeds. Its return is independent of the scheduled scene's bit 2.
    const auto retained=after.progress_flags[0].children.at(0).word;
    const auto expected=flags | (penultimate?2u:0u);
    Require(stored.profile.ReadProfile().actor==actor && stored.profile.SavedAt()==clock &&
            after.day_words[0].children.at(0).word==0x20000000u+day &&
            after.day_words[1].children.at(0).word==midnight &&
            (retained==expected || (penultimate && retained==(expected|0x200u))),
            "System save lost the midnight date, actor or event flag");
    // Contact one belongs to the old counter. A completed event 2 and
    // the next Circle each increment the freshly reset diary timer.
    Require(after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+2+returns &&
            timer.at(0).word==0x20000001u+returns && timer.at(3).word==midnight,
            "Midnight changed cumulative contacts or the diary reset order");
    ResumeDayRoom cold(game,stored,clock);
    cold.Start(int(day),int(day));
    Require(!cold.scheduled && !cold.clears && ReadRetailSlot(slot)==donor && ReadRetailSlot(output)==bytes,
            "Cold load replayed the daily event or changed a protected slot");
    std::cout<<"Midnight contact actor "<<actor<<" day "<<previous_day<<"->"<<day
             <<" topics "<<std::hex<<topic<<" "<<next.topic<<std::dec
             <<" resets 1 event "<<(penultimate?2:0)<<" choices "<<choices<<" returns "<<returns
             <<" contacts "<<2+returns<<" diary "<<1+returns<<" saved 1 cold "<<day<<"->"<<day<<'\n';
    return 0;
}
