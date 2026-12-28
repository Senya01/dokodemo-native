// The first comparison uses the exact katakana spelling. Its retry
// excludes both spellings and can fall back to the built-in activity.
void CheckRoboPuzzle(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    const auto& katakana=pool.at(0xcbce);
    const auto& hiragana=pool.at(0xcbe6);
    const auto& fallback=pool.at(0xcbd5);
    Check(katakana!=hiragana && fallback!=hiragana && fallback!=katakana,"Ambiguous puzzle forms");
    for(unsigned mode=0;mode<4;++mode) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto intro=talk_sweep::Track(state->talk,true);
        const auto& words=state->talk.vocabulary();
        unsigned taught=capacity_test::Lesson(state->talk,state->body,font,0,163,false,6,nullptr,
                                             mode==3?hiragana:katakana);
        const bool pair=mode==1 || mode==2;
        if(pair) taught+=capacity_test::Lesson(state->talk,state->body,font,1,164,false,6,nullptr,
                                               mode==1?hiragana:capacity_test::Word(1));
        RepeatForTraits(state->talk,state->body,font,1,1+pair,1);
        Check(words.MatchesPredicate(163,0x7e94) && (!pair || words.MatchesPredicate(164,0x7ea9)),
              "Missing Robo puzzle activity");
        const int row=mode==3?163:mode==2?164:-1;
        const auto activity=row<0?fallback:std::string(words.FieldText(row,1));
        for(unsigned answer=0;answer<3;++answer) for(unsigned draw=0;draw<3;++draw) {
            TopicProbe visit;
            visit.draws[0x36899]={3,draw};
            CheckProfileTopic(state->talk,state->body,font,1,262,0x3665a,{answer},visit,{},seen);
            for(unsigned site:{0x3674cu,0x367c2u}) {
                visit.Expect(site,activity);
                const auto& fields=visit.operands.at(site);
                Check(row<0?fields.empty():fields.size()==1 && fields[0].row==row &&
                      fields[0].local==1 && fields[0].field==1,"Unexpected puzzle substitution");
            }
            Check(visit.options.size()==1 && visit.options[0].size()==3 &&
                  visit.messages.count(answer?0x36867:0x36833) &&
                  visit.messages.count(0x36934)==(draw==0),"Missing puzzle reply or extra line");
        }
        RecordProgram(seen,*intro);
        std::cout<<"Robo puzzle variant "<<mode<<" lesson answers "<<taught<<" row "<<row
                 <<" answers 9 extra 3 returned 9\n";
    }
}

// Match a peer, a variety show and a pastime. None of the three
// predicates can be satisfied by either of the other taught words.
void CheckRoboShow(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                   const recovered::PackageView& font,ObservedProgram& seen) {
    for(unsigned gender:{0u,1u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto trace=talk_sweep::Track(state->talk,true);
        const auto& words=state->talk.vocabulary();
        const Answers person{1,0,2,gender,2,0},show{10,1,1,0};
        unsigned questions=capacity_test::Lesson(state->talk,state->body,font,0,163,false,2,&person);
        questions+=capacity_test::Lesson(state->talk,state->body,font,1,164,false,11,&show);
        Check(words.FieldInt(163,7)==4 && words.FieldInt(163,8)==18 &&
              words.FieldInt(163,9)==(gender?70:73) && words.FieldInt(164,7)==2048 &&
              words.FieldInt(164,8)==68,"Wrong peer and show lessons");
        const auto exits=questions;
        for(unsigned n=0;n<2;++n) {
            if(n) {
                const Answers activity{5,1,2};
                questions+=capacity_test::Lesson(state->talk,state->body,font,2,165,false,6,&activity);
                Check(words.FieldInt(165,7)==16 && words.FieldInt(165,8)==34,"Wrong solo activity");
            }
            Check(words.CountMatches(0x7a33)==1 && words.MatchesPredicate(163,0x7a33) &&
                  words.CountMatches(0x7a48)==1 && words.MatchesPredicate(164,0x7a48) &&
                  (!n || words.MatchesPredicate(165,0x7a57)),"Missing Robo topic words");
            TopicProbe visit;
            CheckProfileTopic(state->talk,state->body,font,1,283,0x33733,{},visit,{},seen);
            const auto used=[&](unsigned site,int row,unsigned local,unsigned field) {
                visit.Expect(site,std::string(words.FieldText(row,field)));
                const auto& operands=visit.operands.at(site);
                Check(std::count_if(operands.begin(),operands.end(),[&](const auto& operand) {
                    return operand.row==row && operand.local==local && operand.field==field;
                })==1,"Wrong word or field in the show conversation");
            };
            used(0x3382c,163,1,13);
            used(0x33848,164,4,1);
            if(n) {
                used(0x33848,165,5,1);
                used(0x338a4,165,5,1);
            }
            else {
                Check(!words.CountMatches(0x7a57),"Expected the original activity fallback");
                const auto fallback=talk_sweep::ReadSpeech(state->talk).pool.at(0xb4b0);
                for(const unsigned site:{0x33848u,0x338a4u}) {
                    visit.Expect(site,fallback);
                    const auto& operands=visit.operands.at(site);
                    Check(std::none_of(operands.begin(),operands.end(),[](const auto& operand) {
                        return operand.local==5;
                    }),"Quoted a dictionary row for the literal activity");
                }
            }
            Check(visit.messages.count(0x95ed) && visit.messages.count(0x95fa),
                  "Missing Robo closing remarks");
        }
        RecordProgram(seen,*trace);
        std::cout<<"Robo show person "<<gender<<" answers "<<exits<<'/'<<questions
                 <<" title 164 learned 165 returned 2\n";
    }
}
