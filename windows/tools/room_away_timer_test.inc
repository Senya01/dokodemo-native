void AwayWord(ContinuousRoom& game,unsigned category,unsigned serial) {
    auto& room=game.room;
    const auto previous=room.activity_snapshot().serial;
    auto tap=[&](unsigned input) { game.Step();game.Step(input);game.Step(); };
    game.OpenMenu(); tap(0x2000);
    game.Until([&]{return room.conversation_snapshot().word_entry_interactive;},"No lesson before departure");
    if(serial==2) tap(0x20);
    tap(0x2000); game.Rest(4);
    Require(room.teaching_snapshot().picking,"Kana group");
    tap(0x2000);
    tap(0x8000); tap(0x8000);
    const auto spelling=room.teaching_snapshot().written;
    Require(spelling.size()==2,"Typed spelling length");
    tap(0x8000);
    bool selected=false;
    for(unsigned i=0;i<6000;++i) {
        auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Word frontier "+std::to_string(state.boundary_pc));
        if(state.option_count==19) {
            Require(!selected,"Repeated category selection");
            selected=true;
            for(unsigned k=1;k<category;++k) tap(0x40);
            tap(0x2000);
        } else if(state.option_count) tap(0x2000);
        else game.Step();
        const auto activity=room.activity_snapshot();
        if(state.completed && activity.serial>previous && activity.started_command) {
            const auto draft=room.teaching_snapshot();
            std::cout<<"Learned "<<draft.learned_row<<" category "<<category<<" serial "<<draft.learned_serial
                     <<" bytes "<<draft.learned_written.size()<<" ASC "<<activity.started_command.value()<<std::endl;
            Require(selected && draft.learned_serial==serial && draft.learned_written==spelling &&
                    draft.learned_reading==spelling && draft.learned_row==162+int(serial),"Wrong learned word");
            return;
        }
    }
    throw std::runtime_error("Lesson did not return");
}

// Look at the same completed surface as the game. With both actors visible,
// Kuro's green panel is to the left of the host's regular yellow panel.
void CheckDeliveryPanel(const ContinuousRoom& game,bool visitor) {
    const auto offset=((game.frames-1)%2)*surface;
    const auto rgb=visitor ? std::array<unsigned,3>{217,229,205} : std::array<unsigned,3>{251,243,187};
    unsigned pixels=0;
    for(unsigned y=0;y<180;++y) for(unsigned x=0;x<180;++x) {
        const auto at=offset+(512*y+(visitor?x:300+x))*4;
        if(std::equal(rgb.begin(),rgb.end(),game.frame.begin()+at)) ++pixels;
    }
    Require(pixels>=7000,visitor?"Missing green delivery panel on the left":
                                 "Missing yellow delivery panel on the right");
}

