// Start the conversations from entries selected by the first-day
// calendar. Do not copy the resulting flags into another vocabulary.
namespace first_day {
struct Interview {
    unsigned speaker, marriage, school, work, total;
};
std::unique_ptr<ReturnedVisit> Survey(const std::filesystem::path& dir,
                                      const recovered::PackageView& font,
                                      const gameplay::RoomTalkState& base,
                                      const gameplay::ColdRoomActor& actor,
                                      Interview questions,bool working,bool married,
                                      ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    const auto id=questions.speaker;
    gameplay::RoomTopicTable table;
    std::string error;
    if(!table.Load(dir,gameplay::RoomTopicTable::Actor(id),0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+id,1,"First day relationship and occupation questions");
    std::set<unsigned> selected;
    Counts totals;
    const auto trace=talk_sweep::Track(state->talk,true);
    const auto flags=[&](){return unsigned(state->talk.vocabulary().FieldInt(600,9));};
    Check(!(flags()&0xfc0200u),"Player information was already supplied");
    for(unsigned n=0;n<questions.total;++n) {
        const auto next=table.Select(1,false,rng);
        Check(next.topic_pc && next.selected_row,"No first day callback");
        const auto pc=*next.topic_pc;
        Check(selected.insert(pc).second,"Repeated first day callback");
        Answers prefix;
        if(pc==questions.marriage) prefix={unsigned(!married)};
        if(pc==questions.school) prefix={unsigned(working)};
        if(pc==questions.work) prefix={working?0u:2u};
        Paths path{Draws::zero,false,true};
        RunPath(state->talk,state->body,font,id,0,*next.selected_row,pc,path,prefix,totals,nullptr,state.get());
    }
    Check(!table.Select(1,false,rng).topic_pc && totals.direct==questions.total &&
          selected.count(questions.marriage) && selected.count(questions.school) &&
          selected.count(questions.work),"Missing first day interview");
    Check((flags()&0xfc0200u)==((working?0x600200u:0x900000u)|(married?0x40000u:0x80000u)),
          "Wrong relationship, school or work flags");
    RecordProgram(seen,*trace);
    return state;
}

void Toro(const std::filesystem::path& dir,const recovered::PackageView& font,
          const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    // The existing first-day room starts at noon. Select the hourly child
    // through the real table, then replay each answer from the interview.
    gameplay::RoomTopicTable hourly;
    std::string error;
    if(!hourly.Load(dir,gameplay::RoomTopicTable::Actor::toro,0,error))
        throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(1,1,"Toro noon question");
    const auto noon=hourly.Select(100+12/3,false,draws);
    Check(noon.selected_row==72 && noon.topic_pc==0x83947 && !noon.queued && !noon.progress_on_success,
          "Wrong Toro noon question");
    unsigned visits=0;
    for(bool works:{false,true}) for(bool married:{false,true}) {
        auto after=Survey(dir,font,base,actor,{0,0x11b51,0x11b96,0x11c39,18},works,married,seen);
        for(unsigned answer:{0u,1u}) {
            if(!married) {
                auto talk=std::make_unique<gameplay::RoomTalkState>(after->talk);
                const auto trace=talk_sweep::Track(*talk,true);
                TopicProbe question;
                Counts totals;
                Paths path{Draws::zero,false,true};
                RunPath(std::move(*talk),after->body,font,0,0,*noon.selected_row,*noon.topic_pc,
                        path,{answer},totals,&noon,nullptr,&question);
                Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
                      question.options.size()==1 && question.options.front().size()==2 &&
                      question.options.front()[0]==pool.at(works?0x108f3:0x1090c) &&
                      question.options.front()[1]==pool.at(0x108fa),
                      "Toro ignored the player's work or school answer at noon");
                if(!answer) question.Expect(0x83a40,pool.at(works?0x10901:0x10913));
                const unsigned first=works?0x83984:0x839b3, last=works?0x8399c:0x839cb;
                Check(question.messages.count(0x83a63)==unsigned(!answer) &&
                      question.messages.count(0x83aaf)==answer &&
                      std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                          return step.site>=first && step.site<=last;
                      })==10 && std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                          return step.site==0x83ad0 && step.opcode==0x31;
                      }),"Toro missed the noon answer branch or its return");
                RecordProgram(seen,*trace);
            }
            TopicProbe skipped;
            CheckProfileTopic(after->talk,after->body,font,0,971,0x1eba6,{answer},skipped,{},seen);
            skipped.Expect(0x1ec04,pool.at(works?0x9455:0x82cd));
            skipped.Expect(answer?0x1ecfb:0x1ec6d,pool.at(works?0x9455:0x82cd));
            TopicProbe quarrel;
            CheckProfileTopic(after->talk,after->body,font,0,222,0x63999,{answer},quarrel,{},seen);
            for(unsigned line:{0x63a73u,0x63aa5u})
                quarrel.Expect(line,pool.at(married?0x9f82:0x9414));
            visits+=2;
        }
    }
    std::cout<<"First day Toro profiles 4 callbacks 72 returned "<<visits<<'\n';
}

