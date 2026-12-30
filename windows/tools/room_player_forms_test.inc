// Check the actual branch and the next dispatched instruction. The text
// may be the same on both sides, or assembled later from an earlier choice.
namespace player_forms {
struct Form {
    unsigned rank,topic,gate,jump,mask;
    Answers lesson,replies;
    unsigned row=600;
};

std::vector<Form> Questions(unsigned actor,unsigned gender) {
    switch(actor) {
    case 0: return {
        {1044,0x15aa9,0x15abe,0x15ae6,2,{},{}},
        {968,0x1f69f,0x1f8dd,0x1f8ed,1,{0,0,6,0,0,0},{}},
        {378,0x562a6,0x56318,0x56328,1,{1,0,2,gender-1,0,0},{},163},
        {262,0x5ff45,0x6008b,0x6009b,2,{},{}},
        {222,0x63999,0x63a16,0x63a26,2,{},{}},
    };
    case 1: return {
        {48,0x52256,0x52308,0x52318,1,{6,2,0,0,0},{}},
    };
    case 2: return {
        {466,0x17b56,0x17cf1,0x17d36,1,{},{}},
        {370,0x246dc,0x2488c,0x2497f,2,{},{}},
        {339,0x27951,0x279c8,0x279d8,1,{1,0,2,0,0,0},{},163},
        {339,0x27951,0x279e5,0x279f7,2,{1,0,2,1,0,0},{}},
        {299,0x2bfb6,0x2c105,0x2c117,2,{0,0,3,2-gender,0,0},{},163},
        {179,0x3b0c7,0x3b15f,0x3b184,1,{5,0,1,0,0,0},{}},
        {96,0x44036,0x441f5,0x4420a,1,{7,0,0,0},{}},
        {78,0x4651c,0x46579,0x46592,1,{},{}},
    };
    case 3: return {
        {370,0x22f07,0x230bb,0x230cd,2,{},{1}},
        {369,0x2312f,0x23147,0x23159,2,{},{}},
        {365,0x23c4d,0x23ea5,0x23eb9,2,{},{1}},
        {359,0x24dba,0x2510a,0x25118,2,{10,0,0,0},{0,1}},
        {357,0x2549f,0x255fd,0x2560b,2,{8,0,0,0},{}},
        {304,0x2c597,0x2c74a,0x2c75e,2,{},{}},
        {283,0x2ec7e,0x2ec8d,0x2ec9f,2,{},{}},
        {271,0x30670,0x30683,0x30695,2,{},{}},
        {263,0x31c63,0x31ec6,0x31ed7,2,{},{1}},
        {256,0x32f7c,0x331ea,0x3320c,2,{},{1}},
        {241,0x35186,0x35195,0x351a7,2,{},{}},
        {224,0x37c85,0x3801f,0x3802b,2,{},{1}},
        {220,0x387d9,0x387f2,0x38804,2,{},{}},
        {213,0x39699,0x396b2,0x396c4,2,{},{}},
        {210,0x39e0d,0x39f2f,0x39f3f,2,{},{}},
        {207,0x3a518,0x3a52b,0x3a53d,2,{},{}},
    };
    case 4: return {
        {401,0x2298a,0x22999,0x229ad,2,{},{}},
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

// On September 15 Robo replies with two different names. The next
// question is offered only for ages 41 through 59.
template<class Initialize>
void RoboSeptember(const std::filesystem::path& dir,gameplay::AcceptedProfile& profile,
                   const Initialize& initialize,const recovered::PackageView& font,
                   ObservedProgram& seen) {
    constexpr unsigned topic=0x5cd46,line=0x5cd81;
    const auto prior=profile;
    std::set<unsigned> commands;
    for(unsigned age:{40u,41u,59u,60u}) {
        // Put each birthday one day either side of the same calendar event.
        profile=gameplay::AdoptProfile(1,prior.nickname,prior.player,1,age<50?1985:1966,9,
                                       age==40 || age==59?16:14,1,prior.phone,{0,0,0,12,14,9,2026});
        const auto birthday=profile.packed_birthday;
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        auto& talk=state->talk;
        auto& words=talk.vocabulary();
        // Two kana and eight kana. The second name crosses a balloon row.
        capacity_test::Lesson(talk,state->body,font,0,163,false,1,nullptr,"\x82\xe6\x82\xb5");
        capacity_test::Lesson(talk,state->body,font,1,164,false,1,nullptr,
                              "\x82\xbd\x82\xa9\x82\xcd\x82\xb5\x82\xdc\x82\xb3\x82\xcc\x82\xe8");
        RepeatForTraits(talk,state->body,font,1,2,1,TraitPolicy::general,"Robo September traits");
        words.BeginConversation();
        Check(words.CountMatches(0xbda3)==2 && words.MatchesPredicate(163,0xbda3) &&
              words.MatchesPredicate(164,0xbdb5),"Missing two people with trait 10");
        talk.SetRoomDay(2);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,9,15,12,0})));
        gameplay::RoomActivityEvent calendar;
        std::string error;
        if(!calendar.Load(dir,birthday,error,gameplay::RoomTopicTable::Actor::robo))
            throw std::runtime_error(error);
        recovered::RngNativeOwner draws;
        draws.ApplyInitializerTimeT32(168,1,"Robo September 15");
        const auto choice=calendar.SelectCatalogTopic(0x0915,false,draws);
        Check(choice.selected_row==13 && choice.topic_pc==topic,"Wrong September 15 topic");

        const bool asks=age>40 && age<60;
        const auto& pool=talk_sweep::ReadSpeech(talk).pool;
        for(unsigned first:{0u,1u}) for(unsigned reply=0;reply<(asks?2u:1u);++reply) {
            auto run=std::make_unique<gameplay::RoomTalkState>(talk);
            const auto trace=talk_sweep::Track(*run,true);
            Counts totals;
            Paths path{Draws::zero,false,true};
            TopicProbe probe;
            probe.balloons.try_emplace(line);
            const unsigned last=asks?(reply?0x5ce45:0x5ce0c):age>=60?0x5ce89:0;
            if(last) probe.balloons.try_emplace(last);
            RunPath(std::move(*run),state->body,font,1,0,13,topic,path,
                    asks?Answers{first,reply}:Answers{first},totals,&choice,nullptr,&probe);
            Check(totals.direct==1 && totals.accepted==1u+asks && totals.alternate==first+reply &&
                  probe.options.size()==1u+asks && probe.options.front().size()==2 &&
                  probe.messages.count(0x5cdd0)==asks && probe.messages.count(0x5ce89)==(age>=60) &&
                  probe.messages.count(0x5ce0c)==(asks && !reply) &&
                  probe.messages.count(0x5ce45)==(asks && reply),"Wrong September reply for age");
            RequireBranch(*trace,0x5cdbe,0x5ce64,asks);
            RequireBranch(*trace,0x5ce6a,0x5ceab,age>=60);
            if(asks) {
                RequireBranch(*trace,0x5cdfa,0x5ce37,!reply);
                Check(probe.options.back()==std::vector<std::string>{pool.at(0x9759),pool.at(0xe16a)},
                      "Wrong Robo follow-up choices");
            }
            if(last) probe.Expect(last,std::string(prior.player.text()));
            const auto& uses=probe.operands.at(line);
            Check(uses.size()==2,"Robo lost a September name");
            for(unsigned n:{0u,1u}) {
                const auto form=words.ResolveDisplayName(163+n);
                const auto& word=uses[n];
                Check(word.row==int(163+n) && word.local==n && word.field==form.field &&
                      word.control_pc==(n?0x5cd8bu:0x5cd83u) &&
                      probe.messages.at(line).substr(word.offset,word.length)==form.text,
                      "Robo repeated a person or substituted the wrong name");
            }
            const auto long_name=words.ResolveDisplayName(164).text;
            for(const auto& [site,rows]:probe.balloons) {
                std::string expected,visible;
                for(char c:probe.messages.at(site)) if(c!='\x16' && c!='\n') expected+=c;
                Check(!rows.empty() && rows.size()<=4,"No settled September balloon");
                for(const auto& row:rows) {
                    Check(gameplay::MeasureUiText(row,font)<=144.f,"Robo's reply exceeds nine columns");
                    if(site==line) Check(row.find(long_name)==row.npos,
                                        "Long second name no longer spans rows");
                    visible+=row;
                }
                // A previous line can remain above the new reply.
                Check(visible.size()>=expected.size() &&
                      visible.compare(visible.size()-expected.size(),expected.size(),expected)==0,
                      "September reply lost a glyph while wrapping or scrolling");
            }
            for(const auto& step:trace->program)
                if(step.site>=topic && step.site<=0x5cead) commands.insert(step.site);
            RecordProgram(seen,*trace);
        }
    }
    Check(commands.size()==88,"Missing September 15 instructions");
}

