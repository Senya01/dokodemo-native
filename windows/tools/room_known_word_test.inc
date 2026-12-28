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

// The same question addresses a school, a company and two other
// groups. The final description comes from the actual lesson subtype.
void ToroBonus(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
               const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned phrases[]{0x82cd,0x7753,0xea12,0xea12};
    unsigned shown=0;
    for(unsigned group=0;group<4;++group) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        const Answers path{6,1,group,0,0};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,7,&path);
        const auto& words=state->talk.vocabulary();
        constexpr int types[]{20480,12288,36864,69632};
        Check(words.FieldInt(163,7)==64 && words.FieldInt(163,8)==types[group] &&
              words.MatchesPredicate(163,0x97ad),"Missing organization in the bonus question");
        for(unsigned answer:{0u,1u}) {
            TopicProbe visit;
            CheckProfileTopic(state->talk,state->body,font,0,367,0x576d0,{answer},visit,{},seen);
            const auto word=std::string(words.FieldText(163,1));
            visit.Expect(0x57753,word);
            Check(visit.messages.count(0x577c3)==1-answer && visit.messages.count(0x57849)==answer,
                  "Wrong bonus reply");
            if(answer) {
                visit.Expect(0x57849,word);
                visit.Expect(0x57849,talk_sweep::ReadSpeech(state->talk).pool.at(phrases[group]));
                const auto& use=visit.operands.at(0x57849);
                Check(!use.empty() && use.front().local==1 && use.front().row==163 && use.front().field==1,
                      "Wrong organization in the bonus reply");
            }
            ++shown;
        }
    }
    std::cout<<"Toro bonus groups 4 returned "<<shown<<'\n';
}

// Usagi switches from a generic description to a pronoun. A matching
// name must be preserved through the second mention instead.
void UsagiParty(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                const recovered::PackageView& font,ObservedProgram& seen) {
    unsigned named=0,plain=0;
    for(unsigned type:{0u,1u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        const Answers path{1,0,2,type,0,0};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,2,&path);
        const auto& words=state->talk.vocabulary();
        Check(words.FieldInt(163,7)==4 && words.FieldInt(163,8)==18 && words.FieldInt(163,9)==(type?262:265) &&
              words.MatchesPredicate(163,0x77fd,0)==(type==1),"Wrong name for the party conversation");
        for(unsigned answer:{0u,1u}) {
            TopicProbe test;
            CheckProfileTopic(state->talk,state->body,font,2,76,0x46b94,{answer},test,{},seen);
            if(type) {
                for(unsigned line:{0x46c22u,0x46d0cu}) {
                    const auto& use=test.operands.at(line);
                    Check(use.size()==1 && use[0].local==0 && use[0].row==163,"Usagi lost the name");
                    test.Expect(line,std::string(words.FieldText(163,use[0].field)));
                }
                ++named;
            } else {
                test.Expect(0x46c22,talk_sweep::ReadSpeech(state->talk).pool.at(0x932a));
                test.Expect(0x46d0c,"\x83\x41\x83\x43\x83\x63");
                ++plain;
            }
        }
    }
    std::cout<<"Usagi party named "<<named<<" fallback "<<plain<<'\n';
}
} // namespace known_word
