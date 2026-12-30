// Some subjects reject a perfectly valid clock value and ask the selector
// to draw again. Verify both procedure entries, their returns and the
// dispatcher's branch. A missing command must never count as a rejection.
namespace timed_question {
void Visit(gameplay::RoomTalkState talk,const gameplay::ColdRoomActor& body,
           const recovered::PackageView& font,unsigned actor,unsigned rank,unsigned topic,
           bool retry,const Answers& answers,TopicProbe& probe,ObservedProgram& seen) {
    auto pool=talk.fallback_list();
    const auto count=pool.CandidateCount();
    Check(pool.Consume(rank)==topic,"Wrong topic for a timed question");
    const auto trace=talk_sweep::Track(talk,true);
    Counts visits;
    Paths path{Draws::zero,false,false};
    RunPath(std::move(talk),body,font,actor,count,rank,topic,path,answers,visits,nullptr,nullptr,&probe);
    Check(visits.direct==unsigned(!retry) && visits.retried==unsigned(retry),
          "Unexpected return or retry for a timed question");
    if(!retry) Check(visits.accepted==answers.size(),"Wrong number of answers to a timed question");

    // The union cannot distinguish reversed outcomes. Bind the rating
    // comparison and the return to each individual visit before merging.
    if(actor==0 && topic==0x254d0) {
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const auto& steps=trace->program;
        unsigned guards=0,returns=0;
        for(std::size_t i=0;i<steps.size();++i) {
            const auto& op=steps[i];
            if(op.site==0x254f2) {
                Check(rank==914 && op.opcode==0x11 &&
                      op.outcome==(retry?Outcome::fallthrough:Outcome::jump) &&
                      i+1<steps.size() && steps[i+1].site==(retry?0x254f6u:0x254f9u),
                      "Wrong starting word branch or successor");
                ++guards;
            }
            if(op.site==0x254f8 || op.site==0x255ba) {
                Check(guards==1 && op.opcode==0x31 && op.site==(retry?0x254f8u:0x255bau) &&
                      i>=2 && steps[i-2].opcode==(retry?0x86:0x87) && steps[i-1].opcode==0x70,
                      "Wrong starting word return");
                ++returns;
            }
        }
        Check(guards==1 && returns==1,"Missing or repeated starting word decision");
    }

    std::vector<roster_sweep::RosterPick> picks;
    constexpr unsigned draws[]{0x2677,0x2678,0x268d,0x268d,0x268d};
    for(std::size_t i=0;i<trace->program.size();++i) {
        const auto& op=trace->program[i];
        if(op.site==draws[actor] && op.opcode==0xf6)
            picks.push_back({i,picks.empty()?topic:pool.Consume(0)});
    }
    roster_sweep::DispatchCheck control;
    control.Verify(actor,*trace,picks,std::nullopt);
    Check(control.accepted==1 && control.declined==unsigned(retry) &&
          control.reselected==unsigned(retry),"Lost the subject drawn after a timed rejection");
    RecordProgram(seen,*trace);
}

// The age helper reads the player, not the age of a visitor. Only
// after the twentieth year does the recipe topic reach either question.
template<class Initialize>
void Recipe(gameplay::AcceptedProfile& profile,const Initialize& initialize,
            const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    unsigned skipped=0,shown=0;
    for(int delta:{1,0}) {
        profile=gameplay::AdoptProfile(0,prior.nickname,prior.player,1,2005,11,19+delta,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        for(unsigned answer=0;answer<(delta?1u:4u);++answer) {
            TopicProbe probe;
            Visit(state->talk,state->body,font,0,223,0x637e2,delta!=0,
                  delta?Answers{}:Answers{answer/2,answer%2},probe,seen);
            if(delta) {
                Check(!probe.messages.count(0x6383a),"Early recipe");
                ++skipped;
            } else {
                Check(probe.messages.count(0x6383a) && probe.messages.count(0x63897)==unsigned(answer<2) &&
                      probe.messages.count(0x638b4)==unsigned(answer>=2) && probe.messages.count(0x63975) &&
                      probe.options.size()==2 && probe.options.front().size()==2 &&
                      probe.options.back().size()==2,"Wrong recipe question or reply");
                ++shown;
            }
        }
    }
    std::cout<<"Recipe age 20 retried "<<skipped<<" age 21 returned "<<shown<<'\n';
}

// Toro missed a two-hour show. The script subtracts another zero to
// two hours, so a late show can belong to the preceding evening.
void Television(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers path{2,0,0,0,0};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,3,&path);
    const auto& words=state->talk.vocabulary();
    Check(words.MatchesPredicate(163,0xc66a),"Missing a person for the television show");
    unsigned shown=0,yesterday=0;
    for(unsigned hour=0;hour<24;++hour) {
        const unsigned minute=hour%2?59:0;
        state->talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({
            2026,11,19,int(hour),int(minute)})));
        const auto label="\x16"+std::to_string(hour)+"\x16\x8e\x9e\x16"+std::to_string(minute)+"\x16\x95\xaa";
        for(unsigned draw=0;draw<3;++draw) for(unsigned time:{0u,1u}) for(unsigned reply:{0u,1u}) {
            TopicProbe test;
            test.draws[0x76239]={3,draw};
            CheckProfileTopic(state->talk,state->body,font,0,18,0x76199,{time,reply},test,{},seen);
            Check(test.options.front().at(1).find(label)==0,"Wrong clock reading in the show prompt");
            const auto prior=std::to_string((hour+24-draw-2)%24)+"\x8e\x9e";
            Check(test.messages.at(0x762ef).find(prior)==0,"Wrong start time for the missed show");
            test.Expect(0x7627d,std::to_string(hour)+"\x8e\x9e "+std::to_string(minute)+"\x95\xaa");
            bool named=false;
            for(const auto& part:test.operands.at(0x76306)) if(part.local==1 && part.row==163) {
                test.Expect(0x76306,std::string(words.FieldText(part.row,part.field)));
                named=true;
            }
            Check(named && test.messages.count(0x7636d),"Missing the learned name or the end of the show");
            ++shown;
            yesterday+=unsigned(hour<draw+2);
        }
    }
    std::cout<<"Missed show returned "<<shown<<" yesterday "<<yesterday<<'\n';
}

