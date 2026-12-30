// The last 100 draws are excluded. Look up an entry only in a copy of
// the current pool, then let the ordinary controller consume the rank.
unsigned PlaceRank(const gameplay::RoomTalkState& talk,unsigned topic) {
    const auto& pool=talk.fallback_list();
    for(unsigned rank=0;rank<pool.CandidateCount();++rank) {
        auto check=pool;
        if(check.Consume(rank)==topic) return rank;
    }
    throw std::runtime_error("Place topic still excluded");
}

// Consume the dispatcher's actual exclusion interval. A refusal may
// consume more than one draw before the actor returns.
Counts WaitForRepeat(std::unique_ptr<ReturnedVisit>& state,const recovered::PackageView& font,
                     unsigned species,unsigned topic,unsigned& draws) {
    Counts between;
    draws=0;
    while(draws<100) {
        auto pool=state->talk.fallback_list();
        const auto previous=HistoryCursor(pool);
        const auto count=pool.CandidateCount();
        const auto selected=pool.Consume(0);
        Check(selected!=topic,"Question repeated before its expiry");
        Paths ordinary{Draws::zero,false,false};
        auto returned=std::make_unique<ReturnedVisit>();
        RunPath(state->talk,state->body,font,species,count,0,selected,ordinary,{},between,nullptr,returned.get());
        state=std::move(returned);
        const auto cursor=HistoryCursor(state->talk.fallback_list());
        Check(cursor!=previous,"History did not advance");
        draws+=(cursor+100-previous)%100;
    }
    return between;
}

