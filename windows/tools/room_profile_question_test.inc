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

// Both halves of these conversations dispatch through the same local.
// Observe the live second dispatch after the player's answer.
void CheckUsagiStoredDraws(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                           const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned language[]{0x1692f,0x16948,0x16961,0x16978,0x16991,0x169a8};
    constexpr unsigned thanks[]{0x16a18,0x16a2f,0x16a48,0x16a5b,0x16a76,0x16a8d};
    auto only=[](const TopicProbe& visit,const auto& sites,unsigned pick) {
        unsigned i=0;
        for(auto site:sites)
            Check(visit.messages.count(site)==unsigned(i++==pick),"Stored draw selected a different phrase");
        Check(visit.options.size()==1 && visit.options.front().size()==2,"Stored draw answer panel");
    };
    for(unsigned pick=0;pick<6;++pick) for(unsigned reply=0;reply<2;++reply) {
        TopicProbe visit;
        visit.draws[0x1691f]={6,pick};
        visit.draws.at(0x1691f).check_bound=true;
        CheckProfileTopic(base,actor,font,2,472,0x168f4,{reply},visit,
                          {{0x16924,pick+1},{0x16a10,pick+1}},seen);
        const auto label=talk_sweep::Literal(base,0x168f4,language[pick]);
        visit.Expect(0x169bb,label);
        visit.Expect(0x16abb,label);
        only(visit,thanks,pick);
        Check(visit.messages.count(0x16b7b),"Stored language draw did not finish");
        std::cout<<"Stored draw actor 2 topic 472 pick "<<pick<<" reply "<<reply
                 <<" arms "<<pick+1<<" "<<pick+1<<" rejected 1 returned 1"<<std::endl;
    }
    constexpr unsigned quality[]{0x24323,0x24342};
    constexpr unsigned response[]{0x243ca,0x243e1};
    for(unsigned prefix=0;prefix<5;++prefix) for(unsigned pick=0;pick<2;++pick)
        for(unsigned reply=0;reply<2;++reply) {
            TopicProbe visit;
            visit.draws[0x242f9]={5,prefix};
            visit.draws[0x24316]={2,pick};
            for(auto& draw:visit.draws) draw.second.check_bound=true;
            CheckProfileTopic(base,actor,font,2,372,0x242dd,{reply},visit,
                              {{0x2431b,pick+1},{0x243c2,pick+1}},seen);
            if(!prefix) visit.Expect(0x24375,talk_sweep::Literal(base,0x242dd,0x24301));
            only(visit,quality,pick);
            only(visit,response,pick);
            Check(visit.messages.count(0x2445a),"Stored quality draw did not finish");
            std::cout<<"Stored draw actor 2 topic 372 prefix "<<prefix<<" pick "<<pick<<" reply "<<reply
                     <<" arms "<<pick+1<<" "<<pick+1<<" rejected 2 returned 1"<<std::endl;
        }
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

// All three random values select a literal. The default contains a word
// lookup, but the controller cannot supply a fourth value for this draw.
void CheckKaeruCondiments(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                          const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x273d5;
    constexpr unsigned labels[]{0x2742c,0x2744b,0x27466};
    std::set<std::string> displayed;
    for(unsigned pick=0;pick<3;++pick) {
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        Counts totals;
        Paths path{Draws::zero,false,false};
        TopicProbe visit;
        visit.draws[0x27420]={3,pick};
        visit.draws.at(0x27420).check_bound=true;
        const auto count=base.fallback_list().CandidateCount();
        RunPath(std::move(talk),actor,font,4,count,355,topic,path,{},totals,nullptr,nullptr,&visit);
        unsigned switches=0,labels_seen=0;
        for(const auto& step:trace->program) {
            if(step.site==0x27421) {
                Check(step.opcode==0x13 && step.arm==1+pick,"Wrong Kaeru condiment arm");
                ++switches;
            }
            if(step.site==labels[pick] && step.opcode==0x8e) ++labels_seen;
            Check(step.site!=0x2748b,"Unreachable lookup in Kaeru condiment switch");
        }
        visit.Expect(0x27492,talk_sweep::Literal(base,topic,labels[pick]));
        Check(totals.direct==1 && !totals.accepted && visit.draws.at(0x27420).used==1 &&
              switches==1 && labels_seen==1 && visit.operands[0x27492].empty() &&
              visit.messages.count(0x274ad) && displayed.insert(visit.messages.at(0x27492)).second,
              "Missing Kaeru condiment reply");
        RecordProgram(seen,*trace);
    }
    std::cout<<"Kaeru condiments labels "<<displayed.size()<<" rejected 3 defaults 0 returned 3"<<std::endl;
}

// An empty list supplies a literal. After two lessons both genders exist
// in the same dictionary. Only the person matching the player's filter fits.
void CheckKaeruFriend(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,unsigned profile,ObservedProgram& seen) {
    constexpr unsigned topic=0x22750,rank=403;
    const auto name=talk_sweep::ReadSpeech(base).pool.at(profile?0xbd94:0xbd8d);
    const auto filter=profile?0x4c35u:0x4c20u;
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    unsigned questions=0,used=0;
    const auto trace=talk_sweep::Track(state->talk,true);
    for(unsigned n=0;n<3;++n) {
        if(n) {
            const Answers path{1,0,2,n-1,2,0};
            questions+=capacity_test::Lesson(state->talk,state->body,font,n,162+n,false,2,&path);
        }
        const auto& words=state->talk.vocabulary();
        TopicProbe visit;
        CheckProfileTopic(state->talk,state->body,font,4,rank,topic,{},visit,{},seen);
        const auto row=163+profile;
        const bool learned=n>profile;
        const auto& fields=visit.operands[0x227bf];
        Check(words.FieldInt(600,9)==(profile?1:2) && words.CountMatches(filter)==unsigned(learned) &&
              state->talk.learned_word_serial()==n && visit.messages.count(0x228ab),
              "Wrong Kaeru name selection");
        if(learned) {
            Check(words.MatchesPredicate(row,filter) && fields.size()==1 &&
                  fields[0].row==row && fields[0].field==13 && fields[0].local==0,
                  "Wrong person in Kaeru reply");
            visit.Expect(0x227bf,std::string(words.FieldText(row,13)));
            ++used;
        } else {
            Check(fields.empty(),"Unexpected word on a literal Kaeru reply");
            visit.Expect(0x227bf,name);
        }
    }
    Check(questions==14 && used==2-profile,"Missing Kaeru friend lessons");
    RecordProgram(seen,*trace);
    std::cout<<"Kaeru player "<<profile<<" friends 2 row "<<163+profile<<" names "<<used
             <<" literals "<<3-used<<" answers "<<questions<<" returned 3"<<std::endl;
}

// The first job title uses the general group. The final reference
// checks the player's profile as well as the gender of the second job.
void CheckUsagiJobs(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                    const recovered::PackageView& font,unsigned profile,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    const auto trace=talk_sweep::Track(state->talk,true);
    const auto& words=state->talk.vocabulary();
    unsigned questions=0;
    for(unsigned n=0;n<2;++n) {
        const Answers path{2,0,profile^n,0,0};
        questions+=capacity_test::Lesson(state->talk,state->body,font,n,163+n,false,3,&path);
    }
    const unsigned filter=profile?0x52b1:0x52c3;
    Check(words.FieldInt(600,9)==(profile?1:2) && words.MatchesPredicate(163,0x529f) &&
          words.MatchesPredicate(164,0x529f) && words.MatchesPredicate(164,filter) &&
          !words.MatchesPredicate(163,filter),"Wrong job or player profile");
    TopicProbe visit;
    CheckProfileTopic(state->talk,state->body,font,2,341,0x276b5,{},visit,{},seen);
    for(unsigned i=0;i<2;++i) {
        const unsigned site=i?0x277a8:0x27726;
        const auto& fields=visit.operands.at(site);
        const auto form=words.ResolveDisplayName(163+i);
        visit.Expect(site,form.text);
        Check(fields.size()==1 && fields[0].row==int(163+i) && fields[0].field==form.field &&
              fields[0].local==i,"Usagi mixed the two job titles");
    }
    RecordProgram(seen,*trace);
    std::cout<<"Usagi jobs profile "<<profile<<" answers "<<questions
             <<" rows 163/164 filter "<<filter<<" returned 1\n";
}

void CheckUsagiComparison(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                          const recovered::PackageView& font,unsigned profile,ObservedProgram& seen) {
    constexpr unsigned topic=0x23d3f,prompt=0x23e6e;
    constexpr unsigned replies[]{0x23f66,0x23fac,0x24120};
    Check(talk.vocabulary().FieldInt(600,9)==(profile?1:2),"Wrong comparison profile");
    const unsigned site=profile?0x23d64:0x23db2,filter=profile?0x4d8e:0x4da0;
    const auto person=talk_sweep::Literal(talk,topic,profile?0x23d55:0x23da5);
    const auto job=talk_sweep::Literal(talk,topic,profile?0x23d6f:0x23dbd);
    auto words=talk.vocabulary();
    words.BeginConversation();
    words.Candidates(filter,0,true);
    const int row=words.FinishLookup(0);
    const bool learned=words.HasField(163,1);
    Check(row==(learned?163:-1),"Wrong name for the comparison profile");
    const auto& fallback=talk_sweep::ReadSpeech(talk).pool.at(profile?0xc7aa:0x28e0);
    // The fifth argument to 128C selects field 13. The sixth toggles a
    // separate text wrapper and is false for this question.
    const std::string alternative=learned ? std::string(words.FieldText(163,13)) : fallback;
    unsigned visits=0;
    for(unsigned draw:{0u,1u}) for(unsigned branch=0;branch<4;++branch) {
        const unsigned answer=std::min(branch,2u);
        TopicProbe probe;
        probe.draws[site-1]={2,draw};
        if(answer==2) probe.draws[0x240b5]={2,branch-2};
        CheckProfileTopic(talk,actor,font,2,374,topic,{answer},probe,
                          {{site,draw+1},{0x23ed4,answer+1}},seen);
        const auto& line=probe.messages.at(prompt);
        const auto& subject=draw?alternative:job;
        Check(!subject.empty() && line.substr(2,person.size())==person &&
              line.substr(6+person.size(),subject.size())==subject,"Wrong comparison in Usagi prompt");
        const auto& fields=probe.operands.at(prompt);
        if(draw && learned) {
            Check(fields.size()==1 && fields[0]==gameplay::RoomMessageWord{
                  163,13,6+person.size(),alternative.size(),0x23e78,1},
                  "Comparison used a different word");
        } else Check(fields.empty(),"Unexpected word on a literal comparison");
        Check(probe.messages.count(replies[answer]) && probe.messages.count(0x240ba)==(branch==3) &&
              probe.messages.count(0x240c5)==(branch==2),"Wrong Usagi comparison reply");
        ++visits;
    }
    std::cout<<"Usagi comparison profile "<<profile<<" word "<<row
             <<" answers "<<visits<<" returned "<<visits<<'\n';
}

// The same action comes from two independent filters for the two
// directions of the verb. Both follow-up questions reuse its spelling.
void CheckToroAction(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,unsigned profile,ObservedProgram& seen) {
    const auto& words=talk.vocabulary();
    const auto action=std::string(words.FieldText(163,1));
    const unsigned filter=profile?0xb607:0xb5ef;
    Check(words.FieldInt(600,9)==(profile?1:2) && words.FieldInt(163,7)==32 &&
          words.FieldInt(163,8)==(profile?34:18) && !action.empty() &&
          (words.FieldInt(163,14)&words.FieldInt(163,15)&0x4000) &&
          words.CountMatches(filter)==1 && words.MatchesPredicate(163,filter) &&
          !words.MatchesPredicate(163,profile?0xb5ef:0xb607),"Wrong Toro action filter");
    unsigned visits=0;
    for(unsigned first:{0u,1u}) for(unsigned second:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,0,128,0x6b865,{first,second},visit,{},seen);
        for(unsigned pc:{0x6b946u,0x6b9b4u}) {
            visit.Expect(pc,action);
            const auto& fields=visit.operands.at(pc);
            Check(fields.size()==1 && fields[0].row==163 && fields[0].field==1 &&
                  fields[0].local==1,"Wrong action in Toro question");
        }
        Check(visit.options.size()==2 && visit.messages.count(0x6ba10),
              "Missing Toro follow-up or closing line");
        for(const auto& options:visit.options)
            Check(options.size()==2 && options[1].find(action)!=std::string::npos,
                  "Toro did not offer the learned action on the second button");
        ++visits;
    }
    std::cout<<"Toro action profile "<<profile<<" detail "<<words.FieldInt(163,8)
             <<" row 163 field 1 answers "<<visits*2<<" returned "<<visits<<'\n';
}

