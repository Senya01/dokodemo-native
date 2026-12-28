// Check the actual branch and the next dispatched instruction. The text
// may be the same on both sides, or assembled later from an earlier choice.
namespace player_forms {
struct Form {
    unsigned rank,topic,gate,jump,mask;
    Answers lesson,replies;
};

std::vector<Form> Questions(unsigned actor,unsigned gender) {
    switch(actor) {
    case 0: return {
        {1044,0x15aa9,0x15abe,0x15ae6,2,{},{}},
        {968,0x1f69f,0x1f8dd,0x1f8ed,1,{0,0,6,0,0,0},{}},
        {378,0x562a6,0x56318,0x56328,1,{1,0,2,gender-1,0,0},{}},
        {262,0x5ff45,0x6008b,0x6009b,2,{},{}},
        {222,0x63999,0x63a16,0x63a26,2,{},{}},
    };
    default: return {};
    }
}

void RequireBranch(const gameplay::RoomScriptVisits& trace,unsigned gate,unsigned jump,bool matched) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    const auto& code=trace.program;
    const auto step=std::find_if(code.begin(),code.end(),[&](const auto& k){return k.site==gate;});
    Check(step!=code.end() && code.end()-step>=2 && step->opcode==0x11 &&
          step->outcome==(matched?Outcome::fallthrough:Outcome::jump) &&
          step[1].site==(matched?gate+4:jump) &&
          std::none_of(step+1,code.end(),[&](const auto& k){return k.site==gate;}),
          "Unexpected person or player branch");
}

template<class Initialize>
void Verify(gameplay::AcceptedProfile& profile,const Initialize& initialize,
            const recovered::PackageView& font,unsigned actor,ObservedProgram& seen) {
    const auto prior=profile;
    for(unsigned gender:{1u,2u}) {
        const auto questions=Questions(actor,gender);
        if(questions.empty()) continue;
        profile=gameplay::AdoptProfile(actor,prior.nickname,prior.player,gender,1982,11,7,1,
                                       prior.phone,prior.adopted_at);
        auto base=std::make_unique<ReturnedVisit>();
        initialize(base->talk,base->body,2,12);
        profile=prior;
        Check(base->talk.vocabulary().FieldInt(600,9)==int(gender),"Wrong player for question");
        for(const auto& item:questions) {
            auto state=std::make_unique<ReturnedVisit>(*base);
            if(!item.lesson.empty())
                capacity_test::Lesson(state->talk,state->body,font,0,163,false,
                                      item.lesson.front()+1,&item.lesson);
            if(item.topic==0x1f69f) {
                Paths pre{Draws::zero,false,false};
                Counts out;
                RunPath(state->talk,state->body,font,actor,state->talk.fallback_list().CandidateCount(),
                        item.rank,item.topic,pre,{0},out,nullptr,state.get());
                unsigned draws=0;
                WaitForRepeat(state,font,actor,item.topic,draws);
                Check(out.direct==1 && draws==100 && TopicRead(state->talk,88),
                      "Missing reply from the earlier Toro conversation");
            }
            const auto& words=state->talk.vocabulary();
            if(item.topic==0x562a6)
                Check((words.FieldInt(163,9)&7)==int(4|gender),"Missing same-gender friend");
            const auto rank=PlaceRank(state->talk,item.topic);
            const auto count=state->talk.fallback_list().CandidateCount();
            const auto trace=talk_sweep::Track(state->talk,true);
            Paths path{Draws::zero,false,false};
            TopicProbe test;
            Counts totals;
            RunPath(state->talk,state->body,font,actor,count,rank,item.topic,path,
                    item.replies,totals,nullptr,nullptr,&test);
            Check(totals.direct==1 && !test.messages.empty(),"Missing direct response");
            RequireBranch(*trace,item.gate,item.jump,gender==item.mask);
            RecordProgram(seen,*trace);
        }
        std::cout<<"Player forms actor "<<actor<<" gender "<<gender<<" returned "<<questions.size()<<'\n';
    }
}
} // namespace player_forms