// The first question sets bit 75 even when the player leaves the editor
// blank. Once the topic returns to the pool it uses one of three greetings.
void CheckToroLottery(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x15f55;
    constexpr unsigned greetings[]{0x9c14,0x9c35,0x9c5f};
    const auto heard=[](const gameplay::RoomTalkState& talk) {
        return bool(talk.ContactHistoryTables()[1].children.at(0).children.at(75/28).word&(1u<<(75%28)));
    };
    Check(!heard(base) && PlaceRank(base,topic)==1041,"Expected the first lottery question");
    auto state=std::make_unique<ReturnedVisit>();
    auto talk=base;
    const auto start=talk_sweep::Track(talk,true);
    Counts totals;
    Paths path{Draws::zero,false,false};
    TopicProbe first;
    first.entries={""};
    RunPath(std::move(talk),actor,font,0,base.fallback_list().CandidateCount(),1041,topic,path,{},totals,
            nullptr,state.get(),&first);
    Check(totals.direct==1 && first.messages.count(0x15f83) && !first.messages.count(0x15fac) &&
          heard(state->talk) && totals.accepted==1 && !state->talk.learned_word_serial() &&
          !state->talk.vocabulary().HasField(163,0) && !first.messages.count(0x160b5),"The first lottery visit was lost");
    RecordProgram(seen,*start);
    unsigned draws=0;
    const auto gap=WaitForRepeat(state,font,0,topic,draws);
    const auto rank=PlaceRank(state->talk,topic);
    Check(draws==100 && gap.runs==99 && gap.retried==1 && gap.direct==98 && heard(state->talk),
          "Wrong interval or lost the lottery flag");
    const std::string choice="\x82\xdd\x82\xb3";
    const auto previous=state->talk.ContactHistoryTables();
    const auto& notes=previous[0].children.at(0).children;
    const auto open=std::find_if(notes.begin(),notes.end(),[](const auto& cell){return cell.text.empty();});
    Check(notes.size()==5,"Invalid note count");
    Check(open==notes.begin()+1,"Wrong first free note after the intervening visits");
    for(unsigned person=0;person<2;++person) for(unsigned greeting=0;greeting<3;++greeting) {
        auto copy=state->talk;
        const auto trace=talk_sweep::Track(copy,true);
        auto after=std::make_unique<ReturnedVisit>();
        Paths replay{Draws::zero,false,false};
        TopicProbe visit;
        // Teach the same spelling as an item of clothing or as a name. The
        // text alone cannot tell the two display fields apart.
        visit.entries={choice};
        replay.quiz_choices=person?Answers{3,19,8,8,4,2,5}:Answers{3,19,2};
        Answers keys(replay.quiz_choices.size());
        if(!person) keys[1]=13;
        visit.draws[0x9c0b]={3,greeting};
        RunPath(std::move(copy),state->body,font,0,state->talk.fallback_list().CandidateCount(),
                rank,topic,replay,keys,totals,nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(words.FindWritten(choice)==163 && words.MatchesPredicate(163,0x4048) &&
              words.FieldText(163,2)==choice && after->talk.learned_word_serial()==1 &&
              words.FieldInt(163,7)==(person?1:8192) && words.HasField(163,13)==bool(person),"Missing lottery purchase or classification");
        const auto bank=after->talk.ContactHistoryTables();
        const auto& cells=bank[0].children.at(0).children;
        const auto& note=cells.at(1);
        for(unsigned i=0;i<notes.size();++i)
            if(i!=1) Check(notes[i].word==cells.at(i).word && notes[i].text==cells.at(i).text,
                              "A different note was overwritten");
        Check(note.word==0x60000000 && note.text.find(choice)!=std::string::npos,
              "Missing purchase note");
        Check(visit.draws.at(0x9c0b).used==1 && visit.messages.count(greetings[greeting]) &&
              !visit.messages.count(0x15f83) && visit.messages.count(0x15fac) && heard(after->talk),
              "Wrong lottery greeting");
        for(const auto pc:{0x160b5,0x1610c}) {
            visit.Expect(pc,choice);
            Check(!visit.operands.at(pc).empty(),"Missing purchase word");
            const auto& row=visit.operands.at(pc).back();
            Check(row.local==2 && row.row==163 && row.field==(person?13u:1u),"Wrong purchase word in reply");
        }
        RecordProgram(seen,*trace);
    }
    Check(totals.direct==7 && totals.accepted==31,"Incomplete lottery replies");
    std::cout<<"Toro lottery greetings 3 draws "<<draws<<" gap returns "<<gap.runs
             <<" retries "<<gap.retried<<" slot 1 notes 6 answers "<<totals.accepted
             <<" returned "<<totals.direct<<std::endl;
}

gameplay::RoomEventSelection TakeDeferred(gameplay::RoomTalkState& talk,unsigned topic,unsigned rank) {
    const auto pending=talk.TakeTopicEnqueues();
    Check(pending==std::vector<std::optional<unsigned>>{topic},"Missing queued question");
    gameplay::RoomPendingTopics queue;
    queue.Enqueue(pending.front());
    gameplay::RoomEventSelection request;
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+rank,1,"Deferred question");
    for(unsigned attempt=0;!request.topic_pc && attempt<500;++attempt) request.topic_pc=queue.Pop(rng);
    Check(request.topic_pc==topic && !queue.Pop(rng),"Question did not leave the queue");
    request.queued=true;
    return request;
}