void AwayDelivery(ContinuousRoom& game,unsigned choice,const std::filesystem::path& install,unsigned actor) {
    auto& room=game.room;
    Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Outing sound verification needs null PCM");
    dokodemo::gameplay::TitleEffects effects(install/"assets/audio");
    unsigned cues=0,homes=0,topics=0;
    std::vector<int> commands,host,records;
    std::vector<unsigned> panels;
    unsigned last=0,previous=room.conversation_snapshot().serial;
    const auto& expected=deliveries.at(actor);
    bool opened=false,answered=false,answered_choice=false;
    game.Step(); game.Step(0x2000);
    for(unsigned i=0;i<18000;++i) {
        game.Step();
        const auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Gift boundary "+std::to_string(state.boundary_pc));
        if(state.serial==previous) continue;
        if(state.message_revealed && !state.message.empty() && state.message_pc!=last) {
            last=state.message_pc;
            const auto& lines=expected.panels;
            if(auto line=std::find(lines.begin(),lines.end(),last);line!=lines.end()) {
                Require(unsigned(line-lines.begin())==panels.size(),"Incorrect delivery panel order");
                CheckDeliveryPanel(game,(line-lines.begin())%2==0);
                panels.push_back(last);
            }
        }
        for(const auto& sound:room.requested_effects()) {
            if(sound.bank==5 && sound.group==1 && sound.sequence==5) {
                Require(sound.scaled && sound.volume==96 && !cues,"Unexpected two-note cue");
                if(!effects.Play(sound)) throw std::runtime_error(effects.Error());
                ++cues;
            }
        }
        for(const auto& event:room.departure_events()) {
            const std::string_view name=event.name;
            const auto field=[&](std::string_view key) {
                for(const auto& [k,v]:event.values) if(key==k) return int(v);
                throw std::runtime_error("Missing travel event field");
            };
            if(name=="robo-contact-topic" || name=="named-contact-topic") {
                Require(actor && field("site")==int(expected.caller) && field("topic")==int(expected.entry) &&
                        room.activity_snapshot().inputs.scene==int(expected.scene),"Wrong named gift caller");
                ++topics;
            }
            if(name=="contact-topic") {
                Require(!actor && field("kind")==int(expected.scene) && field("location_check")==int(expected.caller) &&
                        field("topic")==int(expected.entry) &&
                        !field("boundary"),"Wrong location or source gift handler");
                ++topics;
            }
            if(name=="consumed" && !field("scene")) ++homes;
            if(name=="scheduled-actor-selection") records.push_back(field("record"));
            if(name=="scheduled-actor-command")
                (field("record") ? commands : host).push_back(field("command"));
        }
        if(state.word_entry_interactive) {
            game.Step(0x8000);game.Step();game.Step(0x8000);
        } else if(state.option_count && !answered) {
            answered=true;
            if(last==expected.prompt) {
                Require(!answered_choice && state.option_count==2,"Unexpected number of present choices");
                if(choice==2) {game.Step(0x40);game.Step();}
                answered_choice=true;
            }
            game.Step(0x2000);
        } else if(!state.option_count) answered=false;
        if(const auto bag=room.inventory_snapshot();!opened && bag.list_ready) {
            opened=true;
            std::cout<<"Opened slot "<<bag.slot<<" gift "<<bag.id<<" rows "<<bag.count<<std::endl;
            Require(bag.slot==1 && bag.count==2 && EligibleDelivery(actor,choice,bag.id),"Wrong gift slot");
            game.Step(0x4000);
        }
        if(state.completed) {
            const int delta=int(choice)-1;
            const int receipt[]{143,186,190,191};
            Require(std::search(host.begin(),host.end(),std::begin(receipt),std::end(receipt))!=host.end(),
                    "Missing home receipt sequence");
            Require(opened && answered_choice && homes==1 && topics==1 && cues==1 &&
                    records==std::vector<int>{1,0,1,0,1,0} &&
                    panels.size()==expected.panels.size() &&
                    std::count(host.begin(),host.end(),87)==1 &&
                    commands==std::vector<int>{212+int(expected.scene),232+int(expected.scene),39,41,255,256,
                                               257+delta,259+delta,253+delta},
                    "Missing visiting actor, two-note cue or inventory visit");
            std::cout<<(actor?"Trip ":"Roof ")<<std::hex<<expected.caller<<" to "<<expected.entry<<std::dec
                     <<" answer "<<choice<<" switches "<<records.size()
                     <<" panels "<<panels.size()<<" visitor commands "<<commands.size()<<" host reaction 87"
                     <<" cue "<<cues<<" home "<<homes<<std::endl;
            return;
        }
    }
    throw std::runtime_error("Gift did not complete");
}
int CheckAwayTimer(const std::filesystem::path& game,const std::filesystem::path& input,unsigned choice,bool controlled) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    auto& timer=owners.outing_counter.children.at(0).children;
    const unsigned actor=saved->profile.ReadProfile().actor;
    Require(choice<=2 && actor<deliveries.size(),"Unknown answer or companion");
    const auto& expected=deliveries.at(actor);
    if(controlled) {
        // Set only the prior counter and interval in this component copy.
        // Leave the actual start minute from the intro and the slot intact.
        timer.at(0).word=0x20000013u;
        timer.at(2).word=0x20000005u;
        saved->actor=owners.ToActorGraph();
    }
    const auto before=timer.at(0).word&0x0fffffffu;
    std::cout<<"Input outing count "<<before<<" clock "<<(timer.at(3).word&0x0fffffffu)
             <<" interval "<<(timer.at(2).word&0x0fffffffu)<<" places "
             <<(owners.progress_flags[1].children.at(0).word&0x0fffffffu)<<std::endl;
    auto clock=saved->profile.SavedAt();
    clock[3]=actor ? 12 : 16; clock[2]=0;
    auto run=std::make_unique<ContinuousRoom>(game,*saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    if(choice) {
        AwayWord(*run,expected.first_category,1);
        AwayWord(*run,expected.next_category,2);
    }
    run->OpenMenu();
    run->Key(0x40); run->Key(0x2000);
    run->Until([&]{return run->room.conversation_snapshot().option_count>=2;},"No place for the test");
    const auto old=run->room.activity_snapshot().serial;
    run->Key(0x2000);
    run->Until([&]{const auto a=run->room.activity_snapshot();
        return a.inputs.scene && a.serial>old && a.started_command && a.remaining_ticks>3;
    },"Away activity did not reach an idle pause",6200);
    const auto scene=run->room.activity_snapshot().inputs.scene;
    std::cout<<"Away scene "<<scene<<std::endl;
    run->calendar[2]=1;
    Require(before==19 && scene==int(expected.scene),"Expected the starting place one contact before the counter threshold");
    if(choice) {
        const auto activity=run->room.activity_snapshot().serial;
        AwayDelivery(*run,choice,game,actor);
        run->Until([&]{
            const auto next=run->room.activity_snapshot();
            return !next.inputs.scene && next.serial>activity && next.started_command;
        },"Missing home activity after delivery",6400);
    } else {
        // The timer is checked before credit for the next conversation.
        run->Contact();
        Require(run->room.conversation_snapshot().topic_pc!=expected.entry,"Outing gift triggered before 20 contacts");
        run->Contact();
        Require(run->room.conversation_snapshot().topic_pc==expected.entry &&
                run->room.activity_snapshot().inputs.scene==int(expected.scene),"Cancelled lesson did not remain at the destination");
        const auto prev=run->room.activity_snapshot().serial;
        run->OpenMenu();run->Key(0x40);run->Key(0x2000);
        run->Until([&]{
            const auto next=run->room.activity_snapshot();
            return !next.inputs.scene && next.serial>prev && next.started_command;
        },"Missing manual return after cancellation",6400);
    }
    const auto activity=*run->room.activity_snapshot().started_command;
    run->Save();
    const auto after=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto saved_owners=RoomSaveOwners::FromActorGraph(after->actor);
    const auto& result=saved_owners.outing_counter.children.at(0).children;
    const auto count=result.at(0).word&0x0fffffffu,delay=result.at(2).word&0x0fffffffu;
    std::cout<<"After answer "<<choice<<" saved meter "<<count<<" interval "<<delay
             <<" home ASC "<<activity<<std::endl;
    if(choice) Require(count==1 && delay>=30 && delay<=299,"Wrong delivery clock");
    else Require(count==18 && delay==5 &&
                 !saved_owners.inventory.children.at(0).children.at(1).children.at(0).children.at(0).word,
                 "Cancellation recorded a gift or reset the wrong counter");
    Require(ReadRetailSlot(input)==original,"Source slot changed");
    return 0;
}

