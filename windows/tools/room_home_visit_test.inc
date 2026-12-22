std::string InvitationLabel(std::string_view label) {
    constexpr char digits[]="0123456789abcdef";
    std::string out;
    for(unsigned char c:label) {
        out+=digits[c>>4];
        out+=digits[c&15];
    }
    return out;
}

struct OfferResponse {
    unsigned id=0,scene=0,row=0,word_count=0,answers=0,last=0;
    bool saw_offer=false,arrived=false;
    std::string spelling;
};

OfferResponse PlayHomeOffer(ContinuousRoom& game,unsigned script,bool accept) {
    auto& room=game.room;
    const auto old=room.activity_snapshot().serial;
    const auto serial=room.conversation_snapshot().serial+1;
    auto tap=[&](unsigned input) { game.Step();game.Step(input);game.Step(); };
    OfferResponse result;
    std::vector<unsigned> moves;
    game.Step();game.Step(0x2000);
    for(unsigned tick=0;tick<16000;++tick) {
        game.Step();
        const auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Invitation boundary "+std::to_string(state.boundary_pc));
        if(state.serial!=serial) continue;
        if(state.topic_pc==script) result.saw_offer=true;
        if(state.message_revealed && !state.message.empty() && state.message_pc!=result.last) {
            result.last=state.message_pc;
            std::cout<<"Visible "<<std::hex<<result.last<<std::dec<<std::endl;
        }
        for(const auto& event:room.departure_events()) {
            const std::string_view name=event.name;
            auto field=[&](std::string_view key) {
                for(const auto& [k,v]:event.values) if(key==k) return unsigned(v);
                throw std::runtime_error("Missing travel event field");
            };
            if(name=="selected") {
                Require(result.saw_offer && !result.id && event.text.at(0)==result.spelling &&
                        !event.text.at(1).empty() && !event.text.at(2).empty(),"Unexpected invitation words");
                result.id=field("index");
                result.scene=field("kind");
                result.row=field("row");
                std::cout<<"Descriptor "<<result.id<<" scene "<<result.scene<<" row "<<result.row
                         <<" label "<<InvitationLabel(event.text.at(1))<<std::endl;
            }
            if(name=="task" && (field("command")==174 || field("command")==175))
                moves.push_back(field("command"));
            if(name=="consumed") {
                Require(result.id && !result.arrived && field("scene")==result.scene,"Invalid arrival");
                result.arrived=true;
            }
        }
        if(state.word_entry_interactive) {
            ++result.word_count;
            if(accept && result.saw_offer) {
                Require(result.word_count==1,"Unexpected second invitation word");
                tap(0x2000);game.Rest(4);
                Require(room.teaching_snapshot().picking,"Invitation kana group");
                tap(0x2000);tap(0x8000);tap(0x8000);
                result.spelling=room.teaching_snapshot().written;
                Require(result.spelling=="\x82\xc8","Invalid invitation spelling");
                tap(0x8000);
            } else {
                game.Step(0x8000);game.Step();game.Step(0x8000);
            }
        } else if(state.option_count) {
            ++result.answers;
            tap(0x2000);
        }
        if(!state.completed) continue;
        if(result.saw_offer) {
            Require(state.topic_pc==script && result.word_count==1 && result.last && result.answers,
                    "Invitation missing its editor, response or return");
            Require(accept==result.arrived,"Invitation travel did not match the answer");
            if(accept) Require(moves==std::vector<unsigned>({174,175}) && result.row==163,
                               "Missing invitation motions or new word");
        }
        game.Until([&]{
            const auto a=room.activity_snapshot();
            return a.inputs.scene==result.scene && a.serial>old && a.started_command && a.remaining_ticks>3;
        },"No new activity after the home offer",6400);
        std::cout<<"After offer "<<result.saw_offer<<" answers "<<result.answers<<" editors "<<result.word_count
                 <<" entered "<<result.scene<<" ASC "<<*room.activity_snapshot().started_command<<std::endl;
        return result;
    }
    throw std::runtime_error("Home offer did not finish");
}