// Kaeru queued the restaurant procedure before returning control.
// A free lesson can reuse the deleted row before the next ordinary contact.
void CheckDeferredRestaurant(const ReturnedVisit& original,const recovered::PackageView& font,
                             unsigned topic,const std::string& old_shop,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(original);
    gameplay::RoomPendingTopics queue;
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(3,1,"Deferred restaurant after memo deletion");
    const auto finish=[&] {
        auto& talk=state->talk;
        const auto deferred=talk.TakeTopicEnqueues();
        Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
              deferred==std::vector<std::optional<unsigned>>{topic},"Missing restaurant callback");
        queue.Enqueue(deferred.front());
        talk.vocabulary().BeginConversation();
    };
    const auto select=[&] {
        gameplay::RoomEventSelection request;
        request.topic_pc=queue.Pop(draws);
        Check(request.topic_pc==topic && !queue.Pop(draws),"Wrong or repeated restaurant callback");
        request.queued=true;
        return request;
    };
    finish();
    auto& words=state->talk.vocabulary();
    gameplay::RoomNotebook memo;
    const auto press=[&](unsigned key) { memo.Step(0); memo.Step(key); };
    memo.Open(words,0);
    press(0x80);
    Check(memo.list_ready() && memo.tab()==13 && memo.count()==1 &&
          memo.selected_item()->row==163 && !memo.selected_item()->protected_word,
          "The queued restaurant is not deletable");
    press(0x2000);
    for(unsigned i=0;i<30 && !memo.actions_ready();++i) memo.Step(0);
    Check(memo.actions_ready() && memo.action_count()==3,"Missing restaurant delete action");
    press(0x40);
    press(0x2000);
    for(unsigned i=0;i<60 && memo.active_delete_choice()<0;++i) memo.Step(0);
    Check(memo.active_delete_choice()==0,"No restaurant deletion confirmation");
    press(0x2000);
    for(unsigned i=0;i<60 && !memo.deletion_pending();++i) memo.Step(0);
    Check(memo.deletion_pending(),"Restaurant deletion did not reach the dictionary");
    memo.FinishDeletion(words);
    press(0x4000);
    memo.Step(0);
    Check(!memo.visible() && !words.HasField(163,0) && words.FindWritten(old_shop)<0,
          "The deleted restaurant survived in the notebook");

    const std::string garment="\x82\xc8",new_shop="\x82\xc9\x82\xab";
    // The copy initially shares the first visit's observer.
    talk_sweep::Track(state->talk,false);
    capacity_test::Lesson(state->talk,state->body,font,1,163,false,14,nullptr,garment);
    words.BeginConversation();
    Check(words.FindWritten(garment)==163 && words.FieldInt(163,7)==8192 &&
          !words.CountMatches(0x7113) && state->talk.learned_word_serial()==2 &&
          state->talk.TakeTopicEnqueues().empty(),"Replacement unexpectedly qualified as a restaurant");

    Counts counts;
    const auto resume=[&](TopicProbe& probe,Answers options,Answers replies) {
        const auto request=select();
        const auto trace=talk_sweep::Track(state->talk,true);
        Paths path{Draws::zero,false,true};
        path.quiz_choices=std::move(options);
        RunPath(state->talk,state->body,font,4,0,0,topic,path,std::move(replies),
                counts,&request,state.get(),&probe);
        RecordProgram(seen,*trace);
    };
    TopicProbe teach;
    teach.entries={new_shop};
    teach.expected_reservation=164;
    resume(teach,{3,2,5},{0,0,0});
    finish();
    Check(teach.observed_reservations==1 && !teach.messages.count(0x43966) &&
          words.FindWritten(new_shop)==164 && words.MatchesPredicate(164,0x7113),
          "Kaeru rated the reused slot instead of asking for a new restaurant");
    TopicProbe rate;
    rate.draws[0x92a4]={1,0,0,talk_sweep::Kind::lookup};
    resume(rate,{2},{1});
    for(unsigned line:{0x43966u,0x43a65u}) {
        rate.Expect(line,new_shop);
        const auto& names=rate.operands.at(line);
        Check(names.size()==1 && names[0].row==164 && names[0].local==1 && names[0].field==1,
              "The restaurant answer used a stale dictionary entry");
    }
    Check(counts.direct==2 && counts.accepted==4 && rate.draws.at(0x92a4).used==1 &&
          words.FieldInt(164,8)==0x160 && words.FindWritten(garment)==163 &&
          words.FieldInt(163,8)==8 && words.FindWritten(old_shop)<0 &&
          state->talk.learned_word_serial()==3 && state->talk.TakeTopicEnqueues().empty(),
          "The new restaurant rating changed a different word or queued a third visit");
}