// The comparison uses the player's profile twice, once to filter names
// and again to choose a line. Test both against the same taught row.
void CheckRoboComparison(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                         const recovered::PackageView& font,unsigned profile,ObservedProgram& seen) {
    constexpr unsigned topic=0x1b876;
    constexpr unsigned reply[]{0x1ba2a,0x1bb02};
    const auto& words=talk.vocabulary();
    const auto subject=std::string(words.FieldText(163,13));
    const unsigned filter=profile?0x499c:0x49ba;
    const auto traits=(1<<19)|(profile?1<<6:1<<20);
    Check(words.FieldInt(600,9)==(profile?1:2) && words.CountMatches(filter)==1 &&
          words.MatchesPredicate(163,filter) && !words.MatchesPredicate(163,profile?0x49ba:0x499c) &&
          (words.FieldInt(163,14)&traits)==traits && (words.FieldInt(163,15)&traits)==traits &&
          !subject.empty(),"Wrong Robo comparison profile or name");
    for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,1,455,topic,{answer},visit,{{0x1b9d4,answer+1}},seen);
        const auto& fields=visit.operands.at(0x1b96e);
        visit.Expect(0x1b96e,subject);
        Check(fields.size()==1 && fields[0].row==163 && fields[0].field==13,
              "Robo compared someone other than the taught person");
        Check(visit.options.size()==1 && visit.options[0].size()==2 &&
              visit.messages.count(profile?0x1b9a0:0x1b9b6) &&
              !visit.messages.count(profile?0x1b9b6:0x1b9a0) &&
              visit.messages.count(reply[answer]) && !visit.messages.count(reply[1-answer]) &&
              visit.messages.count(profile?0x1baac:0x1bab6)==answer &&
              !visit.messages.count(profile?0x1bab6:0x1baac),"Wrong comparison prompt or reply");
    }
    std::cout<<"Robo comparison profile "<<profile<<" filter "<<filter
             <<" row 163 field 13 answers 2 returned 2\n";
}

