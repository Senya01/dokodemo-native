// Once all 19 eligible traits have answers, a new lesson draws from 22
// positions. Three redirect to an eligible question in the other group.
void CheckRepeatedTrait(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned species) {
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
                replies+=RepeatLesson(state->talk,state->body,font,species,choice,draw);
                ++returns;
            }
        }
    }
    Check(replies==528 && returns==352,"Missing repeated answers");
    std::cout<<"Repeated traits actor "<<species<<" pools 2 initial 2 draws 88 answers "<<replies
             <<" returned "<<returns<<std::endl;
}