// A restaurant rating is stored on the word. Revisit the question after
// the normal exclusion interval and check the lookup selected by that rating.
void CheckKaeruRestaurant(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                          const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x437b8,rank=138;
    const std::string shop="\x82\xdd\x82\xb3";
    Counts totals;
    auto talk=base;
    const auto initial=talk_sweep::Track(talk,true);
    auto student=std::make_unique<ReturnedVisit>();
    TopicProbe entry;
    entry.entries={shop};
    Paths lesson{Draws::zero,false,false};
    lesson.quiz_choices={3,2,5};
    RunPath(std::move(talk),actor,font,4,base.fallback_list().CandidateCount(),rank,
            topic,lesson,{0,0,0},totals,nullptr,student.get(),&entry);
    const auto& learned=student->talk.vocabulary();
    Check(!base.vocabulary().CountMatches(0x7113) && learned.FindWritten(shop)==163 &&
          learned.FieldInt(163,7)==64 && learned.FieldInt(163,8)==0x120 &&
          learned.MatchesPredicate(163,0x7113) && !entry.messages.count(0x43966),
          "Wrong restaurant lesson");
    CheckDeferredRestaurant(*student,font,topic,shop,seen);
    const auto request=TakeDeferred(student->talk,topic,rank);
    RecordProgram(seen,*initial);
    for(unsigned bad=0;bad<2;++bad) {
        auto replay=student->talk;
        replay.vocabulary().BeginConversation();
        const auto trace=talk_sweep::Track(replay,true);
        Paths classify{Draws::zero,false,true};
        classify.quiz_choices={2};
        TopicProbe ask;
        auto state=std::make_unique<ReturnedVisit>();
        RunPath(std::move(replay),student->body,font,4,0,0,topic,classify,{bad},
                totals,&request,state.get(),&ask);
        ask.Expect(0x43966,shop);
        const int flags=0x120 | (bad?0x40:0x80);
        Check(state->talk.vocabulary().FieldInt(163,8)==flags &&
              ask.messages.count(bad?0x43a65:0x43a00) &&
              state->talk.TakeTopicEnqueues().empty(),"Wrong restaurant rating");
        RecordProgram(seen,*trace);

        unsigned draws=0;
        const auto gap=WaitForRepeat(state,font,4,topic,draws);
        const auto position=PlaceRank(state->talk,topic);
        Check(draws==100 && gap.runs==99 && gap.retried==1 && gap.direct==98,
              "Wrong restaurant repeat interval");
        state->talk.vocabulary().BeginConversation();
        const auto later=talk_sweep::Track(state->talk,true);
        Paths again{Draws::zero,false,false};
        TopicProbe visit;
        auto done=std::make_unique<ReturnedVisit>();
        RunPath(state->talk,state->body,font,4,state->talk.fallback_list().CandidateCount(),position,
                topic,again,{},totals,nullptr,done.get(),&visit);
        const auto place=bad?0x4382eu:0x438c8u;
        const auto reaction=bad?0x43883u:0x4391bu;
        const auto& fields=visit.operands.at(place);
        visit.Expect(place,shop);
        Check(fields.size()==1 && fields.front().row==163 && fields.front().field==1 &&
              fields.front().local==1 && visit.messages.count(reaction) &&
              !visit.messages.count(bad?0x4391b:0x43883) && visit.options.empty() &&
              !visit.messages.count(0x43966) && done->talk.learned_word_serial()==1 &&
              done->talk.vocabulary().FieldInt(163,8)==flags,
              "Kaeru forgot the restaurant or its rating");
        const auto& extra=visit.operands.at(reaction);
        Check(extra.size()==1 && extra.front().field==1 && extra.front().row==(bad?134:1) &&
              extra.front().local==(bad?3:4),"Wrong follow-up after the restaurant rating");
        visit.Expect(reaction,std::string(done->talk.vocabulary().FieldText(extra.front().row,1)));
        RecordProgram(seen,*later);
    }
    Check(totals.direct==5 && totals.accepted==5,"Incomplete restaurant conversations");
    std::cout<<"Kaeru restaurant ratings 2 draws 200 revisits 2 answers "<<totals.accepted
             <<" returned "<<totals.direct<<std::endl;
}

