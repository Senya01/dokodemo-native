// Toro's scheduled invitation can enter a local round after a lesson.
// This does not open a meeting or use a second character.
static void CheckLocalWordChain(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                                const recovered::PackageView& font,unsigned now,std::vector<unsigned short>& seen) {
    constexpr char naka[]="\x82\xc8\x82\xa9", kao[]="\x82\xa9\x82\xa8", kan[]="\x82\xa9\x82\xf1";
    struct Round {
        const char* name;
        const char* more;
        const char* entry;
        unsigned outcome;
        bool reply;
    };
    const Round rounds[]{
        {"empty-pool","",naka,0x891a4,false},
        {"reply",kao,naka,0x88cee,true},
        {"reply-n",kan,naka,0x88ca0,true},
        {"wrong-initial","","\x82\xad\x82\xa2",0x88f4d,false},
        {"player-n","","\x82\xc8\x82\xf1",0x89102,false},
        {"wrong-pool",kao,"\x82\xc8\x82\xdc",0x891a4,false},
        {"decline","",nullptr,0x88dac,false},
        {"cancel","","",0x3f59,false},
        {"used","","\x82\xc8\x82\xc8",0x891a4,false},
    };
    for(const auto& round:rounds) {
        auto talk=base;
        auto body=actor;
        // The spelling and reading differ. The opening comes from this row
        // and the required initial kana is the last one in its reading.
        capacity_test::Lesson(talk,body,font,20,163,false,17);
        if(*round.more) capacity_test::Lesson(talk,body,font,0,164,false,17,nullptr,round.more);
        const auto& words=talk.vocabulary();
        const auto initial=words.PredicateGroup(0x2813,0);
        const unsigned row=*round.more?165:164;
        Check(initial.size()==12 && initial.back()==0 && words.FieldInt(163,18)==0xc882 &&
              words.FieldText(163,1)!=words.FieldText(163,2) &&
              (!*round.more || words.FieldInt(164,18)==0xa982),"Unexpected word chain setup");
        const auto trace=talk_sweep::Track(talk,true);
        unsigned previous=0,editors=0,answers=0,last=0;
        bool answered=false,timer=false,offered=false,hidden=false,confirmed=false;
        bool opening=false,reading=false,submitted=false,replied=false,outcome=false,returned=false;
        Check(talk.BeginScheduledRoomEvent(0,now-720,{1,1,now,{}}),"Missing word game invitation");
        for(unsigned frame=0;frame<16000 && !returned;++frame) {
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Invalid word chain draw");
                talk.SupplyRandom(0);
            }
            if(auto wait=talk.TakeScheduledActivityDeadline()) {
                Check(!timer && *wait==now+15,"Wrong word chain timer");
                timer=true;
            }
            bool confirm=false;
            if(auto visible=talk.TakeScheduledNavigation()) {
                Check(timer && !hidden && *visible!=offered,"Word chain navigation out of order");
                if(*visible) offered=confirm=true;
                else hidden=true;
            }
            if(auto cmd=talk.TakeScheduledActorCommand(0)) Check(body.Request(*cmd),"Missing word chain activity");
            Check(!talk.TakeScheduledActorCommand(1),"Unexpected second character in word chain");
            if(talk.word_entry_requested()) {
                Check(round.entry && reading && answers==3 && !editors,"Unexpected word chain editor");
                ++editors;
                talk.FinishWordEntry(round.entry,round.entry);
            }
            unsigned button=confirm?0x2000:0;
            if(!talk.answer_visible()) answered=false;
            const unsigned option=answers==1 && !round.entry ? 1u : 0u;
            if(talk.answer_interactive() && !answered && !previous) {
                if(answers<3) Check(talk.answer_options().size()==(answers==2?3:2),"Wrong word chain choices");
                if(talk.answer_cursor()==option) {
                    button=0x2000;
                    answered=true;
                    ++answers;
                } else button=0x40;
            }
            if(!body.Advance()) throw std::runtime_error(body.error());
            talk.Step(button,true,body.command_ready(),&font,false,confirm);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto site=talk.ordinary_frontier()) throw std::runtime_error("Word chain stopped at "+std::to_string(*site));
            if(button==0x2000 && !confirm) Check(talk.last_answer()==int(option+1),"Word chain answer ignored");
            previous=button;
            confirmed|=confirm;
            if(talk.message_revealed() && !talk.text().empty() && last!=talk.message_pc()) {
                last=talk.message_pc();
                const auto field=[&](unsigned id,unsigned index) {
                    const auto& items=talk.message_word_operands();
                    return items.size()==1 && items.front().row==id && items.front().field==index;
                };
                if(last==0x88df4) opening=field(163,1);
                if(last==0x88e09) reading=opening && field(163,2);
                if(last==0x8909e) submitted=reading && field(row,1);
                if(last==0x88c2a) replied=submitted && field(164,1) && words.FieldText(164,1)==round.more;
                if(last==round.outcome) outcome=true;
            }
            if(auto result=talk.TakeScheduledReturn()) {
                Check(*result && !talk.scheduled_room_event_active(),"Word chain did not release its owner");
                returned=true;
            }
        }
        const bool taught=round.entry && *round.entry;
        Check(timer && confirmed && hidden && returned && outcome && replied==round.reply &&
              reading==bool(round.entry) && editors==unsigned(bool(round.entry)) &&
              answers==(taught?10u:round.entry?3u:2u),"Wrong word chain ending");
        if(taught) Check(words.FieldText(row,2)==round.entry,"Word chain lost the new reading");
        Check(words.PredicateGroup(0x2813,0)==initial,"Stale initial in word chain filter");
        for(unsigned id=163;id<=row;++id) Check(!(words.FieldInt(id,11)&2),"Word still marked after the invitation");
        RecordProgram(seen,*trace);
        std::cout<<"Local chain "<<round.name<<" answers "<<answers<<" editor "<<editors
                 <<" opening "<<reading<<" reply "<<(replied?164:0)<<" outcome "<<std::hex<<round.outcome
                 <<std::dec<<" restored 1 returned 1"<<std::endl;
    }
}
