// Reload a completed lesson, return to the destination and offer the first
// word again. The second lesson must update a trait without taking a new row.
void RepeatAway(ResumeDayRoom& run, unsigned actor, unsigned scene, int location,
                const std::string& display, unsigned place_ask, unsigned place_no) {
    constexpr unsigned question[]{0xabe9,0xb6cb,0xab1c,0xb815,0xb4f1};
    const auto& room=run.room;
    const auto prev=room.activity_snapshot().serial;
    auto tap=[&](unsigned input) { run.Step();run.Step(input);run.Step(); };
    run.OpenMenu();tap(0x2000);
    run.Until([&]{return room.conversation_snapshot().word_entry_interactive;},"No repeat editor");
    tap(0x2000);run.Rest(4);
    Require(room.teaching_snapshot().picking,"Repeat kana group");
    tap(0x2000);tap(0x8000);tap(0x8000);
    Require(room.teaching_snapshot().written=="\x82\xc8","Repeat editor did not select the same spelling");
    tap(0x8000);
    unsigned last=0;
    bool answered=false,offered=false,declined=false;
    for(unsigned t=0;t<7200;++t) {
        const auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Repeat boundary "+std::to_string(state.boundary_pc));
        if(state.message_revealed && !state.message.empty() && state.message_pc!=last) {
            last=state.message_pc;
            if(last==place_ask) {
                const auto word=state.message.find("\x82\xc8");
                Require(answered && location!=163 && word!=std::string::npos &&
                        state.message.find(display,word+2)!=std::string::npos,
                        "Unexpected word or location during the second visit");
            }
            if(last==place_no) declined=true;
        }
        if(state.option_count) {
            if(!answered) {
                Require(last==question[actor] && state.option_count==3,"Missing repeat trait choices");
                answered=true;
            } else {
                // 81A0 and its counterparts skip the offer when both arguments are the same row.
                Require(last==place_ask && !offered && state.option_count==2,"Unexpected second visit prompt");
                offered=true;
                tap(0x40);
            }
            tap(0x2000);
        } else run.Step();
        const auto a=room.activity_snapshot();
        if(!state.completed || !a.started_command || a.serial<=prev || a.remaining_ticks<=3) continue;
        Require(answered && offered==(location!=163) && declined==offered && a.inputs.scene==scene &&
                !room.teaching_snapshot().learned_serial,
                "Unexpected new word or automatic return");
        std::cout<<"Repeat actor "<<actor<<" question "<<std::hex<<question[actor]<<std::dec
                 <<" row 163 answer 1 declined "<<declined<<" away ASC "<<*a.started_command<<std::endl;
        run.OpenMenu();run.Key(0x40);run.Key(0x2000);
        run.Until([&]{
            const auto home=room.activity_snapshot();
            return home.serial>a.serial && home.started_command && !home.inputs.scene;
        },"Repeat did not return home",6400);
        return;
    }
    throw std::runtime_error("No activity after repeating an existing spelling");
}

