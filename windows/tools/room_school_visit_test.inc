// Start from a clean first-day slot. Use the same stream as a normal
// contact and search only before Circle for the next eligible row. The
// window is eight entries wide. It has to move as earlier topics return.
unsigned PlanDayRow(ContinuousRoom& game,unsigned index) {
    for(unsigned draws=0;draws<8192;++draws) {
        auto probe=game.rng;
        if(probe.NextC3234()%100>40 && probe.NextC3234()%100<50 && probe.NextC3234()%8==index)
            return draws;
        game.rng.NextC3234();
    }
    throw std::runtime_error("Missing day group roll");
}

int CheckSchoolVisit(const std::filesystem::path& game,const std::filesystem::path& input,unsigned job) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const unsigned actor=saved->profile.ReadProfile().actor;
    constexpr unsigned roots[]{0x11b96,0x1258d,0x12169,0x12ba0,0x126dc};
    constexpr unsigned skip[]{8,10,10,9,7};
    Require(actor<5 && job<2,"Unknown first day contact");
    const auto required=roots[actor]+(job?0xa3:0);
    auto now=saved->profile.SavedAt();
    now[3]=13;
    now[2]=0;
    auto run=std::make_unique<ContinuousRoom>(game,*saved,now);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    auto& room=run->room;
    run->Until([&]{return room.activity_snapshot().remaining_ticks>3;},"No activity before the first lesson");
    // The first conversation may consume an opening greeting or a topic
    // outside this group. Only count direct members returned by the room.
    RoomTopicTable catalog;
    if(!catalog.Load(game/"assets/game/post-profile",static_cast<RoomTopicTable::Actor>(actor),
                     saved->profile.ReadProfile().packed_birthday,error)) throw std::runtime_error(error);
    std::map<unsigned,unsigned> rows;
    auto probe=run->rng;
    for(unsigned i=0;i<32;++i) {
        const auto choice=catalog.Select(1,false,probe);
        if(!choice.topic_pc) break;
        Require(choice.selected_row && rows.emplace(*choice.topic_pc,*choice.selected_row).second,
                "Repeated first-day entry");
    }
    const auto row=rows.at(required);
    const auto earlier=unsigned(std::count_if(rows.begin(),rows.end(),[&](const auto& pair) {
        return pair.second<row;
    }));
    Require(earlier>=7 && earlier-7==skip[actor]+job,"First-day teaching order changed");
    unsigned steps=0,contacts=0,consumed=0;
    while(consumed<earlier-7) {
        steps+=PlanDayRow(*run,2);
        run->trace_pose=!actor && contacts==5;
        const auto result=run->Contact();
        ++contacts;
        if(run->trace_pose) {
            run->trace_pose=false;
            std::cout<<"Conversation pose job "<<job<<" serial "<<contacts<<" start "<<run->pose_start
                     <<" events "<<run->pose_sounds.size();
            for(auto frame:run->pose_sounds) std::cout<<' '<<frame;
            std::cout<<std::endl;
            Require(result.topic==0x8506d && result.answers==2 && run->pose_start &&
                    run->pose_sounds==std::vector<unsigned>{run->pose_start+10,run->pose_start+26},"Missing Toro's start or the same-motion seek");
        }
        const auto current=rows.find(result.topic);
        if(current==rows.end()) {
            Require(contacts==1,"Unexpected contact outside the day group");
            continue;
        }
        Require(current->second<row,"Advanced past the target lesson");
        rows.erase(current);
        ++consumed;
    }
    steps+=PlanDayRow(*run,7);
    auto result=PlayHomeOffer(*run,actor,required,true);
    const auto state=room.conversation_snapshot();
    std::cout<<"Visit "<<actor<<" topic "<<std::hex<<state.topic_pc<<std::dec<<" job "<<job
             <<" scene "<<result.scene<<" draws "<<steps<<std::endl;
    Require(state.topic_pc==required && result.arrived && result.id==(job?19:50) && result.scene==(job?4:9),
            "No visit after the day group lesson");
    const auto away=*room.activity_snapshot().started_command;
    ArrivalPanels panels;
    const auto old=room.activity_snapshot().serial;
    run->OpenMenu();run->Key(0x40);run->Key(0x2000);
    run->Until([&]{
        panels.Observe(*run,actor,result.id,true);
        const auto next=room.activity_snapshot();
        return next.serial>old && next.started_command && !next.inputs.scene;
    },"Missing manual return after the lesson",6400);
    Require(panels.seen==1,"Missing visible lesson return greeting");
    const auto home=*room.activity_snapshot().started_command;
    run->Save();
    const auto after=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(after->actor);
    const auto& entry=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
    const auto history=owners.topic_history.children.at(0).children.at(row/28).word;
    Require(run->saves==1 && entry.at(1).text==result.spelling && entry.at(2).text==result.spelling &&
            (entry.at(8).word&0x0fffffffu)==(job?0x23000:0x25000) && !(entry.at(11).word&4) &&
            (history&(1u<<(row%28)))!=0,"The new word or completed topic was lost on return");
    std::cout<<"First-day visit actor "<<actor<<" job "<<job<<" before "<<contacts<<" group "<<consumed
             <<" topic "<<std::hex<<required<<std::dec<<" index "<<row<<" descriptor "<<result.id
             <<" scene "<<result.scene<<" editors "<<result.word_count<<" row "<<result.row
             <<" arrival "<<result.panels.seen<<" home "<<panels.seen<<" away ASC "<<away<<" home ASC "<<home
             <<" steps "<<steps<<" saves "<<run->saves<<std::endl;
    Require(ReadRetailSlot(input)==original,"The lesson changed the initial save");
    return 0;
}
