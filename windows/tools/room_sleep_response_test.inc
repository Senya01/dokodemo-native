// Exercise each 25-table choice in its actual caller. Explicit draws only
// choose an alternative at a real request. The script owns every return.
void CheckSleepResponses(const gameplay::RoomTalkState& base,gameplay::ColdRoomActor asleep,
                         const recovered::PackageView& font,unsigned actor) {
    constexpr unsigned counts[][3]{{22,20,28},{10,10,13},{58,36,50},{21,20,28},{21,20,28}};
    for (unsigned command:{144u,145u}) {
        Check(asleep.Request(command),"Missing sleep posture command");
        for (unsigned t=0;t<600 && !asleep.command_ready();++t)
            if (!asleep.Advance()) throw std::runtime_error(asleep.error());
        Check(asleep.command_ready(),"Could not prepare sleep posture");
    }
    Check(asleep.source_field50()==7,"Sleeping actor did not lie down");
    const auto now=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,21,30}));
    unsigned errors=0,completed=0,attempts=0,nested=0;
    std::set<unsigned> responses;
    const auto run=[&](unsigned group,unsigned index,unsigned policy,unsigned argument) {
        ++attempts;
        auto talk=base;
        auto body=asleep;
        const bool waking=group==0;
        const bool skip=waking && index>=counts[actor][0];
        const int mood=group==1 || (waking && policy) ? 5 : 4;
        talk.SetMood(mood);
        body.SetMood(mood);
        talk.SetCalendarMinute(now);
        unsigned previous=0,camera=0,asks=0,commands=0,draws=0;
        bool moved=false,turned=false;
        try {
            Check(talk.BeginSleepCheck(argument) && !talk.BeginSleepCheck(argument),"Lost sleep check owner");
            for (unsigned tick=0;tick<6400;++tick) {
                if (!body.Advance(now)) throw std::runtime_error(body.error());
                talk.SetOutingEnvironment(false,false,5,camera);
                talk.SetActorField50(int(body.source_field50()));
                unsigned buttons=0;
                if (talk.answer_interactive() && !previous) {
                    const bool first=asks==0 && !argument;
                    if (first) {
                        const auto& labels=talk.answer_options();
                        Check(labels.size()==2 && labels.front()!=labels.back(),"Unexpected sleep question");
                    }
                    const unsigned target=first ? unsigned(!waking) : policy;
                    if (talk.answer_cursor()==target) {
                        buttons=0x2000;
                        ++asks;
                        if (!first) ++nested;
                    } else buttons=0x40;
                }
                talk.Step(buttons,true,body.command_ready(),&font);
                previous=buttons;
                if (!talk.error().empty()) throw std::runtime_error(talk.error());
                if (auto site=talk.ordinary_frontier()) throw std::runtime_error("Missing wake call "+std::to_string(*site));
                if (auto request=talk.TakeScheduledCamera()) {
                    Check((*request==1 && !camera) || (*request==0 && camera==1 && !waking),
                          "Unexpected sleep camera transition");
                    camera=*request;
                }
                if (auto request=talk.actor_command()) {
                    Check(body.Request(*request),"Missing wake command");
                    if (!commands++) {
                        Check(waking && moved && *request==178,"Unexpected first wake action");
                        turned=true;
                    }
                }
                if (auto bound=talk.random_requested()) {
                    Check(*bound>0,"Invalid wake draw");
                    unsigned pick=policy ? *bound-1 : 0;
                    if (waking && !draws) {
                        Check(*bound==3 && turned,"Missing wake greeting decision");
                        pick=skip ? index-counts[actor][0]+1 : 0;
                    } else if (draws==unsigned(waking)) {
                        Check(!skip && *bound==counts[actor][group],"Different sleep selector");
                        pick=index;
                    }
                    talk.SupplyRandom(pick);
                    ++draws;
                }
                body.SetMood(talk.mood());
                const gameplay::RoomConversationFrame frame{body.light_on(),body.source_flag25a(),body.source_field50(),
                    body.source_field5c(),5,talk.mood(),body.started_activity(),body.command_ready()};
                if (auto* wait=talk.AdvanceWakePosture(frame)) {
                    if (wait->interrupt()) Check(body.InterruptCommand(),"Wake interrupt failed");
                    if (auto command=wait->command()) {
                        Check(waking && !moved && *command==(mood==5 ? 150u : 146u) &&
                              body.RequestConversationControl(*command),"Unexpected wake posture command");
                        moved=true;
                    }
                }
                if (const auto result=talk.TakeSleepCheckReturn()) {
                    Check(result->wake==waking && bool(result->response)!=skip && !talk.TakeSleepCheckReturn() &&
                          !talk.ordinary_active() && !talk.ordinary_source_return() && talk.finished(),
                          "Bad sleep procedure return");
                    Check(camera==unsigned(waking) && talk.mood()==(waking ? 0 : mood) && turned==waking &&
                          (argument ? !asks : asks>0),"Wrong wake result, camera or question");
                    if (result->response) responses.insert(*result->response);
                    ++completed;
                    return;
                }
            }
            throw std::runtime_error("Sleep check timed out");
        } catch (const std::exception& e) {
            if (++errors<=12) std::cerr<<"Sleep actor "<<actor<<" group "<<group<<" index "<<index
                <<" policy "<<policy<<" draws "<<draws<<" "<<e.what()<<'\n';
        }
    };
    for (unsigned group=0;group<3;++group)
        for (unsigned i=0;i<counts[actor][group]+(group ? 0u : 2u);++i)
            for (unsigned policy=0;policy<2;++policy) run(group,i,policy,0);
    run(0,counts[actor][0],0,1); // The lesson action bypasses the wake question.
    std::cout<<"Actor "<<actor<<" sleep responses "<<responses.size()<<" attempts "<<attempts
             <<" completed "<<completed<<" additional answers "<<nested<<" errors "<<errors<<std::endl;
    Check(!errors && completed==attempts && nested==(actor==0 ? 2u : 0u) &&
          responses.size()==counts[actor][0]+counts[actor][1]+counts[actor][2],
          "Incomplete sleep response tables");
}
