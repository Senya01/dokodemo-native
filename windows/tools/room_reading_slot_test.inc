// Start with an unmodified six-file donor. Keep the two installations separate
// so the last check must obtain the corrected reading from the saved graph.
int CheckReadingSlot(const std::filesystem::path& game,const std::filesystem::path& input,bool cold) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<=4,"Expected a converted lesson");
    const std::string spelling="\x96\xbc", reading="\x82\xc8", corrected=reading+reading;
    const auto inspect=[&](const auto& data,bool edited) {
        const auto owners=RoomSaveOwners::FromActorGraph(data.actor);
        const auto& word=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
        Require(data.profile.ReadProfile().actor==actor && word.at(1).text==spelling &&
                word.at(2).text==(edited?corrected:reading) && bool(word.at(0).word&0x2000)==edited,
                "Unexpected saved spelling, reading or confirmation flag");
        return word.at(4).word&0x0fffffffu;
    };
    const auto used=inspect(*saved,cold);
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    auto memo=[&] {
        run->OpenSection(1,8);
        run->Key(0x80);
        const auto item=run->room.notebook_snapshot();
        Require(item.tab==13 && item.count==1 && item.row==163 && item.written==spelling && item.reading==corrected,
                "Memo lost the corrected reading");
        run->CloseSection();
    };
    if(cold) {
        memo();
        const auto activity=run->room.activity_snapshot().serial;
        run->OpenMenu();
        run->Key(0x2000);
        run->Until([&]{return run->room.conversation_snapshot().word_entry_interactive;},
                   "Free lesson after reading reload did not reach the editor");
        run->Key(0x2000);
        Require(run->room.teaching_snapshot().picking,"Fresh lesson did not open the kana group");
        run->Key(0x2000);
        const auto draft=run->room.teaching_snapshot();
        Require(draft.candidates_known && draft.composition==reading && draft.written.empty() &&
                draft.candidates.size()==23 && draft.candidate_count==23 && draft.candidate_index==-1 &&
                draft.candidates.front()==spelling,"Saved selection did not become the first prediction");
        CheckLessonPredictions(draft.candidates,true);
        run->Key(0x1000);
        const auto picked=run->room.teaching_snapshot();
        Require(picked.choosing_candidate && picked.candidate_index==0 &&
                picked.candidates==draft.candidates,"The first restored alternative could not be selected");
        run->Key(0x4000);
        run->Key(0x8000);
        run->Key(0x80);
        run->Key(0x80);
        run->Key(0x2000);
        run->Until([&]{
            const auto state=run->room.activity_snapshot();
            return run->room.conversation_snapshot().completed && state.serial>activity && state.started_command;
        },"Cancelling the restored menu did not return to activity");
        Require(!run->room.teaching_snapshot().learned_serial,"Cancellation created a new word");
        memo();
        std::cout<<"Actor "<<actor<<" cold predictions 24 to 23 index 9 to 0 cancel 1 retained memo 163\n";
        Require(ReadRetailSlot(input)==original && !std::filesystem::exists(game/"savedata"),"Read-only room changed the slot");
        std::cout<<"Actor "<<actor<<" cold memo row 163 confirmed\n";
        return 0;
    }
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No idle contact period");
    const auto activity=run->room.activity_snapshot().serial;
    // Controlled draws after the cold greeting. Skip the invitation
    // and first-day category, then use the [20, 23) reading branch.
    run->rng.ApplyInitializerTimeT32(actor<2?69:440,1,"Contact reading branch");
    constexpr unsigned roots[]{0x4e27,0x4e20,0x4e74,0x4d85,0x4d47};
    constexpr unsigned replies[]{0xc266,0xcd78,0xc165,0xcec7,0xcb98};
    auto tap=[&](unsigned key){run->Step(key);run->Step();};
    tap(0x2000);
    unsigned answers=0,editors=0,previous=0;
    bool answered=false,echo=false;
    unsigned topic=0,reply=0;
    for (unsigned i=0;i<6000;++i) {
        const auto state=run->room.conversation_snapshot();
        Require(!state.boundary_pc && !state.argument &&
                (!state.topic_pc || state.topic_pc==roots[actor]),"Unexpected reading selection");
        if (state.completed) break;
        if (state.message_revealed && state.message_pc==replies[actor]) {
            Require(state.word_operands.size()==1,"Expected the corrected word in the reply");
            const auto& word=state.word_operands[0];
            Require(word.field==2 && word.row==163 && state.message.substr(word.offset,word.length)==corrected,
                    "Reply did not use the committed reading");
            topic=state.topic_pc; reply=state.message_pc;
            echo=true;
        }
        if(state.word_entry_interactive) {
            Require(answers==2 && editors==0 && !run->room.teaching_snapshot().word_open,
                    "Expected the reading keyboard after the second answer");
            ++editors;
            // A type-2 editor has no teaching draft. Check the original
            // reading plus this one kana in the reply and the saved memo.
            tap(0x2000); run->Rest(5); tap(0x2000);
            tap(0x8000); tap(0x2000);
            previous=0;
            continue;
        }
        unsigned press=0;
        if(!state.option_count) answered=false;
        if(state.option_count && !answered && !previous) {
            Require(state.option_count==2 && answers<3,"Unexpected correction menu");
            if(!answers) tap(0x40);
            press=0x2000;
            answered=true;
            ++answers;
        }
        run->Step(press);
        if(press) Require(run->room.conversation_snapshot().chosen_option==(answers==1 ? 2 : 1),
                          "The conversation did not accept the requested answer");
        previous=press;
    }
    Require(run->room.conversation_snapshot().completed && answers==3 && editors==1 && echo && topic==roots[actor],
            "Incomplete reading correction");
    run->Until([&]{const auto a=run->room.activity_snapshot();return a.serial>activity && a.started_command;},
               "No activity after reading correction");
    const auto resumed=*run->room.activity_snapshot().started_command;
    memo();
    run->Save();
    const auto result=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=inspect(*result,true);
    std::cout<<"Actor "<<actor<<" reading topic "<<std::hex<<topic<<" echo "<<reply<<std::dec
             <<" answers "<<answers<<" editor "<<editors<<" memo row 163 activity "<<resumed
             <<" uses "<<used<<" to "<<after<<std::endl;
    Require(used==0 && after==1 && ReadRetailSlot(input)==original,"Wrong use count or changed donor");
    return 0;
}

