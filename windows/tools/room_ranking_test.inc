// Monthly rankings use names learned in the active room. In four lists
// a 14-way draw can replace a ranked name with the player. The fifth
// list skips that draw. No dictionary fields are written by this test.
static void CheckMonthlyRanking(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                                const recovered::PackageView& font,unsigned profile,
                                std::vector<unsigned short>& seen) {
    constexpr unsigned headlines[]{0x62b69,0x62be0,0x62c44,0x62c94,0x62ce0};
    constexpr unsigned replies[]{0x6292c,0x62952,0x6297b};
    const auto now=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    unsigned lessons=0,runs=0,questions=0,listed=0,branches=0;
    // First run type 3 with zero to four names, then every list with a reserve.
    for(unsigned scenario=0;scenario<10;++scenario) {
        const bool shortList=scenario<5;
        const auto count=shortList ? scenario : 6u;
        const auto type=shortList ? 3u : scenario-5;
        auto prepared=base;
        auto student=actor;
        const auto& dictionary=prepared.vocabulary();
        Check(dictionary.FieldInt(600,9)==(profile?1:2),"Wrong ranking profile");
        for(unsigned i=0;i<count;++i) {
            const Answers choices{1u,0u,2u,1u,i%4,type==4?4u:0u};
            capacity_test::Lesson(prepared,student,font,i,163+i,false,2,&choices);
            Check(dictionary.FieldInt(163+i,7)==4 && (dictionary.FieldInt(163+i,12)&0x1e)==(type==4?16:4),
                  "Wrong ranking lesson");
            ++lessons;
        }
        for(unsigned draw=shortList?13u:0u;draw<(type==4?1u:14u);++draw) {
            const unsigned position=type!=4 && draw<5 ? draw+1 : 0;
            for(unsigned response=0;response<(position?3u:1u);++response) {
                auto talk=prepared;
                auto body=student;
                const auto& words=talk.vocabulary();
                const auto trace=talk_sweep::Track(talk,true);
                unsigned previous=0,last=0,answers=0,remaining=std::min(count,5u);
                bool timer=false,offered=false,confirmed=false,hidden=false,answered=false,returned=false;
                bool selection=false,roll=false,title=false,prompt=false,reaction=false,closing=false;
                Check(talk.BeginScheduledRoomEvent(0,now-720,{6,1,now,{}}),"Missing monthly ranking");
                for(unsigned frame=0;frame<18000 && !returned;++frame) {
                    if(auto bound=talk.random_requested()) {
                        const auto pc=talk_sweep::Observe(talk).resume;
                        unsigned pick=0;
                        if(pc==0x62d31) pick=1; // Accept a scheduled ranking.
                        if(pc==0x62d76) {
                            Check(*bound==5 && !selection,"Unexpected ranking type draw");
                            selection=true;
                            pick=type;
                        }
                        if(pc==0x62811) {
                            Check(*bound==14 && !roll && type!=4,"Unexpected player position draw");
                            roll=true;
                            pick=draw;
                        }
                        if(pc==0x6284d || pc==0x6287f) {
                            Check(*bound==3 && pc==(profile?0x6284du:0x6287fu),"Wrong profile question");
                            pick=response;
                        }
                        Check(pick<*bound,"Invalid ranking draw");
                        talk.SupplyRandom(pick);
                    }
                    if(auto wait=talk.TakeScheduledActivityDeadline()) {
                        Check(!timer && *wait==now+15,"Wrong ranking timer");
                        timer=true;
                    }
                    bool confirm=false;
                    if(auto visible=talk.TakeScheduledNavigation()) {
                        Check(timer && !hidden && *visible!=offered,"Ranking navigation out of order");
                        if(*visible) offered=confirm=true;
                        else hidden=true;
                    }
                    if(auto cmd=talk.TakeScheduledActorCommand(0))
                        Check(body.Request(*cmd),"Missing ranking action");
                    Check(!talk.TakeScheduledActorCommand(1) && !talk.word_entry_requested(),"Unexpected ranking input");
                    unsigned button=confirm?0x2000:0;
                    if(!talk.answer_visible()) answered=false;
                    const auto option=answers ? response : 0u;
                    if(talk.answer_interactive() && !answered && !previous) {
                        Check(answers<2 && (!answers || prompt) &&
                              talk.answer_options().size()==(answers?3u:2u),"Wrong ranking choices");
                        if(talk.answer_cursor()==option) {
                            button=0x2000;
                            answered=true;
                            ++answers;
                        } else button=0x40;
                    }
                    if(!body.Advance()) throw std::runtime_error(body.error());
                    talk.Step(button,true,body.command_ready(),&font,false,confirm);
                    if(!talk.error().empty()) throw std::runtime_error(talk.error());
                    if(auto site=talk.ordinary_frontier()) throw std::runtime_error("Ranking stopped at "+std::to_string(*site));
                    if(button==0x2000 && !confirm) Check(talk.last_answer()==int(option+1),"Ignored ranking answer");
                    previous=button;
                    confirmed|=confirm;
                    // The loop uses the same instruction for ranks five to two.
                    if(!talk.message_revealed()) last=0;
                    if(talk.message_revealed() && !talk.text().empty() && last!=talk.message_pc()) {
                        last=talk.message_pc();
                        const auto text=talk.text();
                        if(last==0x62ec8 || last==0x62f3a) {
                            Check(remaining && (last==0x62f3a)==(remaining==1),"Wrong ranking order");
                            if(remaining>1) Check(text.find(std::to_string(remaining))!=text.npos,"Wrong displayed place");
                            const auto& items=talk.message_word_operands();
                            if(remaining==position) {
                                Check(text.find("Nana")!=text.npos && items.empty(),"Missing player at drawn place");
                            } else {
                                const int row=162+int(remaining);
                                Check(items.size()==1 && items.front().row==row && items.front().field==13 &&
                                      text.find(words.FieldText(row,13))!=text.npos,"Wrong learned name in ranking");
                            }
                            --remaining;
                        }
                        if(last==headlines[type]) title=count && !remaining;
                        if(last==0x62e51) closing=!count && !title;
                        if(last==0x628cd) prompt=title && position && text.find(std::to_string(position))!=text.npos;
                        if(last==replies[response]) reaction=prompt && answers==2;
                        if(last==0x62f8b) closing=title && reaction==bool(position);
                    }
                    if(auto result=talk.TakeScheduledReturn()) {
                        Check(*result && !talk.scheduled_room_event_active(),"Ranking did not release its owner");
                        returned=true;
                    }
                }
                Check(timer && confirmed && hidden && returned && selection && roll==(type!=4 && count>0) &&
                      closing && prompt==bool(position) && answers==1+unsigned(bool(position)),"Incomplete ranking");
                for(unsigned i=0;i<count;++i)
                    Check(words.FieldInt(163+i,4)==int(i<5) && !(words.FieldInt(163+i,11)&2),
                          "Ranking changed the reserve name or left a temporary mark");
                RecordProgram(seen,*trace);
                ++runs;
                questions+=answers;
                if(position) {
                    ++listed;
                    branches|=1u<<((position-1)*3+response);
                }
            }
        }
    }
    Check(lessons==40 && runs==102 && listed==60 && questions==162 && branches==0x7fff,"Ranking coverage");
    std::cout<<"Monthly ranking profile "<<profile<<" lessons "<<lessons<<" runs "<<runs
             <<" player "<<listed<<" answers "<<questions<<" places "<<branches<<" returned "<<runs<<std::endl;
}
