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

// The action has to be familiar and carry the second positive trait.
// Kaeru uses a fallback for the person, even with an unrelated name.
void KaeruHome(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
               const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers action{5,0,0,0,0,0};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,6,&action);
    RepeatForTraits(state->talk,state->body,font,4,1,1,TraitPolicy::roles,"Family traits");
    Check(state->talk.vocabulary().MatchesPredicate(163,0x5d3e),"No suitable activity for Kaeru");
    unsigned named=0,plain=0;
    for(unsigned relation:{0u,1u,2u,3u}) {
        auto after=std::make_unique<ReturnedVisit>(*state);
        const Answers path{1,0,relation,0,0,0};
        capacity_test::Lesson(after->talk,after->body,font,1,164,false,2,&path);
        after->talk.vocabulary().BeginConversation();
        const auto& words=after->talk.vocabulary();
        const bool found=relation<=1;
        Check(words.MatchesPredicate(164,0x5d5c)==found,"Wrong person matched Kaeru's question");
        TopicProbe visit;
        CheckProfileTopic(after->talk,after->body,font,4,270,0x31fe8,{},visit,{},seen);
        const auto& insertions=visit.operands.at(0x3212a);
        Check(insertions.size()==(found?2u:1u) && insertions.back().local==1 &&
              insertions.back().row==163 && insertions.back().field==1 &&
              visit.messages.count(0x32151),"Wrong learned activity at home");
        visit.Expect(0x3212a,std::string(words.FieldText(163,1)));
        if(found) {
            Check(insertions.front().row==164 && insertions.front().local==3,"Missing the family name");
            visit.Expect(0x3212a,std::string(words.FieldText(164,insertions.front().field)));
            ++named;
        } else {
            visit.Expect(0x3212a,talk_sweep::ReadSpeech(after->talk).pool.at(0xc986));
            ++plain;
        }
    }
    std::cout<<"Kaeru family named "<<named<<" fallback "<<plain<<'\n';
}
} // namespace known_word
