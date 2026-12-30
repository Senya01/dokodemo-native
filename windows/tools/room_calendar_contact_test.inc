// The menu dates in these tests belong to separate room fixtures. The
// twelve month numbers map to the game's four season table entries.
namespace calendar_contact {
// Compare an uninterrupted selector with a fresh actor loaded from its last
// G59D4. The Python reader independently reconstructs eligible rows from the
// user's script, including rows hidden beyond the eight candidate slots.
std::array<std::uint32_t,5> Consumed(const gameplay::KscSaveValue& saved) {
    Check(saved.word==0xb0000000u && saved.children.size()==1 &&
          saved.children[0].word==0x90000005u && saved.children[0].children.size()==5,
          "Calendar removal history lost its five words");
    std::array<std::uint32_t,5> bits{};
    for(unsigned i=0;i<bits.size();++i) bits[i]=saved.children[0].children[i].word;
    return bits;
}

void SelectionHistory(const std::filesystem::path& dir,unsigned species) {
    using namespace gameplay;
    // January 1 shares a key with a fixed holiday. Leap day exercises the
    // birthday override separately from the table's other dates.
    for(const auto birthday:{0x19900101u,0x19800229u}) {
        RoomActivityEvent clean;
        std::string error;
        if(!clean.Load(dir,birthday,error,RoomTopicTable::Actor(species))) throw std::runtime_error(error);
        auto live=clean;
        auto saved=live.TopicHistorySaveTable();
        Check(Consumed(saved)==std::array<std::uint32_t,5>{},"New calendar has consumed topics");
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(20261221+species,1,"Calendar selection history");
        const auto select=[&](unsigned key,bool mask=false) {
            // A direct selection retires its row. Indirect rows can repeat
            // forever. Require complete child coverage independently below.
            for(unsigned repeats=0;repeats<256;) {
                auto restored=clean;
                restored.RestoreTopicHistory(saved);
                auto after_load=rng,reference=rng;
                const auto before=Consumed(saved);
                const auto a=live.SelectCatalogTopic(key,mask,rng);
                const auto b=restored.SelectCatalogTopic(key,mask,after_load);
                Check(a.eligible_rows==b.eligible_rows && a.selected_row==b.selected_row &&
                      a.topic_pc==b.topic_pc && rng.Snapshot().seed==after_load.Snapshot().seed,
                      "Cold calendar selected a different row or advanced the generator differently");
                Check(Consumed(live.TopicHistorySaveTable())==before &&
                      Consumed(restored.TopicHistorySaveTable())==before,
                      "A selection overwrote the recorded history before save");
                live.PrepareTopicHistoryForSave();
                restored.PrepareTopicHistoryForSave();
                saved=live.TopicHistorySaveTable();
                const auto bits=Consumed(saved);
                Check(bits==Consumed(restored.TopicHistorySaveTable()),
                      "Calendar removal history changed on restoration");
                unsigned draw=0,child=0;
                if(a.selected_row) {
                    draw=reference.NextC3234();
                    if(before==bits) {
                        child=reference.NextC3234();
                        ++repeats;
                    } else repeats=0;
                }
                Check(reference.Snapshot().seed==rng.Snapshot().seed,"Calendar draw count changed");
                std::cout<<"room_schedule "<<species<<' '<<birthday<<' '<<key<<' '<<mask<<' '
                         <<a.selected_row.value_or(999)<<' '<<a.topic_pc.value_or(0)<<' '<<draw<<' '<<child;
                for(auto word:bits) std::cout<<' '<<word;
                for(auto index:a.eligible_rows) std::cout<<' '<<index;
                std::cout<<'\n';
                if(!a.selected_row) break;
            }
        };
        const auto bcd=[](unsigned n){return (n/10)*16+n%10;};
        constexpr unsigned month_days[]{31,29,31,30,31,30,31,31,30,31,30,31};
        for(unsigned month=1;month<=12;++month)
            for(unsigned day=1;day<=month_days[month-1];++day) select(bcd(month)*256+bcd(day));
        for(unsigned group=1;group<=9;++group) select(group);
        select(200);
        select(201);
        for(unsigned period=100;period<108;++period) select(period);
        for(unsigned month=0;month<12;++month) select(1u<<(16+month),true);
    }
}


// NEKO uses different month ranges in the two topics. In September
// the nights can still be hot even as Toro asks for autumn clothes.
void LessonMonths(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                  const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    for(bool clothes:{false,true}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const Answers path{clothes?13u:17u,0,0};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,path.front()+1,&path);
        const auto& words=state->talk.vocabulary();
        Check(words.MatchesPredicate(163,clothes?0x65db:0x61dd),"Missing clothing or illness lesson");
        TopicProbe visit;
        CheckProfileTopic(state->talk,state->body,font,0,clothes?753u:790u,clothes?0x348d6:0x314e4,
                          {0},visit,{},seen);
        const unsigned nights[]{0x3158d,0x315b3,0x315e7,0x31606};
        const unsigned items[]{0x34b1c,0x349ba,0x34a36,0x34ab5};
        const auto season=!clothes && month==9 ? 2u : (month%12)/3;
        for(unsigned i=0;i<4;++i)
            Check(visit.messages.count(clothes?items[i]:nights[i])==(i==season),
                  "Wrong seasonal comment for the current month");
        visit.Expect(clothes?0x34966:0x31678,std::string(words.FieldText(163,1)));
    }
}