int SaveReadingLesson(const std::filesystem::path& game,unsigned actor,const std::filesystem::path& initial={}) {
    using namespace dokodemo::gameplay;
    Require(actor<=4 && (actor==0)==!initial.empty(),"Invalid reading lesson");
    if(actor) {
        const int result=CheckNamedIntroduction(game,0,false,0,RoomMenuLesson::converted,
                                                 ActorSlotCheck::menu_save,actor);
        if(result) return result;
    } else {
        const auto prior=DecodeTestSlot(ReadRetailSlot(initial));
        Require(prior->profile.ReadProfile().actor==0,"Expected a Toro slot");
        auto run=std::make_unique<ResumeDayRoom>(game,*prior,prior->profile.SavedAt());
        run->keyboard=std::make_unique<TitleRenderer>();
        std::string error;
        if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
        run->Start(1,1);
        run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No idle period before lesson");
        CheckRoomMenuLesson(run->room,run->font,run->rng,run->frame,run->calendar,*run->keyboard,
                            RoomMenuLesson::converted,actor,true);
        run->Save();
        const auto lesson=run->room.teaching_snapshot();
        ReportContactWord("saved_contact_word",lesson.learned_written,lesson.learned_reading);
    }
    const auto slot=game/"savedata"/"UCJS10002000";
    const auto saved=DecodeTestSlot(ReadRetailSlot(slot));
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& word=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
    Require(saved->profile.ReadProfile().actor==actor && word.at(1).text=="\x96\xbc" && word.at(2).text=="\x82\xc8" &&
            (word.at(0).word&0x2024)==0x24 && word.at(7).word==0x20002000u,
            "Expected an unconfirmed reading in the saved word");
    std::cout<<"Actor "<<actor<<" converted word saved with pending reading at 163\n";
    return 0;
}
