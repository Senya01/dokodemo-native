// Start from a real System slot. Drive the normal room state machine, including
// the actor and input gate. Only the cross-check of G59D4 changes an input cell.
struct ContinuousRoom : ResumeDayRoom {
    using ResumeDayRoom::ResumeDayRoom;

    void Contact(bool lesson=false) {
        const auto activity=room.activity_snapshot().serial;
        const auto next=room.conversation_snapshot().serial+1;
        if (lesson) OpenMenu();
        Step();
        Step(0x2000);
        unsigned replies=0,messages=0,last_pc=0,editors=0,topic=0,last_topic=0;
        bool answered=false;
        for (unsigned i=0;i<12000;++i) {
            Step();
            const auto state=room.conversation_snapshot();
            if (state.boundary_pc) {
                std::cerr << "Contact " << next << " boundary " << std::hex << state.boundary_pc
                          << " topic " << state.topic_pc << " child " << state.indirect_topic
                          << " message " << last_pc << std::dec << " frame " << frames << std::endl;
                throw std::runtime_error("Room conversation stopped");
            }
            if (state.serial<next) continue;
            Require(state.serial==next && state.argument==unsigned(lesson),"Contact owner changed");
            if (state.topic_pc && state.topic_pc!=last_topic) {
                last_topic=state.topic_pc;
                if (!topic) topic=last_topic;
            }
            if (state.message_revealed && !state.message.empty() && state.message_pc!=last_pc) {
                ++messages;
                last_pc=state.message_pc;
            }
            if (state.completed) break;
            if (state.word_entry_interactive) {
                ++editors;
                Step(0x8000); Step(); Step(0x8000);
            } else if (state.option_count && !answered) {
                ++replies;
                answered=true;
                Step(0x2000);
            } else if (!state.option_count) answered=false;
        }
        const auto state=room.conversation_snapshot();
        std::cout << "Contact " << next << " topic " << std::hex << topic << " last " << last_pc
                  << std::dec << " messages " << messages << " answers " << replies << " editors " << editors
                  << " completed " << state.completed << " frame " << frames << std::endl;
        Require(state.serial==next && state.completed && !state.running && topic,"Incomplete room conversation");
        Require(lesson ? editors==1 : messages!=0,"Contact did not display the requested content");
        Until([&]{
            const auto current=room.activity_snapshot();
            return current.serial>activity && current.started_command.has_value();
        },"Room did not start a new activity after contact");
        std::cout<<"After contact "<<next<<" activity "<<room.activity_snapshot().serial
                 <<" command "<<*room.activity_snapshot().started_command<<std::endl;
        Until([&]{return room.activity_snapshot().remaining_ticks>3;},"No ambient pause for the next contact");
    }
};