void CheckAgeQuestion(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,int year,int day,ObservedProgram& seen) {
    // The test room is at noon on 19 November 2026.
    const unsigned age=unsigned(2026-year-(day>19));
    constexpr unsigned topic=0x22202;
    const unsigned span=age<10?1u:6u,decade=age<10?1u:age<20?2u:3u;
    unsigned visits=0;
    for(unsigned draw=0;draw<span;++draw) for(unsigned reply:{0u,1u}) {
        TopicProbe probe;
        if(age>=10) probe.draws[0x2954]={6,draw};
        CheckProfileTopic(talk,actor,font,3,375,topic,{0,reply},probe,
                          {{0x22257,1},{0x2230e,decade}},seen);
        const auto expected=age<10 ? 20u : age<20 ? age+5+draw : age-5-draw;
        const auto& line=probe.messages.at(0x22381);
        const auto number=std::to_string(age);
        // Both numbers replace integer locals. Compare the complete decimal
        // fields so that a one-digit prefix cannot match a longer age.
        const auto second=number.size()+9;
        const auto guess=std::to_string(expected);
        Check(line.substr(0,number.size())==number && line.substr(second,guess.size())==guess &&
              static_cast<unsigned char>(line.at(number.size()))>=0x80 &&
              static_cast<unsigned char>(line.at(second+guess.size()))>=0x80 &&
              probe.messages.count(0x223c6),"Wrong age or follow-up");
        ++visits;
    }
    TopicProbe decline;
    CheckProfileTopic(talk,actor,font,3,375,topic,{1},decline,{{0x22257,2}},seen);
    Check(!decline.messages.count(0x22381) && decline.messages.count(0x2255c),
          "Wrong refusal of the age question");
    std::cout<<"Inu birthday "<<year<<"-11-"<<day<<" age "<<age<<" guesses "<<span<<" answers "<<(2*visits+1)
             <<" refused 1 returned "<<(visits+1)<<'\n';
}