// An entertainer or a TV show starts with an editor. The question comes
// back through the queue once the answer is available in the vocabulary.
void CheckKaeruShows(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned phrases[]{0xa665,0xa69e,0xa6c5,0xa70c,0xa732,0xa759};
    const std::string choice="\x82\xdd\x82\xb3";
    Counts totals;
    for(unsigned show=0;show<2;++show) {
        const auto rank=show?277u:278u,topic=show?0x313abu:0x31203u;
        auto talk=base;
        const auto start=talk_sweep::Track(talk,true);
        Paths lesson{Draws::zero,false,false};
        lesson.quiz_choices=show?Answers{3,2,3}:Answers{3,8,4,2,5};
        TopicProbe entry;
        entry.entries={choice};
        auto student=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),actor,font,4,base.fallback_list().CandidateCount(),rank,topic,lesson,
                Answers(lesson.quiz_choices.size()),totals,nullptr,student.get(),&entry);
        const auto& words=student->talk.vocabulary();
        Check(student->talk.learned_word_serial()==1 && words.FindWritten(choice)==163 &&
              words.FieldInt(163,7)==(show?2:1) && words.FieldInt(163,8)==(show?2:66) &&
              words.MatchesPredicate(163,show?0x5be0:0x5bb9) &&
              !entry.messages.count(show?0x31428:0x3128f),"Missing Kaeru lesson");
        const auto request=TakeDeferred(student->talk,topic,rank);
        RecordProgram(seen,*start);
        for(unsigned phrase=0;phrase<std::size(phrases);++phrase) for(unsigned answer=0;answer<=show;++answer) {
            auto replay=student->talk;
            replay.vocabulary().BeginConversation();
            const auto trace=talk_sweep::Track(replay,true);
            TopicProbe visit;
            visit.draws[0xa647]={6,phrase};
            Paths queued{Draws::zero,false,true};
            if(show) queued.quiz_choices={2};
            auto after=std::make_unique<ReturnedVisit>();
            RunPath(std::move(replay),student->body,font,4,0,0,topic,queued,show?Answers{answer}:Answers{},
                    totals,&request,after.get(),&visit);
            const auto announcement=show?0x3149cu:0x3128fu;
            Check(after->talk.learned_word_serial()==1 && after->talk.TakeTopicEnqueues().empty() &&
                  visit.draws.at(0xa647).used==1 && visit.messages.count(announcement) &&
                  std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& item) {
                      return item.site==phrases[phrase] && item.opcode==0x8e;
                  }),"Wrong Kaeru program title");
            for(const auto pc:show?std::vector<unsigned>{0x31428,0x314bb,0x31532}:
                                   std::vector<unsigned>{0x312bb,0x312df}) {
                visit.Expect(pc,choice);
                const auto& fields=visit.operands.at(pc);
                Check(!fields.empty() && fields[0].row==163 && fields[0].local==1 &&
                      fields[0].field==(words.HasField(163,13)?13u:1u),"Wrong name in Kaeru TV reply");
            }
            RecordProgram(seen,*trace);
        }
    }
    Check(totals.direct==20 && totals.accepted==20,"Missing Kaeru answers");
    std::cout<<"Kaeru TV lessons 2 titles 6 followups 18 names 48 answers "<<totals.accepted
             <<" returned "<<totals.direct<<std::endl;
}