int CheckRoomSequence(const std::filesystem::path& game,const std::filesystem::path& slot,
                      unsigned attempts,int override_count,int elapsed,bool next_day,bool live_day) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(slot);
    auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    Require(actor<=4 && attempts && attempts<=30 && elapsed>=0 && elapsed<240 &&
            override_count>=-1 && (!next_day || override_count<0),"Invalid sequence");
    Require(!std::filesystem::exists(game/"savedata"),"Expected a dedicated test installation");
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    auto& word=owners.contact_count.children.at(0).word;
    if (override_count>=0) {
        Require(actor==1 && word>>28==2 && override_count<=100,"Invalid Robo contact fixture");
        word=0x20000000u|unsigned(override_count);
        saved.actor=owners.ToActorGraph();
    }
    constexpr unsigned mask=0x0fffffffu;
    const auto day=owners.day_words[0].children.at(0).word&mask;
    const auto midnight=owners.day_words[1].children.at(0).word+1440u*next_day;
    auto clock=saved.profile.SavedAt();
    if (next_day) {
        if (++clock[4]>unsigned(ProfileMonthDays(clock[6],clock[5]))) {
            clock[4]=1;
            if (++clock[5]>12) { clock[5]=1; ++clock[6]; }
        }
    }
    std::cout<<"Actor "<<actor<<" day "<<day<<" contacts "<<(word&0x0fffffffu)<<" hour "<<clock[3]
             <<" minute "<<clock[2]<<std::endl;
    auto starting=clock;
    if (live_day) {
        starting=saved.profile.SavedAt();
        starting[3]=23;
        starting[2]=59;
        clock[3]=clock[2]=0;
    }
    auto run=std::make_unique<ContinuousRoom>(game,saved,starting);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for conversation test");
    run->Start(day,day+(next_day && !live_day));
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"Missing first ambient pause");
    if (live_day) {
        const auto activity=run->room.activity_snapshot().serial;
        run->calendar=clock;
        run->Until([&]{
            const auto state=run->room.activity_snapshot();
            return run->clears && state.serial>activity && state.started_command && state.remaining_ticks>3;
        },"Room did not start a new activity after midnight");
        Require(run->clears==1 && run->restored==1,"Calendar transition repeated on a live day change");
        std::cout << "Live 23:59 to 00:00 activity " << *run->room.activity_snapshot().started_command << std::endl;
    }
    const unsigned start=clock[3]*60+clock[2];
    const auto& timer=owners.message_counter.children.at(0).children;
    unsigned diary_count=next_day ? 0u : (timer.at(0).word&mask);
    unsigned since=next_day ? midnight+start : timer.at(3).word;
    Require(timer.at(1).word==0x2000000a && timer.at(2).word==0x2000000a && since>>28==3,
            "Expected the ten-contact diary timer");
    unsigned resets=0;
    for (unsigned i=0;i<attempts;++i) {
        const auto minute=start+(i+1)*elapsed/attempts;
        Require(minute<1440,"Unexpected calendar rollover");
        run->calendar[3]=minute/60;
        run->calendar[2]=minute%60;
        if (elapsed) {
            const auto prior=run->room.activity_snapshot();
            run->Rest(prior.remaining_ticks+1);
            run->Until([&]{return run->room.activity_snapshot().serial>prior.serial &&
                                  run->room.activity_snapshot().remaining_ticks>3;},"Timer stopped the room");
        }
        run->Contact();
        // The script's ten-minute deadline falls to eight at 11 contacts
        // and to seven from 12 on. Earlier contacts never trigger this timer.
        ++diary_count;
        const unsigned delay=diary_count==10 ? 10 : diary_count==11 ? 8 : 7;
        if (diary_count>=10 && midnight+minute>=since+delay) {
            diary_count=0;
            since=midnight+minute;
            ++resets;
        }
    }
    run->Contact(true);
    run->Save();
    const auto written=ReadRetailSlot(game/"savedata"/"UCJS10002000");
    const auto stored=DecodeRetailUtilityRequest(written,RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(stored.actor);
    const auto total=after.contact_count.children.at(0).word;
    const auto& saved_timer=after.message_counter.children.at(0).children;
    std::cout<<"After save day "<<(after.day_words[0].children.at(0).word&mask)<<" contacts "<<(total&mask)
             <<" diary "<<(saved_timer.at(0).word&mask)<<" expected "<<diary_count
             <<" resets "<<resets<<std::endl;
    Require(stored.profile.ReadProfile().actor==actor && stored.profile.SavedAt()==run->calendar &&
            after.day_words[0].children.at(0).word==0x20000000u+day+next_day &&
            after.day_words[1].children.at(0).word==midnight,"System saved a different room or clock");
    Require(total==word+attempts && saved_timer.at(0).word==0x20000000u+diary_count &&
            saved_timer.at(3).word==since,"Cumulative contacts, cancelled lesson or diary timer changed");
    for (auto member:{&RoomSaveOwners::home_counter,&RoomSaveOwners::outing_counter}) {
        const auto count=(owners.*member).children.at(0).children.at(0).word;
        if ((count&mask)+attempts<20)
            Require((after.*member).children.at(0).children.at(0).word==count+attempts,
                    "Premature reset of a separate twenty-contact timer");
    }
    if (actor!=0) {
        const auto& before=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
        const auto& current=after.dictionary.children.at(0).children.at(163).children.at(0).children;
        for (auto index:{1,2})
            Require(!before.at(index).text.empty() && current.at(index).text==before.at(index).text,
                    "Missing learned word after conversations and System save");
    }
    Require(ReadRetailSlot(slot)==request,"The source slot changed");
    return 0;
}