// The same season question appears in two hourly lists. Only the
// morning list treats June separately from the other summer months.
void ToroSeasonQuestion(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                        const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                        unsigned month,ObservedProgram& seen) {
    gameplay::RoomTopicTable topics;
    std::string error;
    if(!topics.Load(dir,gameplay::RoomTopicTable::Actor::toro,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Toro seasonal question");
    const auto& pool=talk_sweep::ReadSpeech(original).pool;
    struct Question {
        unsigned hour,row,entry,opening[4],reply[2],exit;
    };
    constexpr Question questions[]{
        {7,71,0x829d2,{0x82a47,0x82a90,0x82ae8,0x82b2f},{0x82b98,0x82bdc},0x82bf9},
        {19,73,0x83c0c,{0x83c3a,0x83c8a,0x83cd8,0x83d20},{0x83d72,0x83da8},0x83dc3}
    };
    for(const auto& q:questions) {
        gameplay::RoomEventSelection choice;
        for(unsigned n=0;n<256 && choice.topic_pc!=q.entry;++n)
            choice=topics.Select(100+q.hour/3,false,draws);
        Check(choice.selected_row==q.row && choice.topic_pc==q.entry &&
              !choice.queued && !choice.progress_on_success,"Wrong Toro hourly question");
        const bool june=q.hour==7 && month==6;
        const auto season=(month%12)/3;
        const auto& label=pool.at(june?0x1084b:0x9790+season*3);
        for(unsigned answer:{0u,1u}) {
            auto talk=std::make_unique<gameplay::RoomTalkState>(original);
            talk->SetRoomDay(2);
            talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
                {2026,int(month),20,int(q.hour),0})));
            const auto trace=talk_sweep::Track(*talk,true);
            Counts totals;
            Paths path{Draws::zero,false,true};
            TopicProbe visit;
            RunPath(std::move(*talk),actor,font,0,0,0,q.entry,path,{answer},totals,&choice,nullptr,&visit);
            Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
                  visit.options.size()==1 && visit.options.front().size()==2 &&
                  visit.options.front()[0]==pool.at(0xb635) &&
                  visit.options.front()[1].find(label)!=std::string::npos,
                  "Wrong season on Toro's answer button");
            Check(visit.messages.count(0x829f9)==unsigned(june),"Wrong June morning greeting");
            for(unsigned i=0;i<4;++i)
                Check(visit.messages.count(q.opening[i])==unsigned(!june && i==season),
                      "Wrong season in Toro's greeting");
            visit.Expect(q.reply[answer],label);
            Check(!visit.messages.count(q.reply[1-answer]) &&
                  std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                      return step.site==q.exit && step.opcode==0x31;
                  }),"Wrong Toro seasonal reply or return");
            RecordProgram(seen,*trace);
        }
    }
}

