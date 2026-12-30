// Once all 19 eligible traits have answers, a new lesson draws from 22
// positions. Three redirect to an eligible question in the other group.
void CheckRepeatedTrait(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned species,
                        const gameplay::RoomScriptVisits& visits) {
    unsigned replies=0,returns=0;
    for(unsigned disliked:{0u,1u}) for(bool initial:{false,true}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const Answers path{16u,0u,disliked?4u:0u};
        const auto count=capacity_test::Lesson(state->talk,state->body,font,0,163,false,17,&path,"\x82\xc8");
        const auto& words=state->talk.vocabulary();
        // The single-kana lesson has no extra spelling questions.
        Check(count==3 && words.FieldInt(163,7)==65536,"Missing trait lesson category");
        Check((words.FieldInt(163,12)&0x1e)==(disliked?16:4),"Wrong preference for the repeated lesson");
        RepeatForTraits(state->talk,state->body,font,species,1,1,
                        initial?TraitPolicy::general:TraitPolicy::negative);
        const int known=0x3fffff^(disliked?0x07:0x38);
        Check(words.FieldInt(163,15)==known && words.FieldInt(163,14)==(initial?known:0),
              "Incomplete set of answered traits");
        for(unsigned draw=0;draw<22;++draw) {
            for(auto choice:{AnotherWord::agree,AnotherWord::disagree,
                             AnotherWord::explain_yes,AnotherWord::explain_no}) {
                // On an exhausted Robo lesson, draw 3 redirects to trait 0.
                // Let the first ASK expire before actually accepting it.
                const bool retry=species==1 && !disliked && !initial && draw==3 && choice==AnotherWord::agree;
                const auto begin=visits.program.size();
                replies+=RepeatLesson(state->talk,state->body,font,species,choice,draw,nullptr,nullptr,retry);
                if(retry) {
                    using Outcome=gameplay::RoomScriptVisits::Outcome;
                    std::vector<unsigned> calls,arms;
                    for(auto i=begin;i<visits.program.size();++i) {
                        const auto& step=visits.program[i];
                        if(step.site==0xb814 || step.site==0xb7af || step.site==0xb73c) {
                            Check(step.outcome==Outcome::no_target_frame,"Unexpected trait script frame");
                            calls.push_back(step.site);
                        }
                        if(step.site==0xb726) arms.push_back(step.arm);
                    }
                    Check(calls==std::vector<unsigned>{0xb814,0xb7af,0xb73c} &&
                          arms==std::vector<unsigned>{3,1},"Timeout rerolled the trait or lost the retry");
                }
                ++returns;
            }
        }
    }
    Check(replies==528 && returns==352,"Missing repeated answers");
    std::cout<<"Repeated traits actor "<<species<<" pools 2 initial 2 draws 88 answers "<<replies
             <<" returned "<<returns<<std::endl;
}