void Usagi(const std::filesystem::path& dir,const recovered::PackageView& font,
           const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,ObservedProgram& seen) {
    unsigned questions=0;
    for(bool works:{false,true}) {
        auto after=Survey(dir,font,base,actor,{2,0x12124,0x12169,0x1220c,20},works,false,seen);
        const auto subject=[&](unsigned rank,unsigned pc,unsigned answer,unsigned present,unsigned past) {
            TopicProbe test;
            CheckProfileTopic(after->talk,after->body,font,2,rank,pc,{answer},test,{},seen);
            Check(test.messages.count(present)==unsigned(!works) && test.messages.count(past)==unsigned(works),
                  "Wrong school or work question from Usagi");
            ++questions;
        };
        subject(478,0x1570c,0,0x1575c,0x15787);
        subject(477,0x15ba3,0,0x15bf3,0x15c20);
        subject(475,0x16340,2,0x164b7,0x1645f);
        TopicProbe trip;
        CheckProfileTopic(after->talk,after->body,font,2,178,0x3b331,{1},trip,{},seen);
        for(unsigned pc:{0x3b388u,0x3b4a3u}) trip.Expect(pc,works?"\x8e\x64\x8e\x96":"\x8a\x77\x8d\x5a");
        ++questions;
    }
    std::cout<<"First day Usagi profiles 2 callbacks 40 returned "<<questions<<'\n';
}

void Inu(const std::filesystem::path& dir,const recovered::PackageView& font,
         const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,ObservedProgram& seen) {
    unsigned questions=0;
    for(bool works:{false,true}) for(bool married:{false,true}) {
        auto after=Survey(dir,font,base,actor,{3,0x12b5b,0x12ba0,0x12c43,19},works,married,seen);
        const auto subject=[&](unsigned rank,unsigned pc,unsigned answer,bool first,unsigned yes,unsigned no) {
            TopicProbe test;
            CheckProfileTopic(after->talk,after->body,font,3,rank,pc,{answer},test,{},seen);
            Check(test.messages.count(yes)==unsigned(first) && test.messages.count(no)==unsigned(!first),
                  "Wrong school, job or marriage reply from Inu");
            ++questions;
        };
        subject(365,0x23c4d,1,married,0x23edc,0x23ef4);
        subject(354,0x25b87,0,!works,0x25bc7,0x25bef);
        subject(350,0x2694d,0,!works,0x269d9,0x26a00);
        subject(251,0x33bc4,1,works,0x33de3,0x33def);
        TopicProbe snack;
        CheckProfileTopic(after->talk,after->body,font,3,233,0x366e4,{1},snack,{},seen);
        snack.Expect(0x3671a,works?"\x8e\x64\x8e\x96":"\x95\xd7\x8b\xad");
        ++questions;
    }
    std::cout<<"First day Inu profiles 4 callbacks 76 returned "<<questions<<'\n';
}

// An existing activity has to pass the predicate on the way back
// from the editor. Verify the inserted word, not just the topic.
void InuBreaks(const std::filesystem::path& dir,const recovered::PackageView& font,
               const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,ObservedProgram& seen) {
    unsigned used=0;
    for(bool works:{false,true}) {
        auto after=Survey(dir,font,base,actor,{3,0x12b5b,0x12ba0,0x12c43,19},works,false,seen);
        const Answers answers{5,1,0,0,0,0};
        capacity_test::Lesson(after->talk,after->body,font,0,163,false,6,&answers);
        RepeatForTraits(after->talk,after->body,font,3,1,1,TraitPolicy::roles,"Break traits");
        const auto& words=after->talk.vocabulary();
        Check(words.MatchesPredicate(163,0x5ea7) && words.MatchesPredicate(163,0x5ec2),
              "Missing both traits for Inu's free time questions");
        for(unsigned rank:{250u,251u}) {
            const bool rest=rank==251;
            auto talk=after->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            const auto pc=pool.Consume(rank);
            Check(pc==(rest?0x33bc4u:0x33e1bu),"Wrong free time question");
            TopicProbe test;
            test.entries={std::string(words.FieldText(163,1))};
            Counts totals;
            Paths path{Draws::zero,false,false};
            RunPath(std::move(talk),after->body,font,3,count,rank,pc,path,{0},totals,nullptr,nullptr,&test);
            Check(totals.direct==1 && totals.accepted==1,"Missing answer on return from Inu's editor");
            const auto job=rest?0x33c9au:0x33f17u;
            const auto study=rest?0x33ca6u:0x33f0du;
            Check(test.messages.count(job)==unsigned(works) && test.messages.count(study)==unsigned(!works),
                  "Wrong activity after the first day interview");
            const auto line=rest?0x33d13u:0x33f6eu;
            test.Expect(line,test.entries.front());
            Check(!test.operands.at(line).empty(),"Missing activity operand");
            const auto& use=test.operands.at(line).back();
            Check(use.row==163 && use.field==1,"Inu used a different activity");
            RecordProgram(seen,*trace);
            ++used;
        }
    }
    std::cout<<"Inu free time profiles 2 callbacks 38 returned "<<used<<'\n';
}
} // namespace first_day
