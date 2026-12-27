// An invitation to the news show uses the visiting player's name and
// their companion's nickname. Row 600 is the local player. The first card
// belongs in row 601 and only another Robo can supply a story.
static void CheckBulletins(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                           const recovered::PackageView& font,const std::filesystem::path& dir,
                           std::vector<unsigned short>& seen) {
    constexpr unsigned stories[]{0x66d39,0x66c94,0x66c1a,0x66b66,0x66a75,0x669a8};
    constexpr unsigned first[]{0x66d3b,0x66cd5,0x66c33,0x66bb4,0x66b01,0x66a0e};
    constexpr unsigned final[]{0x66dcf,0x66d14,0x66c6e,0x66bfc,0x66b44,0x66a4b};
    constexpr unsigned closing[]{0x66f5a,0x66f76,0x66f96};
    const auto noon=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    // The cards use the ordinary send and receive code. Keep the two
    // negative cases separate, as another actor can still be a reporter.
    const auto matching=ReceivedCardFrom(base,dir,1);
    const auto other=ReceivedCardFrom(base,dir,2);
    auto removed=matching;
    Check(removed.vocabulary().EraseFriendCard(1),"Could not remove the news guest");
    unsigned completed=0,phrases=0,previousDate=0,selected=0,storiesSeen=0;
    const auto run=[&](unsigned story,unsigned ending,unsigned variant,unsigned phrase,bool early) {
        const bool eligible=story<6;
        auto body=actor;
        auto talk=eligible?matching:story==6?other:removed;
        const auto now=noon+(early?840u:0u);
        talk.SetCalendarMinute(now);
        talk.SetRoomDay(early?2:1);
        const auto& words=talk.vocabulary();
        Check(words.CountMatches(0xcaa5)==unsigned(eligible) &&
              (story==7 ? !words.HasField(601,0) : words.FieldInt(601,22)==(eligible?1:2)),
              "Wrong news guest filter");
        const auto trace=talk_sweep::Track(talk,true);
        unsigned previous=0,last=0;
        bool timer=false,offered=false,confirmed=false,hidden=false,accepted=false,returned=false;
        bool time=false,draw=false,lead=false,tail=false,reply=false,done=false,phraseDraw=false,actionDraw=false;
        std::string choice;
        Check(talk.BeginScheduledRoomEvent(0,noon-720+(early?1440u:0u),{6,1,noon,{}}),"Missing news invitation");
        for(unsigned frame=0;frame<16000 && !returned;++frame) {
            if(auto bound=talk.random_requested()) {
                const auto pause=talk_sweep::Observe(talk);
                const auto pc=pause.resume;
                unsigned pick=0;
                if(pc==0x66fb9) pick=1;
                if(pc==0x6704b) pick=early?7:0;
                if(pause.kind==talk_sweep::Kind::procedure) {
                    Check(eligible && time && !draw && pc==0x670c3 && *bound==6 &&
                          talk_sweep::Procedure(talk,story)==stories[story],"Wrong news selector");
                    draw=true;
                    pick=story;
                }
                if(pc==0x66b9c || pc==0x66aa9) {
                    Check((story==3 || story==4) && !phraseDraw && *bound==9,"Wrong news phrase");
                    phraseDraw=true;
                    const auto speech=talk_sweep::ReadSpeech(talk);
                    choice=speech.pool.at(speech.phrases.at(0x24e6).at(phrase));
                    pick=phrase;
                }
                if(pc==0x66aaf || pc==0x669cc) {
                    Check(!actionDraw && ((story==4 && *bound==3) || (story==5 && *bound==2)),
                          "Wrong news variant");
                    actionDraw=true;
                    pick=variant;
                }
                if(pc==0x66f51) {
                    Check(tail && *bound==3,"Missing news commentary");
                    pick=ending;
                }
                Check(pick<*bound,"Out of range news draw");
                talk.SupplyRandom(pick);
            }
            if(auto wait=talk.TakeScheduledActivityDeadline()) {
                Check(!timer && *wait==now+15,"Wrong news deadline");
                timer=true;
            }
            bool confirm=false;
            if(auto visible=talk.TakeScheduledNavigation()) {
                Check(timer && !hidden && *visible!=offered,"News invitation order");
                if(*visible) offered=confirm=true;
                else hidden=true;
            }
            if(auto cmd=talk.TakeScheduledActorCommand(0))
                Check(body.Request(*cmd),"Missing news action");
            Check(!talk.TakeScheduledActorCommand(1) && !talk.word_entry_requested(),"Unexpected news input");
            unsigned button=confirm?0x2000:0;
            if(talk.answer_interactive() && !accepted && !previous) {
                Check(talk.answer_cursor()==0 && talk.answer_options().size()==2,"Wrong news invitation");
                button=0x2000;
                accepted=true;
            }
            if(!body.Advance()) throw std::runtime_error(body.error());
            talk.Step(button,true,body.command_ready(),&font,false,confirm);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("News stopped at "+std::to_string(*pc));
            if(button && !confirm) Check(talk.last_answer()==1,"News answer ignored");
            previous=button;
            confirmed|=confirm;
            if(talk.message_revealed() && !talk.text().empty() && last!=talk.message_pc()) {
                last=talk.message_pc();
                const auto text=talk.text();
                const auto& items=talk.message_word_operands();
                if(last==0x67077) time=accepted && text.find(early?"\x90\xe6\x93\xfa\x16 18":"\x96\x7b\x93\xfa\x16 11")!=text.npos;
                if(eligible) {
                    if(last==first[story]) {
                        Check(draw && items.size()==2 && items[0].row==601 && items[0].field==1 &&
                              items[1].row==601 && items[1].field==21 &&
                              text.find("MINA")<text.find("POKE") && text.find("POKE")!=text.npos,
                              "Guest name and companion did not reach the bulletin");
                        lead=true;
                    }
                    if(last==final[story]) {
                        if(phraseDraw) Check(!choice.empty() && text.find(choice)!=text.npos,"Wrong printed news phrase");
                        tail=lead;
                    }
                    if(last==closing[ending]) reply=tail;
                } else {
                    if(last==0x66e04) lead=time && !draw;
                    if(last==0x66e88) reply=lead && (story==6 ? items.size()==1 && items.front().row==601 : items.empty());
                }
                if(last==0x670db) done=reply;
            }
            if(auto result=talk.TakeScheduledReturn()) {
                Check(*result && !talk.scheduled_room_event_active(),"Bulletin owner not released");
                returned=true;
            }
        }
        Check(timer && confirmed && hidden && returned && done && draw==eligible &&
              phraseDraw==(story==3 || story==4) && actionDraw==(story==4 || story==5),"Incomplete news bulletin");
        if(story!=7) Check(words.FieldInt(601,4)==1 && !(words.FieldInt(601,11)&2),"Guest reuse changed");
        RecordProgram(seen,*trace);
        ++completed;
        previousDate+=early;
        phrases+=phraseDraw;
        selected+=draw;
        if(draw) storiesSeen|=1u<<story;
    };
    for(unsigned story=0;story<6;++story)
        for(unsigned ending=0;ending<3;++ending)
            for(unsigned variant=0;variant<(story==4?3u:story==5?2u:1u);++variant)
                for(unsigned phrase=0;phrase<(story==3 || story==4?9u:1u);++phrase)
                    for(bool early:{false,true}) run(story,ending,variant,phrase,early);
    run(6,0,0,0,false);
    run(7,0,0,0,true);
    Check(completed==248 && selected==246 && storiesSeen==63 && previousDate==124 && phrases==216,
          "Incomplete guest report coverage");
    std::cout<<"Robo news returned "<<completed<<" selected "<<selected<<" stories "<<storiesSeen
             <<" phrases "<<phrases<<" previous "<<previousDate<<" fallback "<<completed-selected<<std::endl;
}
