// Direct questions with player-dependent prompts. Require each requested
// draw, the corresponding arm and the controller answers on the same visit.
void CheckProfileTopic(gameplay::RoomTalkState talk,const gameplay::ColdRoomActor& body,
                      const recovered::PackageView& font,unsigned actor,unsigned rank,unsigned topic,
                      const Answers& answers,TopicProbe& probe,
                      const std::map<unsigned,unsigned>& arms,ObservedProgram& seen) {
    const auto trace=talk_sweep::Track(talk,true);
    Counts totals;
    Paths path{Draws::zero,false,false};
    auto reference=talk.fallback_list();
    const auto count=reference.CandidateCount();
    Check(rank<count && reference.Consume(rank)==topic,"Wrong profile question rank");
    RunPath(std::move(talk),body,font,actor,count,rank,topic,path,answers,totals,nullptr,nullptr,&probe);
    Check(totals.direct==1 && totals.accepted==answers.size(),"Profile question did not return");
    for(const auto& item:probe.draws)
        Check(item.second.used==1,"Missed a profile question draw");
    for(const auto& target:arms) {
        unsigned visits=0;
        for(const auto& dispatch:trace->program) if(dispatch.site==target.first) {
            Check(dispatch.opcode==0x13 && dispatch.arm==target.second,"Wrong profile switch arm");
            ++visits;
        }
        Check(visits==1,"Unexpected switch visit count");
    }
    RecordProgram(seen,*trace);
}

void CheckSeasonQuestion(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& body,
                         const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    constexpr unsigned topic=0x21e66;
    constexpr unsigned sites[]{0x21ec4,0x21f67,0x2200c};
    constexpr unsigned phrases[][5]{
        {0x21ecf,0x21eec,0x21f09,0x21f20,0x21f39},
        {0x21f72,0x21f8d,0x21fa6,0x21fc3,0x21fdc},
        {0x22017,0x22036,0x22055,0x2206c}
    };
    const unsigned group=month<=2 || month>=9 ? 0 : month<=5 ? 1 : 2;
    const unsigned limit=group==2 ? 4 : 5;
    std::set<std::string> displayed;
    unsigned returned=0;
    for(unsigned pick=0;pick<limit;++pick) {
        const auto phrase=talk_sweep::Literal(talk,topic,phrases[group][pick]);
        for(unsigned answer:{0u,1u}) {
            TopicProbe probe;
            probe.draws[sites[group]-1]={limit,pick};
            CheckProfileTopic(talk,body,font,2,384,topic,{answer},probe,{{sites[group],pick+1}},seen);
            probe.Expect(0x220ae,phrase);
            Check(probe.messages.count(0x22149)==1,"Missing last seasonal line");
            displayed.insert(phrase);
            ++returned;
        }
    }
    Check(displayed.size()==limit,"Repeated seasonal phrase");
    std::cout<<"Season month "<<month<<" phrases "<<displayed.size()<<" answers "<<returned
             <<" returned "<<returned<<'\n';
}