// Asking about a neighborhood may first teach two missing words. Save
// each reply on its own return before taking the next queued question.
void CheckKaeruNeighborhood(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                            const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x45708,rank=123;
    const std::string saying="\x82\xdd\x82\xb3",town="\x82\xca\x82\xcc",dish="\x82\xc8\x82\xe7";
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    Counts totals;
    constexpr unsigned food=0x49edc;
    // A town returned by the word selector must bypass the place editor.
    // Ask with no previous lesson as well, including both ways to decline.
    const auto specialty=[&](const ReturnedVisit& before,bool known,unsigned stop) {
        auto talk=before.talk;
        talk.vocabulary().BeginConversation();
        const auto follow=talk_sweep::Track(talk,true);
        Paths local{Draws::zero,false,false};
        TopicProbe visit;
        if(!known) {
            local.quiz_choices=stop?Answers{2,2,5}:Answers{2};
            if(stop) visit.entries.push_back(town);
        }
        if(stop) local.quiz_choices.push_back(2);
        if(stop==2) {
            local.quiz_choices.insert(local.quiz_choices.end(),{4,2});
            visit.entries.push_back(dish);
        }
        Answers answers(local.quiz_choices.size());
        if(stop!=2) answers.back()=1;
        auto done=std::make_unique<ReturnedVisit>();
        RunPath(talk,before.body,font,4,talk.fallback_list().CandidateCount(),
                PlaceRank(talk,food),food,local,answers,totals,nullptr,done.get(),&visit);
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const auto& words=done->talk.vocabulary();
        const unsigned registrations=(known?2u:unsigned(stop>0))+unsigned(stop==2);
        Check(done->talk.learned_word_serial()==registrations && !words.HasField(163+registrations,0) &&
              visit.messages.count(0x49f0f)==unsigned(!known) &&
              std::count_if(follow->program.begin(),follow->program.end(),[&](const auto& item) {
                  return item.site==0x49efd && item.opcode==0x12 &&
                         item.outcome==(known?Outcome::jump:Outcome::fallthrough);
              })==1,"Incorrect handling of an existing place");
        if(stop) {
            const int place=known?164:163;
            Check(words.FindWritten(town)==place && words.FieldInt(place,7)==64 &&
                  words.FieldInt(place,8)==(known?before.talk.vocabulary().FieldInt(place,8):288),
                  "Missing town or changed classification");
            visit.Expect(0x4a00b,town);
            if(stop==2) {
                Check(words.FindWritten(dish)==place+1 && words.FieldInt(place+1,7)==128,
                      "Missing regional dish");
                visit.Expect(0x4a0f1,dish);
                visit.Expect(0x4a0f1,town);
            } else {
                visit.Expect(0x4a135,town);
                Check(!visit.messages.count(0x4a0f1),"Unexpected dish after declining");
            }
        } else Check(visit.messages.count(0x49fcf) && !visit.messages.count(0x4a00b),
                     "Missing refusal to name a town");
        RecordProgram(seen,*follow);
    };
    for(unsigned stop=0;stop<3;++stop) specialty(*state,false,stop);
    for(unsigned lesson=0;lesson<2;++lesson) {
        gameplay::RoomEventSelection request;
        if(lesson) {
            request=TakeDeferred(state->talk,topic,rank);
            state->talk.vocabulary().BeginConversation();
        }
        TopicProbe visit;
        visit.entries={lesson?town:saying};
        const auto trace=talk_sweep::Track(state->talk,true);
        Paths path{Draws::zero,false,bool(lesson)};
        path.quiz_choices=lesson?Answers{3,2,5}:Answers{3,5,5,2,5};
        auto after=std::make_unique<ReturnedVisit>();
        RunPath(state->talk,state->body,font,4,base.fallback_list().CandidateCount(),rank,topic,path,
                Answers(path.quiz_choices.size()),totals,lesson?&request:nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(after->talk.learned_word_serial()==1+lesson && words.FindWritten(saying)==163 &&
              words.FieldInt(163,7)==32768 && words.FieldInt(163,8)==24 &&
              (!lesson || (words.FindWritten(town)==164 && words.FieldInt(164,7)==64 &&
                           words.FieldInt(164,8)==512)) && !visit.messages.count(0x45822),
              "Missing saying or neighborhood");
        state=std::move(after);
        RecordProgram(seen,*trace);
    }
    const auto request=TakeDeferred(state->talk,topic,rank);
    for(unsigned quiet=0;quiet<2;++quiet) {
        auto talk=state->talk;
        talk.vocabulary().BeginConversation();
        const auto trace=talk_sweep::Track(talk,true);
        Paths classify{Draws::zero,false,true};
        classify.quiz_choices={2};
        TopicProbe ask;
        auto known=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),state->body,font,4,0,0,topic,classify,{quiet},totals,&request,known.get(),&ask);
        const auto& words=known->talk.vocabulary();
        const int flags=512+(quiet?128:64);
        ask.Expect(0x45822,town);
        Check(words.FieldInt(164,8)==flags && ask.messages.count(quiet?0x459e1:0x4590f) &&
              known->talk.TakeTopicEnqueues().empty(),"Wrong description of the neighborhood");
        RecordProgram(seen,*trace);

        auto next=std::make_unique<ReturnedVisit>(*known);
        unsigned draws=0;
        const auto gap=WaitForRepeat(next,font,4,topic,draws);
        const auto position=PlaceRank(next->talk,topic);
        Check(draws==100 && gap.runs==99 && gap.retried==1 && gap.direct==98,
              "Wrong neighborhood exclusion interval");
        next->talk.vocabulary().BeginConversation();
        const auto later=talk_sweep::Track(next->talk,true);
        Paths again{Draws::zero,false,false};
        TopicProbe replay;
        replay.draws[0x45773]={3,1}; // Keep the learned saying in local 1.
        auto returned=std::make_unique<ReturnedVisit>();
        RunPath(next->talk,next->body,font,4,next->talk.fallback_list().CandidateCount(),position,
                topic,again,{},totals,nullptr,returned.get(),&replay);
        replay.Expect(0x45a08,town);
        if(!quiet) replay.Expect(0x45ab5,saying);
        Check(replay.draws.at(0x45773).used==1 && replay.options.empty() && replay.messages.count(quiet?0x45bc0:0x45ab5),
              "The classified neighborhood was not recognized");
        RecordProgram(seen,*later);

        specialty(*known,true,1);
        specialty(*known,true,2);
    }
    Check(totals.direct==13 && totals.accepted==29,"Incomplete Kaeru neighborhood visits");
    std::cout<<"Kaeru area lessons 2 queued 2 classified 2 revisits 2 new 3 known 4 dishes 3 answers "
             <<totals.accepted<<" returned "<<totals.direct<<std::endl;
}

