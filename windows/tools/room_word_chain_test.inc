// Toro's scheduled invitation can enter a local round after a lesson.
// This does not open a meeting or use a second character.
static void CheckLocalWordChain(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
                                const gameplay::ColdRoomActor& actor,
                                const recovered::PackageView& font,unsigned now,ObservedProgram& seen) {
    constexpr char naka[]="\x82\xc8\x82\xa9", kao[]="\x82\xa9\x82\xa8", kan[]="\x82\xa9\x82\xf1";
    constexpr char mixed[]="\x82\xc8" "1"; // na followed by the digit 1
    enum class Review { none, defer, extend };
    struct Round {
        const char* name;
        const char* more;
        const char* entry;
        unsigned outcome;
        bool reply;
        const char* conversion=nullptr;
        Review review=Review::none;
    };
    const Round rounds[]{
        {"empty-pool","",naka,0x891a4,false},
        {"reply",kao,naka,0x88cee,true,"\x83\x69\x83\x4a"},
        {"reply-n",kan,naka,0x88ca0,true},
        {"wrong-initial","","\x82\xad\x82\xa2",0x88f4d,false},
        {"player-n","","\x82\xc8\x82\xf1",0x89102,false},
        {"wrong-pool",kao,"\x82\xc8\x82\xdc",0x891a4,false},
        {"decline","",nullptr,0x88dac,false},
        {"cancel","","",0x3f59,false},
        {"used","","\x82\xc8\x82\xc8",0x891a4,false},
        {nullptr,"",mixed,0x8901d,false,nullptr,Review::defer},
        {nullptr,"",mixed,0x88ff4,false,nullptr,Review::extend},
    };
    const auto play=[&](gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                        const Round& round,int reply_initial=0xa982) {
        const auto& words=talk.vocabulary();
        const auto initial=words.PredicateGroup(0x2813,0);
        const unsigned row=*round.more?165:164;
        const bool review=round.review!=Review::none,extend=round.review==Review::extend;
        std::string expected=round.entry?round.entry:"";
        if(extend) {
            expected.clear();
            for(unsigned i=0;i<16;++i) expected+="\x82\xc8";
        }
        bool asked=false,deferred=false,warning=false;
        Check(initial.size()==12 && initial.back()==0 && words.FieldInt(163,18)==0xc882 &&
              words.FieldText(163,1)!=words.FieldText(163,2) &&
              (!*round.more || words.FieldInt(164,18)==reply_initial),"Unexpected word chain setup");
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
            if(review && talk.word_entry_requested()) {
                const auto& initial_reading=talk.keyboard_initial_reading();
                Check(reading && (initial_reading ? extend && editors==1 && *initial_reading==mixed :
                      !editors && answers==3),"Wrong word chain keyboard owner");
                ++editors;
                gameplay::RoomWordEntry editor;
                std::string error;
                if(!editor.Load(dir.parent_path()/"title",error)) throw std::runtime_error(error);
                if(initial_reading) editor.OpenReading(*initial_reading,0,true);
                else editor.Open(0);
                const auto tap=[&](unsigned button) {
                    editor.Step(button,&font);
                    for(unsigned i=0;i<10;++i) editor.Step(0,&font);
                    Check(!editor.boundary_pc(),"Word chain keyboard stopped");
                };
                tap(0);
                if(initial_reading) {
                    // Erase the digit, then fill the remaining fifteen reading cells with na.
                    tap(0x4000);
                    for(unsigned i=1;i<16;++i) { tap(0x2000); tap(0x2000); }
                } else {
                    // Center group, then the digit group at the lower right.
                    for(unsigned key:{0x2000u,0x2000u,0x40u,0x40u,0x20u,0x2000u,0x2000u}) tap(key);
                    Check(editor.composition()==mixed,"Missing mixed word");
                    tap(0x8000);
                }
                tap(0x8000);
                tap(0x8000);
                Check(editor.phase()==gameplay::RoomWordEntry::Phase::closed_word &&
                      (initial_reading ? editor.written()==expected :
                       editor.written()==mixed && editor.reading()==mixed),"Word chain keyboard result");
                talk.FinishWordEntry(editor.written(),editor.reading());
            } else if(talk.word_entry_requested()) {
                Check(round.entry && reading && answers==3 && !editors,"Unexpected word chain editor");
                ++editors;
                if(round.conversion) {
                    Check(!talk.keyboard_initial_reading(),"Expected a new word, not a reading edit");
                    gameplay::RoomWordEntry editor;
                    std::string error;
                    if(!editor.Load(dir.parent_path()/"title",error)) throw std::runtime_error(error);
                    editor.Open(0);
                    const auto tap=[&](unsigned key) {
                        editor.Step(key,&font);
                        for(unsigned i=0;i<10;++i) editor.Step(0,&font);
                        Check(!editor.boundary_pc(),"Word chain keyboard hit a conversion boundary");
                    };
                    // Enter na from the center group and ka from the group above.
                    for(unsigned key:{0u,0x2000u,0x2000u,0x10u,0x2000u,0x2000u,0x1000u}) tap(key);
                    Check(editor.choosing_candidate() && editor.composition()==round.entry,
                          "Word chain conversion did not open for the entered kana");
                    const auto& choices=editor.candidate_texts();
                    const auto match=std::find(choices.begin(),choices.end(),round.conversion);
                    Check(match!=choices.end(),"Missing katakana word chain spelling");
                    const auto index=static_cast<unsigned>(match-choices.begin());
                    for(unsigned i=0;i<index;++i) tap(0x20);
                    Check(editor.candidate_index()==index,"Wrong word chain conversion cursor");
                    tap(0x2000);
                    tap(0x8000);
                    tap(0x8000);
                    Check(editor.phase()==gameplay::RoomWordEntry::Phase::closed_word &&
                          editor.written()==round.conversion && editor.reading()==round.entry,
                          "Closing the word chain editor changed the spelling or reading");
                    talk.FinishWordEntry(editor.written(),editor.reading());
                } else talk.FinishWordEntry(round.entry,round.entry);
            }
            unsigned button=confirm?0x2000:0;
            if(!talk.answer_visible()) answered=false;
            const bool second=review && (talk.message_pc()==0x4212 || (!extend && talk.message_pc()==0x4230));
            const unsigned option=(answers==1 && !round.entry) || second ? 1u : 0u;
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
                if(last==0x8909e) {
                    submitted=reading && field(row,1);
                    if(round.conversion)
                        Check(words.FieldText(row,1)==round.conversion &&
                              talk.text().find(round.conversion)!=std::string_view::npos,
                              "Word chain did not repeat the selected spelling");
                }
                if(last==0x88c2a) {
                    replied=submitted && field(164,1) && words.FieldText(164,1)==round.more;
                    if(!round.name)
                        Check(round.reply && replied && talk.text().find(round.more)!=std::string_view::npos,
                              "Follow-up reply lost the spelling of the edited word");
                }
                if(review && last==0x4212)
                    asked=field(row,2) && talk.text().find(mixed)!=std::string_view::npos;
                if(review && last==0x88ee9) deferred=asked;
                if(review && last==0x88fa5)
                    warning=asked && field(row,2) && talk.text().find(expected)!=std::string_view::npos;
                if(last==round.outcome) outcome=true;
            }
            if(auto result=talk.TakeScheduledReturn()) {
                Check(*result && !talk.scheduled_room_event_active(),"Word chain did not release its owner");
                returned=true;
            }
        }
        const bool taught=round.entry && *round.entry;
        Check(timer && confirmed && hidden && returned && outcome && replied==round.reply &&
              reading==bool(round.entry) && editors==unsigned(bool(round.entry))+unsigned(extend) &&
              answers==(review?(extend?13u:12u):taught?10u:round.entry?3u:2u),"Wrong word chain ending");
        if(taught) Check(words.FieldText(row,2)==expected,"Word chain lost the new reading");
        if(review) Check(warning && deferred==!extend && !submitted && words.FieldText(row,1)==mixed &&
                         bool(words.FieldInt(row,0)&0x2000)==extend,"Wrong reading rejection or dictionary row");
        Check(words.PredicateGroup(0x2813,0)==initial,"Stale initial in word chain filter");
        for(unsigned id=163;id<=row;++id) Check(!(words.FieldInt(id,11)&2),"Word still marked after the invitation");
        RecordProgram(seen,*trace);
        if(!round.name) return; // Additional paths only extend the observed program.
        std::cout<<"Local chain "<<round.name<<" answers "<<answers<<" editor "<<editors
                 <<" opening "<<reading<<" reply "<<(replied?164:0)<<" outcome "<<std::hex<<round.outcome
                 <<std::dec<<" restored 1 returned 1"<<std::endl;
    };
    for(const auto& round:rounds) {
        auto talk=base;
        auto body=actor;
        // The spelling and reading differ. The opening comes from this row
        // and the required initial kana is the last one in its reading.
        capacity_test::Lesson(talk,body,font,20,163,false,17);
        if(*round.more) capacity_test::Lesson(talk,body,font,0,164,false,17,nullptr,round.more);
        play(talk,body,round);
        if(!round.name || std::string_view(round.name)!="empty-pool") continue;

        // The player's first answer is now a learned word. Follow the
        // same ending twice, changing only that word's reading.
        auto& words=talk.vocabulary();
        const int uses=words.FieldInt(164,4);
        const auto serial=talk.learned_word_serial();
        constexpr char naa[]="\x82\xc8\x82\x9f\x81\x5b"; // na, small a, long mark
        constexpr char aka[]="\x82\xa0\x82\xa9";
        Check(words.FieldText(164,1)==naka && words.FieldText(164,2)==naka,
              "Missing word from the completed invitation");
        {
            auto control=std::make_unique<gameplay::RoomTalkState>(talk);
            auto copy=std::make_unique<gameplay::ColdRoomActor>(body);
            play(*control,*copy,{nullptr,naka,naa,0x891a4,false},0xc882);
            Check(control->vocabulary().FieldInt(164,4)==uses &&
                  control->learned_word_serial()==serial+1,"Unedited reading matched the wrong initial");
        }
        gameplay::RoomWordEntry editor;
        std::string error;
        if(!editor.Load(dir.parent_path()/"title",error)) throw std::runtime_error(error);
        editor.OpenReading(words.FieldText(164,2),0,false);
        // Erase both kana. Select a and ka from the first two groups.
        for(unsigned key:{0u,0x4000u,0x4000u,0x10u,0x80u,0x2000u,0x2000u,
                          0x20u,0x2000u,0x2000u,0x8000u,0x8000u}) {
            editor.Step(key,&font);
            for(unsigned tick=0;tick<10;++tick) editor.Step(0,&font);
            Check(!editor.boundary_pc(),"Reading correction reached a conversion boundary");
        }
        Check(editor.phase()==gameplay::RoomWordEntry::Phase::closed_word &&
              editor.written()==aka,"Wrong follow-up reading from the keyboard");
        words.ChangeMemoReading(164,editor.written());
        play(talk,body,{nullptr,naka,naa,0x88cee,true},0xa082);
        Check(words.FieldText(164,1)==naka && words.FieldText(164,2)==aka &&
              words.FieldInt(164,4)==uses+1 && talk.learned_word_serial()==serial+1,
              "Toro did not reuse the edited word exactly once");
    }
}