void Toro(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
          const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    LessonMonths(talk,actor,font,month,seen);
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const unsigned season=(month%12)/3;
    constexpr unsigned weather[]{0xcb1d,0xcb03,0x0daa,0xcb0d};
    constexpr unsigned effect[]{0xcb24,0xcb03,0xcb08,0xcb18};
    for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,0,773,0x32bb3,{0,answer},visit,{},seen);
        visit.Expect(0x32c59,pool.at(0x9790+season*3));
        visit.Expect(0x32c7d,pool.at(weather[season]));
        visit.Expect(answer?0x32d43:0x32cf1,pool.at(effect[season]));
        Check(!visit.messages.count(answer?0x32cf1:0x32d43),"Both endings of Toro's question ran");
        // The second prompt offers two replies. Both must lead to the
        // same next month, including the wrap from December to January.
        for(unsigned follow:{0u,1u}) {
            TopicProbe mood;
            CheckProfileTopic(talk,actor,font,0,820,0x2e60e,{answer,follow},mood,{},seen);
            const auto now=std::to_string(month)+"\x8c\x8e";
            const auto next=std::to_string(month%12+1)+"\x8c\x8e";
            mood.Expect(answer?0x2e6d6:0x2e6a7," "+now);
            Check(!mood.messages.count(answer?0x2e6a7:0x2e6d6),"Both month replies ran");
            Check(mood.messages.at(0x2e760).find(now)==0 && mood.messages.at(0x2e78b).find(next)==0,
                  "Wrong consecutive months in Toro's advice");
        }
    }
}

void Robo(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
          const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const unsigned season=(month%12)/3;
    constexpr unsigned first[]{0xc87e,0xc84c,0xc862,0xc86e};
    constexpr unsigned second[]{0xc883,0xc851,0xc869,0xc879};
    for(unsigned path=0;path<5;++path) {
        TopicProbe visit;
        const bool stop=path==4;
        const unsigned ending=path%2;
        std::map<unsigned,unsigned> arms;
        if(!stop) {
            visit.draws[0x330c7]={2,ending};
            arms[0x330c8]=ending+1;
        }
        CheckProfileTopic(talk,actor,font,1,287,0x32f37,stop?Answers{1}:Answers{0,path/2},visit,arms,seen);
        visit.Expect(0x32fdd,pool.at(0x9336+3*season));
        Check(visit.messages.count(0x3302d)==stop,"Wrong early exit in Robo's seasonal answer");
        if(!stop) {
            visit.Expect(0x33062,pool.at(first[season]));
            visit.Expect(0x33098,pool.at(second[season]));
            Check(visit.messages.count(ending?0x33100:0x330d0),"Wrong ending in Robo's reply");
        }
    }
    for(unsigned path=0;path<3;++path) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,1,284,0x33567,path==2?Answers{1}:Answers{0,path},visit,{},seen);
        visit.Expect(0x335f3,pool.at(season==2?0xc8eb:0xc8f0));
        Check(visit.messages.count(path==2?0x33644:0x336ff),"Missing Robo answer after weather choice");
    }
}

void Usagi(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
           const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    // Entry 282 prints two different lines per season with no answer prompt.
    constexpr unsigned lines[][2]{
        {0x2e2b4,0x2e2c3},{0x2e1dd,0x2e1fc},{0x2e228,0x2e233},{0x2e271,0x2e280}
    };
    const unsigned season=(month%12)/3;
    TopicProbe visit;
    CheckProfileTopic(talk,actor,font,2,282,0x2e115,{},visit,{},seen);
    visit.Expect(0x2e13b,talk_sweep::ReadSpeech(talk).pool.at(0x9696+season*3));
    for(unsigned group=0;group<4;++group)
        for(auto line:lines[group])
            Check(visit.messages.count(line)==(group==season),"Wrong pair of Usagi seasonal lines");
    Check(visit.messages.count(0x2e2fa),"Missing closing seasonal message");
    std::cout<<"Usagi month "<<month<<" season "<<season<<" lines 2 answers 0 returned 1\n";
}

