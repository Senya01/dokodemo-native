// Start from a normal in-game slot. Only the local rumor owner is a fixture.
// No peer, network transfer or other game is needed for this check.
int CheckRumorSlot(const std::filesystem::path& game,const std::filesystem::path& input,bool cold) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    auto saved=DecodeTestSlot(original);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<=4,"Invalid rumor slot actor");
    constexpr unsigned roots[]{0x89acc,0x679e3,0x6390c,0x67b1c,0x67915};
    constexpr unsigned fallback[]{0x7d43a,0x5bdb8,0x6206e,0x654e7,0x66058};
    const RoomRumors::Pair heard{"SORA","HIKU"};
    RoomRumors::Slots expected{};
    expected[1]={"NORI",{}};
    const auto encoded=[](const KscSaveValue& owner) {
        return EncodeKscSaveGraph({0x90000001u,{},{owner}});
    };
    const auto left=encoded(RoomRumors(expected).SaveTable());
    auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    if(cold) {
        Require(encoded(owners.rumors)==left,"Saved rumor table did not survive the transfer");
    } else {
        Require(encoded(owners.rumors)==encoded(RoomRumors{}.SaveTable()),"Donor has rumors");
        expected[2]=heard;
        owners.rumors=RoomRumors(expected).SaveTable();
        saved->actor=owners.ToActorGraph();
    }
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->Start(1,1);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No idle rumor contact period");
    const auto activity=run->room.activity_snapshot().serial;
    // Depending on the greeting, the alternative roll is 56, 51 or 43.
    // Reuse the same stream after consumption to check the fallback.
    run->rng.ApplyInitializerTimeT32(574,1,"Contact rumor branch");
    run->Step(0x2000);
    run->Step();
    unsigned answers=0,topic=0,last=0;
    bool answered=false,subject=false,statement=false;
    for(unsigned i=0;i<6000;++i) {
        const auto state=run->room.conversation_snapshot();
        if(state.boundary_pc || state.argument || state.word_entry_interactive ||
           (state.topic_pc && state.topic_pc!=roots[actor] && !(cold && state.topic_pc==fallback[actor]))) {
            std::cerr<<"Contact "<<actor<<" topic "<<std::hex<<state.topic_pc
                     <<" boundary "<<state.boundary_pc<<std::dec<<'\n';
            throw std::runtime_error("Unexpected rumor selection");
        }
        if(state.topic_pc) topic=state.topic_pc;
        if(cold && topic==fallback[actor]) {
            Require(!answers && !subject && !statement && ReadRetailSlot(input)==original &&
                    !std::filesystem::exists(game/"savedata"),"Rumor replay or write during the cold check");
            std::cout<<"Actor "<<actor<<" cold rumor fallback "<<std::hex<<topic<<std::dec
                     <<" complete 0 partial 1\n";
            return 0;
        }
        if(state.completed) break;
        if(state.message_revealed && state.message_pc!=last) {
            last=state.message_pc;
            subject|=state.message.find(*heard.first)!=std::string::npos;
            statement|=state.message.find(*heard.second)!=std::string::npos;
            Require(state.message.find("NORI")==std::string::npos,"Mixed in the incomplete rumor");
        }
        unsigned press=0;
        if(!state.option_count) answered=false;
        if(state.option_count && !answered) {
            Require(!cold && state.option_count==2 && answers<2,"Unexpected rumor prompt");
            press=0x2000;
            answered=true;
            ++answers;
        }
        run->Step(press);
        if(press) Require(run->room.conversation_snapshot().chosen_option==1,"Lost rumor answer");
    }
    Require(!cold && run->room.conversation_snapshot().completed && answers==2 && subject && statement &&
            topic==roots[actor],"Incomplete rumor story");
    run->Until([&]{const auto a=run->room.activity_snapshot();return a.serial>activity && a.started_command;},
               "No activity after the rumor");
    const auto resumed=*run->room.activity_snapshot().started_command;
    run->Save();
    const auto result=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    Require(result->profile.ReadProfile().actor==actor &&
            encoded(RoomSaveOwners::FromActorGraph(result->actor).rumors)==left &&
            ReadRetailSlot(input)==original,"System save did not consume just the complete rumor");
    std::cout<<"Actor "<<actor<<" rumor topic "<<std::hex<<topic<<std::dec
             <<" answers "<<answers<<" pair 2 consumed activity "<<resumed<<std::endl;
    return 0;
}
