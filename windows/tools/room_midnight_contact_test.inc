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