// Sample Inu's morning catalogue independently of the live hourly roll.
// Use each existing room's calendar unchanged for the month substitution.
void InuSeasonQuestion(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                       const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                       unsigned month,ObservedProgram& seen) {
    gameplay::RoomTopicTable topics;
    std::string error;
    if(!topics.Load(dir,gameplay::RoomTopicTable::Actor::inu,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Inu morning catalogue");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<256 && choice.topic_pc!=0x5dd0e;++n)
        choice=topics.Select(102,false,draws);
    Check(choice.topic_pc==0x5dd0e && choice.selected_row==42 && !choice.queued &&
          !choice.progress_on_success,"Missing Inu morning season question");
    constexpr unsigned opening[]{0x5dd92,0x5dde9,0x5de49,0x5dea0,0x5dd35};
    constexpr unsigned ending[]{0x5df23,0x5df64};
    const auto season=month==6 ? 4u : (month%12)/3;
    const auto& pool=talk_sweep::ReadSpeech(original).pool;
    const auto& label=pool.at(month==6 ? 0xd765 : 0x9bdf+3*season);
    for(unsigned answer:{0u,1u}) {
        auto run=std::make_unique<gameplay::RoomTalkState>(original);
        const auto trace=talk_sweep::Track(*run,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe visit;
        visit.balloons.try_emplace(ending[answer]);
        RunPath(std::move(*run),actor,font,3,0,42,*choice.topic_pc,path,{answer},totals,&choice,nullptr,&visit);
        Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
              visit.options.size()==1 && visit.options[0].size()==2 &&
              visit.options[0][0]==pool.at(0xc4b3) && visit.options[0][1].find(label)!=std::string::npos,
              "Wrong month on Inu's season buttons");
        for(unsigned site:opening)
            Check(visit.messages.count(site)==unsigned(site==opening[season]),"Wrong seasonal introduction from Inu");
        std::string shown;
        for(const auto& line:visit.balloons.at(ending[answer])) shown+=line;
        Check(shown.find(label)!=std::string::npos && !visit.messages.count(ending[1-answer]) &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x5df80 && step.opcode==0x31;
              }),"Inu lost the season in the displayed reply or missed its return");
        RecordProgram(seen,*trace);
    }
}

void StudyOrSale(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                 const recovered::PackageView& font,unsigned species,unsigned month,unsigned day,
                 ObservedProgram& seen) {
    const bool study=species==3;
    Check(study || species==4,"Wrong speaker for a monthly topic");
    constexpr unsigned plans[]{0x58742,0x58864,0x587d4};
    constexpr unsigned sales[]{0x592d6,0x59326,0x59303};
    const auto lines=study?plans:sales;
    const auto period=day<10 ? 0u : day>20 ? 2u : 1u;
    const auto monthText=std::to_string(month)+"\x8c\x8e";
    const auto dayText=std::to_string(day)+"\x93\xfa";
    for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,species,study?9:6,study?0x586fe:0x59289,{answer},visit,{},seen);
        visit.Expect(study?0x586b3:0x58fac,dayText);
        Check(visit.options.size()==1 && visit.options.front().size()==2 &&
              visit.options.front()[1].find(monthText+dayText)==0,
              "Offered a date different from the one in the room");
        visit.Expect(lines[period],monthText);
        if(!study) {
            const auto& item=visit.operands.at(0x5935e);
            Check(item.size()==1 && item[0].local==0 && item[0].row>=0 && item[0].field==1,
                  "Wrong sale item");
            visit.Expect(0x5935e,std::string(talk.vocabulary().FieldText(item[0].row,1)));
        }
        for(unsigned i=0;i<3;++i)
            Check(visit.messages.count(lines[i])==unsigned(i==period),"Wrong month segment in the study plan or sale");
    }
}

void MonthBoundary(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                   const recovered::PackageView& font,unsigned month,unsigned day,ObservedProgram& seen) {
    constexpr unsigned question[]{0x75369,0x753bb,0x75399};
    constexpr unsigned start[]{0x74c50,0x74d4e,0x74cd0};
    constexpr unsigned end[]{0x74c95,0x74dcb,0x74d14};
    const auto period=day<10 ? 0u : day>20 ? 2u : 1u;
    const auto monthText=std::to_string(month)+"\x8c\x8e";
    const auto dayText=std::to_string(day)+"\x93\xfa";
    for(unsigned rank:{29u,36u}) for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,0,rank,rank==29?0x7531c:0x74c0c,{answer},visit,{},seen);
        visit.Expect(0x74bc7,dayText);
        Check(visit.options.size()==1 && visit.options.front().size()==2 &&
              visit.options.front().at(1).find(monthText+dayText)==0,
              "Toro offered a date different from the one in the room");
        visit.Expect(rank==29?question[period]:start[period],monthText);
        for(unsigned i=0;i<3;++i) {
            Check(visit.messages.count(question[i])==(rank==29 && i==period) &&
                  visit.messages.count(start[i])==(rank==36 && i==period) &&
                  visit.messages.count(end[i])==(rank==36 && i==period),
                  "Wrong part of the month in Toro's reply");
        }
        Check(visit.messages.count(0x75435)==(rank==29),"Missing the season in the follow-up");
    }
}

