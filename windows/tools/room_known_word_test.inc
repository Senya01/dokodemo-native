// The question about a partner asks for an introduction only while
// there is no qualifying name. Start each comparison in the same room.
namespace known_word {
void InuPartner(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                const recovered::PackageView& font,ObservedProgram& seen) {
    unsigned asked=0,skipped=0;
    constexpr int details[]{6,14,18,34,3,3};
    for(unsigned relation=0;relation<6;++relation) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        const Answers path{1,0,relation,0,0,0};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,2,&path);
        const auto& words=state->talk.vocabulary();
        const bool known=relation==1 || relation==3;
        Check(words.FieldInt(163,7)==4 && words.FieldInt(163,8)==details[relation] &&
              words.MatchesPredicate(163,0x5d23,0)==(relation==3) &&
              words.MatchesPredicate(163,0x5d23,1)==(relation==1),"Incorrect relationship after a name lesson");
        TopicProbe test;
        timed_question::Visit(state->talk,state->body,font,3,261,0x3244e,known,
                              known?Answers{}:Answers{1},test,seen);
        Check(test.messages.count(0x324be)==unsigned(!known) && test.messages.count(0x32701)==unsigned(!known),
              "Inu asked for a name despite a matching relationship");
        if(known) ++skipped;
        else ++asked;
    }
    std::cout<<"Inu partner names asked "<<asked<<" retried "<<skipped<<'\n';
}
} // namespace known_word