// Use the first unlocked destination. The words must be taught in the room
// that owns the current location, with a different spelling for each answer.
int CheckLocationLesson(const std::filesystem::path& game,const std::filesystem::path& input,bool repeat=false) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<5,"Unknown room actor");
    struct Sites { unsigned scene,ask,yes,no; };
    constexpr Sites locations[]{{12,0x449d,0x44d0,0x451c},{19,0x44d5,0x4511,0x4555},
        {3,0x44ae,0x44e1,0x4528},{16,0x43bb,0x43ee,0x4437},{11,0x436d,0x43ad,0x43f6}};
    const auto sites=locations[actor];
    auto clock=saved->profile.SavedAt();
    clock[3]=12; clock[2]=0;
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    auto& room=run->room;
    run->OpenMenu();run->Key(0x40);run->Key(0x2000);
    run->Until([&]{return room.conversation_snapshot().option_count>=2;},"No place for the test");
    const auto old=room.activity_snapshot().serial;
    int location=-1;
    std::string display;
    const auto idle=[&](unsigned serial,unsigned scene) {
        const auto a=room.activity_snapshot();
        return a.inputs.scene==scene && a.serial>serial && a.started_command && a.remaining_ticks>3;
    };
    for(unsigned i=0;i<5800 && !idle(old,sites.scene);++i) {
        run->Step(i==1?0x2000:0);
        for(const auto& event:room.departure_events()) if(std::string_view(event.name)=="selected") {
            for(const auto& [key,v]:event.values) if(std::string_view(key)=="row") location=v;
            display=event.text.at(0);
        }
    }
    std::cout<<(repeat?"Second visit actor ":"Actor ")<<actor<<" scene "<<room.activity_snapshot().inputs.scene
             <<" location "<<location<<std::endl;
    Require(idle(old,sites.scene) && location>=0 && location<(repeat?166:163) && !display.empty(),
            "Missing location word");
    if(repeat) {
        const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
        const auto& original_row=before.dictionary.children.at(0).children.at(163).children.at(0).children;
        Require(original_row.at(1).text=="\x82\xc8" && original_row.at(2).text==original_row.at(1).text &&
                !(original_row.at(15).word&0x0fffffffu),"Unexpected prior word history");
        const auto& original_place=before.dictionary.children.at(0).children.at(location).children.at(0).children;
        Require(original_place.at(1).text==display,"Place spelling differs from the restored dictionary");
        RepeatAway(*run,actor,sites.scene,location,display,sites.ask,sites.no);
        const auto command=*room.activity_snapshot().started_command;
        run->Save();
        const auto updated=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
        const auto after=RoomSaveOwners::FromActorGraph(updated->actor);
        const auto& rows=after.dictionary.children.at(0).children;
        const auto& row=rows.at(163).children.at(0).children;
        const auto bits=row.at(15).word&0x0fffffffu;
        Require(bits && !(bits&(bits-1)) && bits<(1u<<22) && row.at(1).text==original_row.at(1).text &&
                row.at(2).text==original_row.at(2).text && row.at(7).word==original_row.at(7).word &&
                row.at(8).word==original_row.at(8).word && !rows.at(166).children.at(0).children.at(0).word,
                "Repeat changed the row or missed the trait");
        Require(ReadRetailSlot(input)==original && run->saves==1,"Repeat changed the incoming slot");
        std::cout<<"Repeat actor "<<actor<<" saved one trait "<<bits<<" home ASC "<<command<<std::endl;
        return 0;
    }
    std::string words[3];
    for(unsigned pass=0;pass<3;++pass) {
        const auto expected_scene=pass==2?0u:sites.scene;
        if(pass==2) {
            const auto prior=room.activity_snapshot().serial;
            run->OpenMenu();run->Key(0x40);
            Require(room.teaching_snapshot().menu_cursor==2,"No manual home command");
            run->Key(0x2000);
            run->Until([&]{return idle(prior,0);},"No new home activity",6400);
        }
        const auto prev=room.activity_snapshot().serial;
        auto tap=[&](unsigned input) { run->Step();run->Step(input);run->Step(); };
        run->OpenMenu();tap(0x2000);
        run->Until([&]{return room.conversation_snapshot().word_entry_interactive;},"No lesson editor");
        if(pass) tap(pass==1?0x20:0x80);
        tap(0x2000);run->Rest(4);
        Require(room.teaching_snapshot().picking,"Kana group");
        tap(0x2000);tap(0x8000);tap(0x8000);
        words[pass]=room.teaching_snapshot().written;
        Require(words[pass].size()==2,"Missing kana in word editor");
        for(unsigned i=0;i<pass;++i) Require(words[pass]!=words[i],"Duplicate lesson input");
        tap(0x8000);
        bool selected=false,asked=false,reply=false;
        unsigned last=0;
        for(unsigned i=0;i<7400;++i) {
            const auto state=room.conversation_snapshot();
            if(state.boundary_pc) throw std::runtime_error("Word frontier "+std::to_string(state.boundary_pc));
            if(state.message_revealed && !state.message.empty() && state.message_pc!=last) {
                last=state.message_pc;
                if(last==sites.ask) {
                    Require(pass<2,"Offered a location association after returning home");
                    const auto spelling=state.message.find(words[pass]);
                    const auto place=state.message.find(display,spelling==std::string::npos?0:spelling+words[pass].size());
                    Require(spelling!=std::string::npos && place!=std::string::npos,
                            "The question did not show the current word and the location spelling");
                }
                if(last==(pass?sites.yes:sites.no)) reply=true;
            }
            if(state.option_count==19) {
                Require(!selected,"Repeated category selection");
                selected=true;
                for(unsigned k=1;k<17;++k) tap(0x40);
                tap(0x2000);
            } else if(state.option_count) {
                if(last==sites.ask) {
                    Require(!asked && state.option_count==2,"Repeated place question");
                    asked=true;
                    if(!pass) tap(0x40);
                }
                tap(0x2000);
            } else run->Step();
            if(state.completed && idle(prev,expected_scene)) break;
        }
        const auto learned=room.teaching_snapshot();
        Require(learned.learned_serial==pass+1 && learned.learned_row==int(163+pass) &&
                learned.learned_written==words[pass] && learned.learned_reading==words[pass] && selected,
                "Lost a word during the lesson");
        Require(idle(prev,expected_scene),"No new activity after the lesson");
        if(pass==2) {
            Require(!asked && !reply,"Place question remained active at home");
            std::cout<<"Home lesson 165 without location ASC "<<*room.activity_snapshot().started_command<<std::endl;
            break;
        }
        Require(asked && reply,"Location question or response missing");
        std::cout<<"Location lesson "<<163+pass<<" accepted "<<pass<<" reply "<<std::hex
                 <<(pass?sites.yes:sites.no)<<std::dec<<" away ASC "<<*room.activity_snapshot().started_command<<std::endl;
        if(!pass) run->CheckTravelMemo(actor,sites.scene);
    }
    run->Save();
    const auto after=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(after->actor);
    const auto& rows=owners.dictionary.children.at(0).children;
    const auto group=[&](unsigned row){return rows.at(row).children.at(0).children.at(10).word;};
    Require((group(location)>>28)==2 && group(location)==group(164) && !group(163) && !group(165),
            "Wrong saved relation after declining and accepting lessons");
    for(unsigned i=0;i<3;++i) {
        const auto& word=rows.at(163+i).children.at(0).children;
        Require(word.at(1).text==words[i] && word.at(2).text==words[i],"Saved spelling or reading mismatch");
    }
    Require(ReadRetailSlot(input)==original && run->saves==1,"Incoming slot changed");
    std::cout<<"Actor "<<actor<<" location "<<location<<" group "<<(group(164)&0x0fffffffu)
             <<" saved with row 164 only\n";
    return 0;
}
int CheckColdLocation(const std::filesystem::path& game,const std::filesystem::path& input) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto actor=saved->profile.ReadProfile().actor;
    const auto& rows=owners.dictionary.children.at(0).children;
    const auto& group=rows.at(164).children.at(0).children.at(10);
    const auto& trait=rows.at(163).children.at(0).children.at(15);
    const unsigned bits=trait.word&0x0fffffffu;
    Require(trait.word>>28==2 && bits && !(bits&(bits-1)) && bits<(1u<<22),
            "The cold slot lost the repeated trait");
    Require(actor>=0 && actor<5 && group.word==0x20000000u &&
            !rows.at(163).children.at(0).children.at(10).word &&
            !rows.at(165).children.at(0).children.at(10).word &&
            owners.relation_group.children.at(0).word==0x20000001u,
            "The cold slot lost the relation or the next group counter");
    unsigned matches=0,place=0;
    for(unsigned i=0;i<163;++i) {
        if(rows.at(i).children.at(0).children.at(10).word==group.word) {
            ++matches;
            place=i;
        }
    }
    Require(matches==1,"Linked the wrong number of existing location words");
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->Start(1,1);
    const auto old=run->room.activity_snapshot().serial;
    run->OpenSection(1,8);
    run->Key(0x80);
    unsigned mask=0;
    for(int i=0;i<3;++i) {
        if(i) run->Key(0x40);
        const auto memo=run->room.notebook_snapshot();
        Require(memo.tab==13 && memo.count==3 && memo.row>=163 && memo.row<=165 && memo.selection==i,
                "Memo entry is absent on the date tab");
        const auto& fields=rows.at(memo.row).children.at(0).children;
        Require(memo.written==fields.at(1).text && memo.reading==fields.at(2).text && !memo.written.empty(),
                "Saved reading or spelling differs from the open notebook");
        mask|=1u<<(memo.row-163);
    }
    Require(mask==7,"Repeated a memo entry");
    run->CloseSection();
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return a.serial>old && a.started_command && !a.inputs.scene;
    },"The cold notebook did not resume control at home",6400);
    Require(ReadRetailSlot(input)==original && !std::filesystem::exists(game/"savedata"),
            "The restored notebook modified a save");
    std::cout<<"Actor "<<actor<<" cold location "<<place<<" linked 164 memo 3 trait "<<bits<<" return "
             <<*run->room.activity_snapshot().started_command<<'\n';
    return 0;
}