void Clock(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
           const recovered::PackageView& font,unsigned hour,unsigned minute,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const auto label="\x16"+std::to_string(hour)+"\x16\x8e\x9e\x16"+std::to_string(minute)+"\x16\x95\xaa";
    unsigned answers=0,visits=0;
    auto run=[&](unsigned rank,unsigned topic,const Answers& buttons,TopicProbe& probe,
                 const std::map<unsigned,unsigned>& arms=std::map<unsigned,unsigned>{}) {
        CheckProfileTopic(talk,actor,font,0,rank,topic,buttons,probe,arms,seen);
        Check(probe.options.size()==buttons.size() && probe.options.front().size()==2 &&
              probe.options.front()[1].find(label)==0,"Wrong time on the second button");
        answers+=unsigned(buttons.size());
        ++visits;
    };
    for(unsigned timeAnswer:{0u,1u}) {
        for(unsigned draw=0;draw<4;++draw) {
            const unsigned next=hour+3+draw;
            const auto time=std::to_string(next%24)+"\x8e\x9e";
            TopicProbe estimate;
            estimate.draws[0x77951]={4,draw};
            run(3,0x77920,{timeAnswer},estimate);
            estimate.Expect(0x779a9," "+time);
            for(unsigned follow:{0u,1u}) {
                TopicProbe plan;
                plan.draws[0x77752]={4,draw};
                run(5,0x77721,{timeAnswer,follow},plan);
                plan.Expect(0x777c3,pool.at(next>=24?0xff54:0xff59)+"\x82\xcc "+time);
            }
        }
        for(unsigned follow:{0u,1u}) {
            TopicProbe visit;
            run(10,0x76f79,{timeAnswer,follow},visit);
            Check(visit.messages.count(0x76ff8)==(hour<12) && visit.messages.count(0x7704e)==(hour==12) &&
                  visit.messages.count(0x77029)==(hour>12),"Wrong side of noon");
        }
        for(unsigned draw=0;draw<5;++draw) for(unsigned reply=0;reply<3;++reply) {
            TopicProbe past;
            past.draws[0x76d62]={5,draw};
            past.draws[0x76e26]={3,reply};
            run(11,0x76d27,{timeAnswer},past,{{0x76e27,reply+1}});
            const auto time=std::to_string((hour+24-3-draw)%24)+"\x8e\x9e";
            past.Expect(0x76e0c,pool.at(hour<3+draw?0xff1a:0xff1f)+"\x16 "+time);
            Check(past.messages.count(0x76f40),"Missing clock recap");
        }
    }
    std::cout<<"Clock "<<hour<<" minute "<<minute<<" answers "<<answers<<" returned "<<visits<<'\n';
}

void InuClock(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
              const recovered::PackageView& font,unsigned hour,unsigned minute,ObservedProgram& seen) {
    const auto now="\x16"+std::to_string(hour)+"\x16\x8e\x9e";
    const auto exact=now+"\x16"+std::to_string(minute)+"\x16\x95\xaa";
    unsigned wrapped=0;
    for(unsigned answer:{0u,1u}) for(unsigned draw=0;draw<4;++draw) {
        TopicProbe visit;
        visit.draws[0x5937c]={4,draw};
        CheckProfileTopic(talk,actor,font,3,0,0x5934b,{answer},visit,{},seen);
        const auto& buttons=visit.options.at(0);
        Check(visit.options.size()==1 && buttons.size()==2 &&
              buttons[0].find(now)!=std::string::npos && buttons[1].find(exact)==0,
              "Inu did not offer the current hour and minute");
        const auto next=hour+3+draw;
        visit.Expect(0x593d8," "+std::to_string(next%24)+"\x8e\x9e");
        wrapped+=next>=24;
    }
    std::cout<<"Inu clock "<<hour<<" minute "<<minute<<" wrapped "<<wrapped<<" answers 8 returned 8\n";
}

