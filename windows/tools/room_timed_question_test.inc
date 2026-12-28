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