// Start with two places the player has already classified. Reuse the
// city, then teach a show, a job and an activity one at a time.
void CheckKaeruNeighbors(const ReturnedVisit& places,const recovered::PackageView& font,
                         int city,ObservedProgram& seen) {
    constexpr unsigned topic=0x16cdb;
    struct Part { unsigned site,local,filter,literal; };
    constexpr Part parts[]{
        {0x16dc1,3,0x40ee,0xb7ce},{0x16dd8,4,0x40fa,0xb7d7},{0x16e78,5,0x4106,0xb7e0}
    };
    auto state=std::make_unique<ReturnedVisit>(places);
    const auto intro=talk_sweep::Track(state->talk,true);
    const auto& words=state->talk.vocabulary();
    const auto& pool=talk_sweep::ReadSpeech(state->talk).pool;
    Check(words.MatchesPredicate(city,0x40df) && words.CountMatches(0x40df)==1,
          "The neighbor question needs the classified city");
    const Answers lessons[]{{10,1,1,0},{2,0,0,0,0},{5,1,2}};
    unsigned answers=0,learned=0;
    for(unsigned count=0;count<=3;++count) {
        if(count) {
            const auto& recipe=lessons[count-1];
            answers+=capacity_test::Lesson(state->talk,state->body,font,1+count,164+count,false,
                                           recipe.front()+1,&recipe);
        }
        TopicProbe visit;
        CheckProfileTopic(state->talk,state->body,font,4,PlaceRank(state->talk,topic),topic,{},visit,{},seen);
        const auto& origin=visit.operands.at(0x16d94);
        visit.Expect(0x16d94,std::string(words.FieldText(city,1)));
        Check(origin.size()==1 && origin.front().row==city && origin.front().field==1 &&
              origin.front().local==1 && visit.messages.count(0x16ece),"Missing city or final reply");
        for(unsigned n=0;n<3;++n) {
            const auto& part=parts[n];
            const auto& used=visit.operands.at(part.site);
            if(used.empty()) {
                Check(n>=count && !words.CountMatches(part.filter),"Missing eligible neighbor word");
                visit.Expect(part.site,pool.at(part.literal));
            } else {
                const auto& word=used.front();
                // The player-taught occupation is addressed by its display name.
                const int field=n==1 && n<count?13:1;
                Check(used.size()==1 && word.local==part.local && word.field==field &&
                      words.MatchesPredicate(word.row,part.filter),"Unexpected neighbor word or field");
                visit.Expect(part.site,std::string(words.FieldText(word.row,field)));
                if(n<count) {
                    Check(word.row==int(165+n),"The new neighbor word was not used");
                    ++learned;
                } else Check(word.row<163,"Expected an original neighbor word");
            }
        }
    }
    Check(learned==6,"Missing learned neighbor word");
    RecordProgram(seen,*intro);
    std::cout<<"Kaeru neighbors city "<<city<<" answers "<<answers<<" learned "<<learned
             <<" returned 4"<<std::endl;
}