void RoboClock(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
               const recovered::PackageView& font,unsigned hour,unsigned minute,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const auto label="\x16"+std::to_string(hour)+"\x16\x8e\x9e\x16"+std::to_string(minute)+"\x16\x95\xaa";
    unsigned answers=0,visits=0;
    auto run=[&](unsigned rank,unsigned topic,const Answers& buttons,TopicProbe& probe,
                 const std::map<unsigned,unsigned>& arms=std::map<unsigned,unsigned>{}) {
        CheckProfileTopic(talk,actor,font,1,rank,topic,buttons,probe,arms,seen);
        probe.Expect(0x56dc7,"\x16"+std::to_string(hour)+"\x16\x8e\x9e");
        Check(probe.options.size()==buttons.size() && probe.options.front().size()==2 &&
              probe.options.front()[1].find(label)==0,"Wrong time on Robo's second button");
        answers+=unsigned(buttons.size());
        ++visits;
    };
    constexpr unsigned directions[]{0xd470,0xde1f,0xde24,0xde2b,0xde30};
    for(unsigned timeAnswer:{0u,1u}) {
        for(unsigned draw=0;draw<4;++draw) {
            const unsigned next=hour+3+draw;
            const auto time=std::to_string(next%24)+"\x8e\x9e";
            TopicProbe tomorrow;
            tomorrow.draws[0x57d93]={4,draw};
            run(1,0x57d4d,{timeAnswer},tomorrow);
            tomorrow.Expect(0x57dfd,time);
            for(unsigned heading=0;heading<5;++heading) for(unsigned reply:{0u,1u}) {
                TopicProbe stars;
                stars.draws[0x57e89]={4,draw};
                stars.draws[0x57e94]={5,heading};
                run(0,0x57e58,{timeAnswer,reply},stars,{{0x57e95,heading+1}});
                const auto prefix=pool.at(next>=24?0xde37:0xde3c)+"\x82\xcc "+time;
                stars.Expect(0x57f5f,prefix+"\x8d\xa0\x82\xc9 "+pool.at(directions[heading]));
                Check(stars.messages.count(0x57f23)==(next>=24) &&
                      stars.messages.count(0x57f42)==(next<24),"Wrong day of the star sighting");
            }
        }
        for(unsigned reply=0;reply<3;++reply) {
            TopicProbe show;
            run(2,0x57bb0,{timeAnswer,reply},show);
            const bool over=hour>20;
            Check(show.messages.count(0x57c10)==!over && show.messages.count(0x57c2b)==over &&
                  show.messages.count(0x57c5e)==!over && show.messages.count(0x57c93)==over &&
                  show.options.back().size()==3 &&
                  show.options.back()[0]==pool.at(over?0xde11:0xddfd),
                  "The fireworks question has the wrong tense");
            Check(show.messages.count(0x57ce0)==(reply==0) &&
                  show.messages.count(0x57d22)==(reply!=0),"Wrong fireworks reply");
        }
        constexpr unsigned sports[]{0x57aa1,0x57a5d,0x57b20,0x57ae9};
        constexpr unsigned marathon[]{0x578f6,0x578a5,0x57980,0x57943};
        const unsigned sport=hour<10?0:hour<15?1:hour<=16?2:3;
        const unsigned race=hour<8?0:hour<=12?1:hour<=14?2:3;
        for(unsigned reply:{0u,1u}) {
            TopicProbe games,runway;
            run(3,0x57a16,{timeAnswer,reply},games);
            run(4,0x57855,{timeAnswer,reply},runway);
            for(unsigned i=0;i<4;++i)
                Check(games.messages.count(sports[i])==(sport==i) &&
                      runway.messages.count(marathon[i])==(race==i),"Wrong sports event for this hour");
            Check(games.messages.count(0x57b8b) && runway.messages.count(0x579f1),
                  "Missing Robo's follow-up on the event");
        }
    }
    std::cout<<"Robo clock "<<hour<<" minute "<<minute<<" answers "<<answers<<" returned "<<visits<<'\n';
}
} // namespace calendar_contact