// Start with a saved room and drive the ordinary contact at the invitation threshold.
int CheckHomeVisit(const std::filesystem::path& game,const std::filesystem::path& input,unsigned mode) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const int actor=saved->profile.ReadProfile().actor;
    constexpr unsigned entry[]{0x12f39,0x13983,0x13559,0x13fcb,0x13ad4};
    Require(actor>=0 && actor<5,"Unknown actor");
    auto& timer=owners.home_counter.children.at(0).children;
    if(mode<2) {
        timer.at(0).word=0x20000013u;
        saved->actor=owners.ToActorGraph();
    }
    const auto before=timer.at(0).word&0x0fffffffu;
    std::cout<<"Home offer actor "<<actor<<" before "<<before<<" clock "<<(timer.at(3).word&0x0fffffffu)
             <<" interval "<<(timer.at(2).word&0x0fffffffu)<<std::endl;
    auto clock=saved->profile.SavedAt();
    clock[3]=16; clock[2]=0;
    auto run=std::make_unique<ContinuousRoom>(game,*saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    auto& room=run->room;
    // The first attempt records a transfer minute when the room has no prior stamp.
    run->Contact();
    Require(room.conversation_snapshot().topic_pc!=entry[actor],"Early invitation");
    const bool accept=mode%2!=0;
    OfferResponse result;
    for(unsigned contact=1;contact<=3;++contact) {
        run->Until([&]{return room.activity_snapshot().remaining_ticks>3;},"No pause at threshold");
        run->calendar[2]=contact;
        result=PlayHomeOffer(*run,entry[actor],accept);
        if(result.saw_offer) break;
    }
    Require(room.conversation_snapshot().topic_pc==entry[actor],"Missing invitation");
    if(result.arrived) {
        const auto old=room.activity_snapshot().serial;
        run->OpenMenu();run->Key(0x40);run->Key(0x2000);
        run->Until([&]{
            const auto next=room.activity_snapshot();
            return next.serial>old && next.started_command && !next.inputs.scene;
        },"Missing manual return from invitation",6400);
    }
    const auto home=*room.activity_snapshot().started_command;
    run->Save();
    const auto after=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto fresh=RoomSaveOwners::FromActorGraph(after->actor);
    if(mode<2) {
        const auto initial=owners.progress_flags[1].children.at(0).word&0x0fffffffu;
        const auto enabled=fresh.progress_flags[1].children.at(0).word&0x0fffffffu;
        const auto& rows=fresh.dictionary.children.at(0).children;
        const auto& word=rows.at(163).children.at(0).children;
        Require(accept ? !(initial&(1u<<result.scene)) && enabled==(initial|(1u<<result.scene)) &&
                           !(word.at(11).word&4) && word.at(1).text==result.spelling &&
                           word.at(2).text==result.spelling && !rows.at(164).children.at(0).children.at(0).word
                       : initial==enabled && !word.at(0).word,
                "The invitation changed the wrong word or destination");
    }
    const auto& home_timer=fresh.home_counter.children.at(0).children;
    const unsigned count=home_timer.at(0).word&0x0fffffffu,delay=home_timer.at(2).word&0x0fffffffu;
    std::cout<<"Offer save actor "<<actor<<" scene "<<result.scene<<" count "<<count
             <<" delay "<<delay<<" flags "<<(fresh.progress_flags[1].children.at(0).word&0x0fffffffu)
             <<" home ASC "<<home<<std::endl;
    Require(run->saves==1 && (accept ? count==1 && delay>=120 && delay<480 : count==18 && delay==5),
            "Missing invitation timer update");
    Require(ReadRetailSlot(input)==original,"Changed the original save");
    return 0;
}