// The first day group includes a profile story. Its switch reads
// G9[6] in order 3, 0, 1, 2. Only type 2 draws a second word.
template<class Initialize>
void InuProfileStory(const std::filesystem::path& dir,gameplay::AcceptedProfile& profile,
                     const Initialize& initialize,const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x51083;
    struct Case { unsigned arm,opening,filter,line,row; };
    constexpr Case cases[]{
        {2,0x51134,0x7edf,0x51185,26},
        {3,0x511a9,0x7eeb,0x511fa,93},
        {4,0x5121e,0x7ef7,0x51288,26},
        {1,0x510bf,0x7ed3,0x51110,10}
    };
    const auto prior=profile;
    unsigned returned=0;
    for(int blood=0;blood<4;++blood) {
        const auto& item=cases[blood];
        profile=gameplay::AdoptProfile(3,prior.nickname,prior.player,2,1980,1,1,blood,prior.phone,prior.adopted_at);
        const auto birthday=profile.packed_birthday;
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        auto& talk=state->talk;
        talk.SetRoomDay(2);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,20,12,0})));
        auto& words=talk.vocabulary();
        words.BeginConversation();
        Check(words.FieldInt(600,24)==blood && words.MatchesPredicate(item.row,item.filter) &&
              (blood!=2 || words.MatchesPredicate(93,0x7f03)),"Missing Inu profile or story word");
        gameplay::RoomActivityEvent events;
        std::string error;
        if(!events.Load(dir,birthday,error,gameplay::RoomTopicTable::Actor::inu))
            throw std::runtime_error(error);
        events.SetStayDay(2,14,talk.progress_flags());
        recovered::RngNativeOwner draws;
        draws.ApplyInitializerTimeT32(168,4,"Inu profile story");
        gameplay::RoomEventSelection choice;
        for(unsigned n=0;n<2048 && choice.topic_pc!=topic;++n) {
            auto available=events;
            choice=available.SelectDayGroup(draws);
        }
        Check(choice.selected_row==57 && choice.topic_pc==topic,"Wrong Inu day-group story");
        const auto& pool=talk_sweep::ReadSpeech(talk).pool;
        for(unsigned first:{0u,1u}) for(unsigned last:{0u,1u}) {
            const auto trace=talk_sweep::Track(talk,true);
            Counts totals;
            Paths path{Draws::zero,false,true};
            TopicProbe probe;
            RunPath(talk,state->body,font,3,0,0,topic,path,{first,last},totals,&choice,nullptr,&probe);
            const auto hits=[&](unsigned site,unsigned op,unsigned arm=0) {
                return std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                    return step.site==site && step.opcode==op && step.arm==arm;
                });
            };
            Check(totals.direct==1 && totals.accepted==2 && totals.alternate==first+last &&
                  hits(0x510b7,0x13,item.arm)==1 && probe.messages.count(item.opening) &&
                  hits(0x5134f,0x13,last+1)==1 && probe.messages.count(last?0x513f2:0x5137e) &&
                  !hits(0x512cf,0x31) && hits(0x51424,0x31)==1,"Wrong Inu profile case or return");
            Check(probe.options.size()==2 &&
                  probe.options[0]==std::vector<std::string>{pool.at(0xa009),pool.at(0xd19f)} &&
                  probe.options[1]==std::vector<std::string>{pool.at(0xbc79),pool.at(0xd1c5)},
                  "Wrong Inu story menus");
            const auto word=[&](unsigned line,unsigned local,unsigned control,unsigned row) {
                const auto& use=probe.operands.at(line).at(local-1);
                Check(use.row==int(row) && use.local==local && use.field==1 && use.control_pc==control &&
                      probe.messages.at(line).substr(use.offset,use.length)==words.FieldText(row,1),
                      "Wrong word or slot in Inu's profile story");
            };
            Check(probe.operands.at(item.line).size()==(blood==2?2u:1u),"Incorrect story word count");
            word(item.line,1,item.line+3,item.row);
            if(blood==2) word(item.line,2,0x51290,93);
            word(0x5130f,1,0x5131a,item.row);
            RecordProgram(seen,*trace);
            ++returned;
        }
    }
    std::cout<<"Inu profile story blood types 4 reply pairs 4 returned "<<returned<<'\n';
}

