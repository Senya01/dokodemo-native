// Play the next invitation in the same vocabulary. An empty editor in
// the exhaustive cold runs cannot exercise the new move or the retry.
static void CheckBattleMoves(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                             const recovered::PackageView& font,unsigned noon,std::vector<unsigned short>& seen) {
    struct Move { const char* text; const char* reading; };
    const Move moves[]={{"\x83\x4a\x83\x5e\x83\x69","\x82\xa9\x82\xbd\x82\xc8"},
                        {"\x83\x6e\x83\x69","\x82\xcd\x82\xc8"}};
    for(unsigned policy:{1u,2u}) {
        auto body=actor;
        auto talk=base;
        const bool win=policy==1;
        for(unsigned pass=0;pass<2;++pass) {
            const unsigned now=noon+30*pass;
            talk.SetCalendarMinute(now);
            const auto trace=talk_sweep::Track(talk,true);
            const auto& words=talk.vocabulary();
            const auto row=163u+pass;
            bool timer=false,offered=false,confirmed=false,hidden=false,answered=false,returned=false;
            bool named=false,ending=false,duplicate=false,alternate=false;
            unsigned previous=0,last=0,editors=0,answers=0,reused=0;
            Check(talk.BeginScheduledRoomEvent(0,noon-720,{1+pass,1,noon,{}}),"Missing battle invitation");
            for(unsigned frame=0;frame<22000 && !returned;++frame) {
                if(auto bound=talk.random_requested()) {
                    Check(*bound>0,"Invalid battle draw");
                    // Change the guard reaction independently of the hit roll.
                    if(talk_sweep::Observe(talk).resume==0x6682c) {
                        Check(win && *bound==2,"Unexpected defensive reaction");
                        talk.SupplyRandom(1-pass);
                    } else talk.SupplyRandom(policy%*bound);
                }
                if(auto wait=talk.TakeScheduledActivityDeadline()) {
                    Check(!timer && *wait==now+15+policy,"Wrong battle timer");
                    timer=true;
                }
                bool confirm=false;
                if(auto visible=talk.TakeScheduledNavigation()) {
                    Check(timer && !hidden && *visible!=offered,"Battle invitation order");
                    if(*visible) offered=confirm=true;
                    else hidden=true;
                }
                if(auto cmd=talk.TakeScheduledActorCommand(0))
                    Check(body.Request(*cmd),"Missing battle action");
                Check(!talk.TakeScheduledActorCommand(1),"Unexpected opponent");
                if(talk.word_entry_requested()) {
                    Check(editors<=pass && (editors==0 || duplicate),"Unexpected move editor");
                    const auto& entry=moves[editors++];
                    talk.FinishWordEntry(entry.text,entry.reading);
                }
                unsigned button=confirm?0x2000:0;
                if(!talk.answer_visible()) answered=false;
                if(talk.answer_interactive() && !answered && !previous) {
                    Check(talk.answer_cursor()==0,"Wrong initial battle choice");
                    button=0x2000;
                    answered=true;
                    ++answers;
                }
                if(!body.Advance()) throw std::runtime_error(body.error());
                talk.Step(button,true,body.command_ready(),&font,false,confirm);
                if(!talk.error().empty()) throw std::runtime_error(talk.error());
                if(auto site=talk.ordinary_frontier()) throw std::runtime_error("Battle stopped at "+std::to_string(*site));
                if(button && !confirm) Check(talk.last_answer()==1,"Battle answer ignored");
                previous=button;
                confirmed|=confirm;
                if(talk.message_revealed() && !talk.text().empty() && last!=talk.message_pc()) {
                    last=talk.message_pc();
                    const auto shows=[&](unsigned i) {
                        const auto& items=talk.message_word_operands();
                        return items.size()==1 && items.front().row==163+static_cast<int>(i) &&
                               items.front().field==1 && talk.text().find(moves[i].text)!=std::string_view::npos;
                    };
                    if(!editors && (last==0x66785 || last==0x6673f || last==0x668d9) && shows(0)) ++reused;
                    if(last==0x3efd) duplicate=pass && editors==1 && shows(0);
                    if(last==0x66c2f) named=editors==pass+1 && shows(pass);
                    if(last==0x66c60 || last==0x66c90)
                        ending=named && last==(win?0x66c60u:0x66c90u) && (!win || shows(pass));
                }
                if(auto result=talk.TakeScheduledReturn()) {
                    Check(*result && !talk.scheduled_room_event_active(),"Battle did not release its owner");
                    returned=true;
                }
            }
            for(const auto& step:trace->program) if(step.site==0x66830) {
                using Outcome=gameplay::RoomScriptVisits::Outcome;
                Check(win && step.outcome==(pass?Outcome::jump:Outcome::fallthrough),"Wrong guard branch");
                alternate=true;
            }
            Check(timer && confirmed && hidden && returned && ending && alternate==win && duplicate==bool(pass),
                  "Incomplete battle result");
            Check(reused==pass*(win?5u:3u) && answers==(win?12u:14u)+pass,"Wrong return match");
            for(unsigned i=0;i<=pass;++i) {
                Check(words.FieldText(163+i,1)==moves[i].text && words.FieldText(163+i,2)==moves[i].reading &&
                      words.FieldInt(163+i,7)==32 && words.FieldInt(163+i,8)==112 &&
                      words.FieldInt(163+i,4)==(i==pass?0:5) && !(words.FieldInt(163+i,11)&2),
                      "Move registration or use count changed");
            }
            RecordProgram(seen,*trace);
            std::cout<<"Battle "<<(win?"win":"loss")<<" match "<<pass+1<<" answers "<<answers
                     <<" editors "<<editors<<" repeated "<<duplicate<<" row "<<row<<" reused "<<reused
                     <<" guard "<<(win?pass+1:0)<<" returned "<<returned<<std::endl;
        }
    }
}