// Only the six System files supply game state. The expected label identifies the
// answer to select in the shuffled menu. The scene is verified after transfer.
int CheckColdHomeVisit(const std::filesystem::path& game,const std::filesystem::path& input,
                       unsigned scene,std::string_view expected) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto actor=saved->profile.ReadProfile().actor;
    constexpr unsigned initial[]{12,19,3,16,11};
    Require(actor>=0 && actor<5 && scene && scene<=19 && scene!=initial[actor] && !expected.empty(),
            "Invalid invitation follow-up");
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto flags=owners.progress_flags[1].children.at(0).word&0x0fffffffu;
    const auto& rows=owners.dictionary.children.at(0).children;
    const auto& row=rows.at(163).children.at(0).children;
    const auto away=row.at(11).word&4u;
    std::cout<<"Restored invite actor "<<actor<<" scene "<<scene<<" flags "<<flags<<" away "<<away<<std::endl;
    Require(flags==((1u<<initial[actor]) | (1u<<scene)) && !away &&
            row.at(1).text=="\x82\xc8" && row.at(2).text==row.at(1).text &&
            !rows.at(164).children.at(0).children.at(0).word,"Stale invitation save");
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->Start(1,1);
    auto& room=run->room;
    run->OpenMenu();run->Key(0x40);run->Key(0x2000);
    run->Until([&]{return room.conversation_snapshot().option_count;},"No destinations after a cold start");
    const auto options=room.conversation_snapshot().displayed_options;
    std::cout<<"Invitation list actor "<<actor<<" places "<<options.size()-1<<std::endl;
    // At 16:01 in this fixture Usagi's starting cafe excludes period 3
    // (mask 0x37). The new school remains available on its own.
    Require(options.size()==(actor==2?2u:3u) && options[0]!=options[1],
            "The cold destination list disagrees with the period");
    const unsigned index=InvitationLabel(options[0])==expected?0u:1u;
    Require(index+1<options.size() && InvitationLabel(options[index])==expected,
            "New place missing from the manual list");
    if(index) run->Key(0x40);
    unsigned id=0,consumed=0;
    const auto previous=room.activity_snapshot().serial;
    auto active=[&](unsigned serial,unsigned place){
        const auto next=room.activity_snapshot();
        return next.serial>serial && next.started_command && next.inputs.scene==place && next.remaining_ticks>3;
    };
    for(unsigned tick=0;tick<6400 && !active(previous,scene);++tick) {
        run->Step(tick==1?0x2000:0);
        const auto state=room.conversation_snapshot();
        Require(!state.boundary_pc,"Unfinished return visit");
        for(const auto& e:room.departure_events()) {
            auto field=[&](std::string_view name){
                for(const auto& [key,value]:e.values) if(key==name) return unsigned(value);
                throw std::runtime_error("Missing return visit field");
            };
            if(std::string_view(e.name)=="selected") {
                Require(!id && field("kind")==scene && e.text.at(1)==options[index],
                        "Return visit selected the wrong destination");
                id=field("index");
            } else if(std::string_view(e.name)=="consumed") {
                Require(id && field("scene")==scene,"Return visit went to the wrong scene");
                ++consumed;
            }
        }
    }
    Require(active(previous,scene) && consumed==1,"Missing new activity in the unlocked place");
    const auto visit=*room.activity_snapshot().started_command;
    const auto prior=room.activity_snapshot().serial;
    run->OpenMenu();run->Key(0x40);run->Key(0x2000);
    run->Until([&]{return active(prior,0);},"No home activity after the return visit",6400);
    const auto home=*room.activity_snapshot().started_command;
    if(actor==2) {
        run->calendar[3]=20;
        const auto serial=room.activity_snapshot().serial;
        run->OpenMenu();run->Key(0x40);run->Key(0x2000);
        run->Until([&]{return room.conversation_snapshot().option_count;},"No evening outing menu");
        const auto evening=room.conversation_snapshot().displayed_options;
        Require(evening.size()==3 && evening[0]!=evening[1] && evening[2]==options[1] &&
                (evening[0]==options[0] || evening[1]==options[0]),"Missing cafe after the period change");
        const auto call=room.conversation_snapshot().serial;
        Require(room.conversation_snapshot().argument==3 && !run->scheduled,"An invitation took the open menu");
        run->Key(0x40);run->Key(0x40);run->Key(0x2000);
        unsigned offered=0,hidden=0,returned=0;
        const auto step=[&] {
            run->Step();
            for(const auto& e:room.departure_events()) {
                if(std::string_view(e.name)=="scheduled-navigation")
                    for(const auto& [key,value]:e.values) if(std::string_view(key)=="show") ++(value?offered:hidden);
                if(std::string_view(e.name)=="scheduled-room-return") ++returned;
            }
        };
        for(unsigned i=0;i<1800 && !offered;++i) step();
        Require(room.conversation_snapshot().serial==call+1 && room.conversation_snapshot().argument==6 &&
                run->scheduled==1 && offered==1 && !hidden && !returned,"Unexpected deferred invitation");
        // The scripted timeout uses game minutes. Let it expire without a reply.
        run->calendar[2]+=2;
        for(unsigned i=0;i<8500 && !active(serial,0);++i) step();
        Require(active(serial,0) && run->scheduled==1 && offered==1 && hidden==1 && returned==1,
                "The deferred invitation stayed active or ran twice");
        std::cout<<"Evening actor 2 places 2 cancelled deferred 1 expired 1"<<std::endl;
    }
    Require(ReadRetailSlot(input)==original && !run->saves,"Return visit changed the incoming slot");
    std::cout<<"Return visit actor "<<actor<<" place "<<scene<<" option "<<index+1<<" destination "<<id
             <<" away ASC "<<visit<<" home ASC "<<home<<std::endl;
    return 0;
}