// Compare the day before the twentieth birthday with the birthday itself.
template<class Initialize>
void InuMatchmaking(gameplay::AcceptedProfile& profile,const Initialize& initialize,
                    const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    for(int delta:{1,0}) {
        profile=gameplay::AdoptProfile(3,prior.nickname,prior.player,1,2006,11,19+delta,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        for(unsigned answer:{0u,1u}) {
            auto talk=state->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            Check(pool.Consume(368)==0x232ef,"Unexpected matchmaking question");
            TopicProbe visit;
            Paths path{Draws::zero,false,false};
            Counts totals;
            RunPath(std::move(talk),state->body,font,3,count,368,0x232ef,path,{answer},totals,
                    nullptr,nullptr,&visit);
            Check(totals.direct==1 && totals.accepted==1 && visit.options.size()==1 &&
                  visit.options.front().size()==2 && visit.messages.count(0x235ea),
                  "Incomplete matchmaking conversation");
            const auto age=std::to_string(20-delta)+"\x8d\xcb";
            if(answer) {
                visit.Expect(0x2348e,age);
                Check(!visit.messages.count(0x2337c) && !visit.messages.count(0x233d2),
                      "Declining matchmaking displayed an acceptance line");
            } else {
                RequireBranch(*trace,0x2336a,0x233c2,delta!=0);
                if(delta) visit.Expect(0x2337c,age);
                else visit.Expect(0x233d2,"2\x82\x4f\x91\xe3");
                Check(!visit.messages.count(delta?0x233d2:0x2337c) && !visit.messages.count(0x2348e),
                      "Contradictory age in the matchmaking question");
            }
            RecordProgram(seen,*trace);
        }
    }
}

// Compare the day before the twentieth birthday with the birthday itself.
template<class Initialize>
void InuFeelingOlder(gameplay::AcceptedProfile& profile,const Initialize& initialize,
                    const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    for(int delta:{1,0}) {
        profile=gameplay::AdoptProfile(3,prior.nickname,prior.player,1,2006,11,19+delta,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        for(unsigned answer:{0u,1u}) {
            auto talk=state->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            Check(pool.Consume(367)==0x23609,"Unexpected question about feeling older");
            TopicProbe visit;
            Paths path{Draws::zero,false,false};
            Counts totals;
            RunPath(std::move(talk),state->body,font,3,count,367,0x23609,path,{answer},totals,
                    nullptr,nullptr,&visit);
            Check(totals.direct==1 && totals.accepted==1 && visit.options.size()==1 &&
                  visit.options.front().size()==2 && visit.messages.count(0x239eb),
                  "Missing the closing anecdote about getting hurt");
            const auto age=std::to_string(20-delta)+"\x8d\xcb";
            RequireBranch(*trace,answer?0x237f7:0x23696,answer?0x2387e:0x23731,delta!=0);
            Check(!visit.messages.count(answer?0x2370c:0x23814) &&
                  !visit.messages.count(answer?0x2377a:0x238ae),"Both age replies were displayed");
            if(answer) {
                visit.Expect(delta?0x23814:0x238ae,age);
                Check(!visit.messages.count(delta?0x238ae:0x23814),"Wrong age after the second choice");
            } else if(delta) {
                visit.Expect(0x236b6,age);
                visit.Expect(0x236db,age);
                visit.Expect(0x2370c,"29\x8d\xcb");
                Check(!visit.messages.count(0x2377a),"Subtracted ten years before age twenty");
            } else {
                visit.Expect(0x2377a,"10\x8d\xcb");
                Check(!visit.messages.count(0x2370c),"Added ten years on the twentieth birthday");
            }
            RecordProgram(seen,*trace);
        }
    }
}

// Inu guesses an age four years younger. A third birthday must clamp
// to zero. A fourth birthday also prints zero but takes the other edge.
template<class Initialize>
void YoungAge(gameplay::AcceptedProfile& profile,const Initialize& initialize,
              const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    unsigned adjusted=0,actual=0,clamped=0;
    for(int age:{3,4,5}) {
        profile=gameplay::AdoptProfile(3,prior.nickname,prior.player,1,2026-age,11,19,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        for(unsigned answer:{0u,1u}) for(unsigned reply:{0u,1u}) {
            auto talk=state->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            Check(pool.Consume(312)==0x2b867,"Wrong age conversation");
            TopicProbe test;
            Paths path{Draws::zero,false,false};
            Counts totals;
            RunPath(std::move(talk),state->body,font,3,count,312,0x2b867,path,{answer,reply},totals,
                    nullptr,nullptr,&test);
            Check(totals.direct==1 && totals.accepted==2,"Missing age reply");
            Check(!test.messages.count(answer?0x2b996:0x2ba38),"Both versions of the age were shown");
            if(answer) {
                test.Expect(0x2ba38,std::to_string(age)+"\x8d\xcb");
                ++actual;
            } else {
                RequireBranch(*trace,0x2b962,0x2b96b,age<4);
                test.Expect(0x2b996,std::to_string(std::max(0,age-4))+"\x8d\xcb");
                ++adjusted;
                clamped+=unsigned(age<4);
            }
            RecordProgram(seen,*trace);
        }
    }
    std::cout<<"Inu age replies original "<<actual<<" adjusted "<<adjusted<<" clamped "<<clamped<<'\n';
}

// Declining the first question about a childhood memory calls 2355
// on the player's row before deciding how Inu should respond.
template<class Initialize>
void InuMemories(gameplay::AcceptedProfile& profile,const Initialize& initialize,
                 const recovered::PackageView& font,ObservedProgram& seen) {
    struct Memory { unsigned rank, topic, age_check, older, young_line, older_line; };
    static constexpr Memory stories[]{
        {262,0x320d9,0x3238c,0x323df,0x32396,0x323e3}, // manga
        {254,0x333bf,0x336b3,0x33716,0x336bd,0x3371a}, // animation
        {240,0x35380,0x357c8,0x3582a,0x357d2,0x35836}, // television
        {229,0x37143,0x372d0,0x37322,0x372da,0x37326}, // idols
        {227,0x375e3,0x3782d,0x3787d,0x37837,0x37881}, // sweets
        {222,0x382d1,0x38492,0x384e3,0x3849c,0x384ed}, // songs
        {219,0x389f1,0x38b33,0x38b80,0x38b3d,0x38b84}, // films
        {215,0x3914f,0x39455,0x394a4,0x3945f,0x394ae}, // comedy
        {209,0x3a03b,0x3a2a3,0x3a2fc,0x3a2ad,0x3a306}, // toys
    };
    const auto prior=profile;
    unsigned young=0,older=0;
    for(int delta:{1,0}) {
        profile=gameplay::AdoptProfile(3,prior.nickname,prior.player,1,2011,11,19+delta,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        for(const auto& item:stories) {
            auto talk=state->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            Check(pool.Consume(item.rank)==item.topic,"Unexpected childhood topic");
            Paths path{Draws::zero,false,false};
            TopicProbe test;
            Counts result;
            RunPath(std::move(talk),state->body,font,3,count,item.rank,item.topic,path,{1},
                    result,nullptr,nullptr,&test);
            Check(result.direct==1 && result.accepted==1 && test.options.size()==1 &&
                  test.options.front().size()==2,"Inu did not finish the childhood question");
            RequireBranch(*trace,item.age_check,item.older,delta!=0);
            Check(test.messages.count(item.young_line)==unsigned(delta) &&
                  test.messages.count(item.older_line)==unsigned(!delta),"Wrong childhood reply");
            if(delta) {
                test.Expect(item.young_line,"14\x8d\xcb");
                ++young;
            } else {
                if(item.rank==240) test.Expect(item.older_line,"15\x8d\xcb");
                ++older;
            }
            RecordProgram(seen,*trace);
        }
    }
    std::cout<<"Inu memories age 14 returned "<<young<<" age 15 returned "<<older<<'\n';
}

// Compare the day before and the day of each birthday. The food
// topic includes the player at 20. The proverb changes after 22.
template<class Initialize>
void CheckAges(gameplay::AcceptedProfile& profile,const Initialize& initialize,
               const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    for(int age:{20,23}) for(int delta:{1,0}) {
        profile=gameplay::AdoptProfile(1,prior.nickname,prior.player,2,2026-age,11,19+delta,1,
                                       prior.phone,prior.adopted_at);
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        const bool food=age==20;
        const unsigned topic=food?0x2ccd5:0x48cd9;
        auto& talk=state->talk;
        const auto rank=PlaceRank(talk,topic);
        const auto count=talk.fallback_list().CandidateCount();
        const auto trace=talk_sweep::Track(talk,true);
        Paths path{Draws::zero,false,false};
        TopicProbe visit;
        Counts result;
        RunPath(talk,state->body,font,1,count,rank,topic,path,food?Answers{1}:Answers{0},
                result,nullptr,nullptr,&visit);
        // The proverb finishes with the shared question at 9750.
        Check(result.direct==1 && result.accepted==1 && visit.options.size()==1 &&
              visit.options[0].size()==(food?3u:2u),"Missing Robo birthday response");
        if(food) {
            RequireBranch(*trace,0x2cea3,0x2cee5,!delta);
            Check(visit.messages.count(0x2ceb5)==!delta && visit.messages.count(0x2ceeb)==unsigned(delta),
                  "Wrong food comment across the 20th birthday");
        } else {
            RequireBranch(*trace,0x48d36,0x48d7e,delta);
            Check(visit.messages.count(0x48d48)==delta && visit.messages.count(0x48d8c)==!delta,
                  "Wrong proverb across the 23rd birthday");
        }
        RecordProgram(seen,*trace);
    }
    std::cout<<"Robo age checks birthdays 2 before 2 on 2\n";
}

template<class Initialize>
void Verify(gameplay::AcceptedProfile& profile,const Initialize& initialize,
            const recovered::PackageView& font,unsigned actor,ObservedProgram& seen) {
    if(actor==1) CheckAges(profile,initialize,font,seen);
    if(actor==3) InuMemories(profile,initialize,font,seen);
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
            if(item.topic==0x52256) {
                RepeatForTraits(state->talk,state->body,font,actor,1,1,TraitPolicy::roles,"Robo place");
                Check(state->talk.vocabulary().MatchesPredicate(163,0xa97a),"Missing opinion about the shop");
            }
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
            if(item.topic==0x24dba) test.draws[0x24ec0]={3,1};
            if(item.topic==0x39e0d) test.entries={"\x82\xc8\x82\xc2\x82\xdf"};
            Counts totals;
            RunPath(state->talk,state->body,font,actor,count,rank,item.topic,path,
                    item.replies,totals,nullptr,nullptr,&test);
            Check(totals.direct==1 && !test.messages.empty(),"Missing direct response");
            if(item.topic==0x24dba)
                Check(test.draws.at(0x24ec0).used==1 && totals.accepted==2 &&
                      test.messages.count(0x25118)==(gender==1) && test.messages.count(0x2510e)==(gender==2),
                      "Missing reply to the second Inu question");
            if(item.topic==0x39e0d)
                Check(totals.accepted==4 && test.messages.count(0x39f3f)==(gender==1) &&
                      test.messages.count(0x39f33)==(gender==2),"Wrong partner after an occupation lesson");
            // USAGI 27951 tests the friend first. Only the second
            // branch belongs to the player. A different topic uses
            // just the taught person, here opposite to the profile.
            if(item.topic==0x27951) {
                const bool first=item.gate==0x279c8;
                Check((words.FieldInt(163,9)&3)==(first?1:2),"Wrong friend's gender");
                if(first)
                    Check(std::none_of(trace->program.begin(),trace->program.end(),
                          [](const auto& k){return k.site==0x279e5;}),"Unexpected player fallback");
                else RequireBranch(*trace,0x279c8,0x279d8,false);
            }
            if(item.topic==0x2bfb6)
                Check((words.FieldInt(163,9)&3)==int(3-gender),"Expected the opposite gender");
            RequireBranch(*trace,item.gate,item.jump,(words.FieldInt(item.row,9)&item.mask)!=0);
            RecordProgram(seen,*trace);
        }
        std::cout<<"Player forms actor "<<actor<<" gender "<<gender<<" returned "<<questions.size()<<'\n';
    }
}
} // namespace player_forms