// Teach two places, classify them in the city/country conversation,
// then carry the returned actor and dictionary to three fresh comparisons.
void CheckKaeruPlaces(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned question=0x1445c;
    struct Comparison {
        unsigned rank,topic,city,country,city_pc,country_pc;
    };
    constexpr Comparison comparisons[]{
        {535,0x151e9,0x3e5a,0x3e75,0x152df,0x1536c},
        {531,0x15c39,0x3f6e,0x3f83,0x15d4e,0x15e0d},
        {530,0x15ec6,0x3faa,0x3fc5,0x15fd1,0x1606a},
    };
    for(unsigned reverse:{0u,1u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto intro=talk_sweep::Track(state->talk,true);
        unsigned taught=0;
        for(unsigned n=0;n<2;++n) {
            taught+=capacity_test::Lesson(state->talk,state->body,font,n,163+n,false,7);
            const auto& words=state->talk.vocabulary();
            Check(words.FieldInt(163+n,7)==64 && words.FieldInt(163+n,8)==32,
                  "The place already had an urban or rural classification");
        }
        Check(taught==10,"Missing place lesson answers");
        RepeatForTraits(state->talk,state->body,font,4,2,1);
        RecordProgram(seen,*intro);
        Counts totals;
        for(unsigned n=0;n<2;++n) {
            const unsigned choice=n^reverse;
            const auto trace=talk_sweep::Track(state->talk,true);
            Paths path{Draws::zero,false,false};
            TopicProbe visit;
            visit.draws[0x92a4]={2,n,0,talk_sweep::Kind::lookup};
            auto next=std::make_unique<ReturnedVisit>();
            RunPath(state->talk,state->body,font,4,state->talk.fallback_list().CandidateCount(),
                    PlaceRank(state->talk,question),question,path,{choice},totals,nullptr,next.get(),&visit);
            const auto& name=visit.operands.at(0x144bd);
            const auto& words=next->talk.vocabulary();
            Check(visit.draws.at(0x92a4).used==1 &&
                  name.size()==1 && name[0].field==1 && name[0].row==int(163+n) &&
                  visit.options.size()==1 && visit.options[0].size()==2 &&
                  visit.messages.count(choice?0x14685:0x145b7) &&
                  words.FieldInt(163+n,8)==(choice?160:96),"Wrong place or city/country answer");
            state=std::move(next);
            RecordProgram(seen,*trace);
            if(!n) {
                unsigned draws=0;
                const auto between=WaitForRepeat(state,font,4,question,draws);
                Check(draws==100 && between.runs==99 && between.retried==1 && between.direct==98,
                      "Incomplete interval between classifications");
                std::cout<<"Kaeru gap draws "<<draws<<" returns "<<between.runs<<" retries "<<between.retried<<'\n';
            }
        }
        const auto& words=state->talk.vocabulary();
        const int city=163+reverse,country=164-reverse;
        Check(totals.direct==2 && totals.accepted==2 && words.FieldText(city,1)!=words.FieldText(country,1),
              "Missing pair of separate places");
        unsigned returned=0;
        for(const auto& item:comparisons) {
            Check(words.MatchesPredicate(city,item.city) && !words.MatchesPredicate(city,item.country) &&
                  words.MatchesPredicate(country,item.country) && !words.MatchesPredicate(country,item.city),
                  "Missing or overlapping place predicates");
            TopicProbe visit;
            auto original=base.fallback_list();
            Check(original.Consume(item.rank)==item.topic,"Wrong initial comparison rank");
            CheckProfileTopic(state->talk,state->body,font,4,PlaceRank(state->talk,item.topic),
                              item.topic,{},visit,{},seen);
            const auto expect=[&](unsigned site,int row,unsigned local) {
                visit.Expect(site,std::string(words.FieldText(row,1)));
                const auto& fields=visit.operands.at(site);
                Check(std::count_if(fields.begin(),fields.end(),[&](const auto& operand) {
                    return operand.row==row && operand.local==local && operand.field==1;
                })==1,"Kaeru confused the two places");
            };
            expect(item.city_pc,city,1);
            expect(item.country_pc,country,4);
            ++returned;
        }
        std::cout<<"Kaeru places city "<<city<<" country "<<country<<" lesson answers "<<taught
                 <<" classifications "<<totals.direct<<" comparisons "<<returned<<'\n';
        CheckKaeruNeighbors(*state,font,city,seen);
    }
}