// Toro skips this idea entirely in the last hour. Earlier in the day
// the estimate is derived from the hour, independently of the minute.
void TimeLeft(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
              const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers path{5,1,0,0,0,0};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,6,&path);
    RepeatForTraits(state->talk,state->body,font,0,1,1,TraitPolicy::roles,"Habit traits");
    state->talk.SetRoomDay(2);
    const auto& words=state->talk.vocabulary();
    Check(words.MatchesPredicate(163,0xc798),"Missing the learned activity for the hourly plan");
    unsigned shown=0,skipped=0;
    for(unsigned hour=0;hour<24;++hour) {
        const auto skip=hour==23;
        state->talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({
            2026,11,20,int(hour),hour%2?59:0})));
        for(unsigned answer=0;answer<(skip?1u:2u);++answer) {
            TopicProbe probe;
            Visit(state->talk,state->body,font,0,9,0x77102,skip,
                  skip?Answers{}:Answers{answer,0,0},probe,seen);
            if(skip) {
                Check(!probe.messages.count(0x77246),"Last hour still made a plan");
                ++skipped;
            } else {
                const auto& fields=probe.operands.at(0x77246);
                Check(!fields.empty() && fields.back().local==4 && fields.back().row==163 &&
                      fields.back().field==1,"Hourly plan did not use the learned activity");
                probe.Expect(0x77246,std::string(words.FieldText(163,1)));
                probe.Expect(0x77246," "+std::to_string(24-hour)+"\x89\xf1");
                ++shown;
            }
        }
    }
    std::cout<<"Hourly plan learned 163 returned "<<shown<<" retried "<<skipped<<'\n';
}

// Ranks 846 and 847 count calendar days since adoption. The two
// alternatives to the final question remain distinct on and after day 3.
void Anniversary(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                 const recovered::PackageView& font,ObservedProgram& seen) {
    const auto midnight=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,0,0}));
    unsigned skipped=0,shown=0;
    for(unsigned rank:{846u,847u}) for(unsigned minute:{2879u,2880u,4319u,4320u}) {
        auto talk=original;
        const unsigned day=minute/1440+1;
        talk.SetRoomDay(day);
        talk.SetCalendarMinute(midnight+minute);
        const bool early=day<3;
        const auto text=rank==846?0x2c26bu:0x2c069u;
        const auto yes=rank==846?0x2c346u:0x2c0f9u;
        const auto no=rank==846?0x2c36du:0x2c16fu;
        for(unsigned answer=0;answer<(early?1u:2u);++answer) {
            TopicProbe probe;
            Visit(talk,actor,font,0,rank,rank==846?0x2c1f8:0x2c00b,early,
                  early?Answers{}:Answers{0,answer},probe,seen);
            if(early) {
                Check(!probe.messages.count(text),"Early anniversary");
                ++skipped;
            } else {
                probe.Expect(text," "+std::to_string(day)+"\x93\xfa");
                Check(probe.messages.count(yes)==unsigned(!answer) && probe.messages.count(no)==answer,
                      "Wrong reply to an elapsed-day question");
                ++shown;
            }
        }
    }
    std::cout<<"Time together topics 2 returned "<<shown<<" retried "<<skipped<<'\n';
}

template<class Initialize>
void Snack(gameplay::AcceptedProfile& profile,const Initialize& initialize,const recovered::PackageView& font,
           unsigned actor,ObservedProgram& seen) {
    const auto prior=profile.adopted_at;
    profile.adopted_at={0,0,0,0,19,11,2026};
    const bool toro=actor==0;
    const auto line=toro?0x76a5au:0x598d4u;
    const auto last=toro?0x76ac9u:0x59949u;
    unsigned skipped=0,asked=0;
    for(unsigned hour=0;hour<24;++hour) {
        auto room=std::make_unique<ReturnedVisit>();
        initialize(room->talk,room->body,2,int(hour));
        const auto skip=hour==3 || hour==15;
        for(unsigned answer=0;answer<(skip?1u:4u);++answer) {
            TopicProbe probe;
            Visit(room->talk,room->body,font,actor,toro?13u:1u,toro?0x76a07:0x59881,skip,
                  skip?Answers{}:Answers{answer/2,answer%2},probe,seen);
            if(skip) {
                Check(!probe.messages.count(line) && !probe.messages.count(last),
                      "A snack question was asked during snack time");
                ++skipped;
            } else {
                const auto now=std::to_string(hour)+"\x8e\x9e";
                Check(probe.options.size()==2 && probe.options.at(0).size()==2 &&
                      probe.options.at(1).size()==2,"Wrong number of time and snack choices");
                probe.Expect(line,now);
                probe.Expect(last,now);
                ++asked;
            }
        }
    }
    profile.adopted_at=prior;
    std::cout<<"Snack actor "<<actor<<" hours 24 answered "<<asked<<" retried "<<skipped<<'\n';
}
} // namespace timed_question