int CheckAwayLoad(const std::filesystem::path& game,const std::filesystem::path& input,unsigned choice) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& rows=owners.inventory.children.at(0).children;
    const auto& gift=rows.at(1).children.at(0).children;
    const auto& timer=owners.outing_counter.children.at(0).children;
    Require(choice==1 || choice==2,"Unknown outing answer");
    const auto actor=saved->profile.ReadProfile().actor;
    const auto expected=gift.at(0).word&0x0fffffffu;
    Require(EligibleDelivery(actor,choice,expected),"Wrong saved gift for the selected answer");
    std::cout<<"After reward "<<expected<<" meter "<<(timer.at(0).word&0x0fffffffu)
             <<" gift date "<<std::hex<<gift.at(4).word<<std::dec
             <<" text lengths "<<gift.at(1).text.size()<<"/"<<gift.at(2).text.size()<<std::endl;
    Require(timer.at(0).word==0x20000001 && (timer.at(2).word&0x0fffffffu)>=30 &&
            (timer.at(2).word&0x0fffffffu)<=299,"Successful gift lost the next interval");
    Require(gift.size()==10 && gift.at(0).word==(0x20000000u|expected) &&
            !gift[1].text.empty() && !gift[2].text.empty() && gift[3].word==0x20000000u &&
            gift[4].word>0x20000000u && gift[5].word==0x20000000u && !gift[6].word &&
            !gift[7].word && !gift[8].word && gift[9].word==0x20000000u,
            "The saved item lost its identity, date or default storage state");
    for(unsigned index:{163,164}) {
        const auto& word=owners.dictionary.children.at(0).children.at(index).children.at(0).children;
        Require(word.at(1).text.size()==2 && word[1].text==word.at(2).text,"Lost a lesson during delivery");
    }
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->Start(1,1);
    Require(!run->room.activity_snapshot().inputs.scene,"Outing gift resumed away from home");
    const auto old=run->room.activity_snapshot().serial;
    run->OpenMenu();run->Key(0x10);run->Key(0x10);
    Require(run->room.teaching_snapshot().menu_cursor==5,"Wrong inventory row");
    run->Key(0x2000);
    run->Until([&]{return run->room.inventory_snapshot().list_ready;},"No bag after restore");
    auto bag=run->room.inventory_snapshot();
    std::cout<<"Bag "<<bag.count<<" row "<<bag.slot<<" gift "<<bag.id<<" category "<<bag.category<<std::endl;
    Require(bag.count==2 && bag.slot==0 && bag.id>=0 && bag.id!=int(expected),
            "Original gift missing when restoring inventory");
    run->Key(0x40);
    bag=run->room.inventory_snapshot();
    std::cout<<"Bag "<<bag.count<<" row "<<bag.slot<<" gift "<<bag.id<<" category "<<bag.category<<std::endl;
    Require(bag.slot==1 && bag.id==int(expected) && bag.category==1,"Missing delivered item on reload");
    run->Key(0x4000);
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return !run->room.inventory_snapshot().visible && a.serial>old && a.started_command && !a.inputs.scene;
    },"Restored inventory did not resume activity",6400);
    Require(ReadRetailSlot(input)==original && !run->saves,"Cold inventory altered the slot");
    std::cout<<"Restored gift "<<bag.id<<" in slot 1 home ASC "
             <<run->room.activity_snapshot().started_command.value()<<std::endl;
    return 0;
}
