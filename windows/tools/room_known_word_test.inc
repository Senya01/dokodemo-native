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

// These two topics prefer positive words but accept others in the
// same class. Repeat the original spellings until the preference is empty.
void StartingPreference(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& body=state->body;
    auto& words=talk.vocabulary();
    const unsigned primary=species?0x8bbf:0x4fc2, extra=species?0x8bc5:0x4fc8;
    const unsigned topic=species?0x41a4a:0x22f6e, draw=species?0x41a5b:0x22f7f;
    Check(PlaceRank(talk,topic)==(species?186u:938u),"Wrong starting preference topic");
    words.BeginConversation();
    if(!species) {
        // The cold saying lookup can leave secondary marks in field 17.
        // A successful ordinary draw clears them before the comparison.
        Paths path{Draws::zero,false,false};
        Counts warm;
        RunPath(talk,body,font,0,talk.fallback_list().CandidateCount(),914,0x254d0,
                path,{0},warm,nullptr,state.get());
        Check(warm.direct==1,"Missing first ordinary draw before the rating comparison");
    }
    words.BeginConversation();
    std::vector<unsigned> all,preferred;
    for(unsigned row=1;row<=162;++row) if(words.MatchesPredicate(row,primary)) {
        Check((words.FieldInt(row,0)&0x10) && !words.FieldInt(row,17),"Unexpected starting word marks");
        all.push_back(row);
        if(words.MatchesPredicate(row,extra)) preferred.push_back(row);
    }
    Check(all.size()==(species?3u:17u) && preferred.size()==(species?3u:12u),
          "Wrong starting word groups");
    const auto rank=PlaceRank(talk,topic);
    const auto visit=[&](unsigned bound,unsigned pick,unsigned row) {
        TopicProbe probe;
        probe.draws[draw]={bound,pick,0,talk_sweep::Kind::lookup};
        timed_question::Visit(talk,body,font,species,rank,topic,false,
                              species?Answers{0,0}:Answers{0},probe,seen);
        const unsigned line=species?0x41af7:0x22fa5;
        const auto& uses=probe.operands.at(line);
        Check(probe.draws.at(draw).used==1 && !uses.empty() && uses.front().row==int(row) &&
              uses.front().field==1 && uses.front().local==1,
              "The lookup or the displayed word ignored the rating");
        probe.Expect(line,std::string(words.FieldText(row,1)));
        if(!species) {
            // The later BI63 checks subtype bit 4 on the selected row.
            const bool special=(words.FieldInt(row,8)&4)!=0;
            Check(probe.messages.count(0x22ff0)==unsigned(special) &&
                  probe.messages.count(0x23045)==unsigned(!special),
                  "Toro replied about a different kind of item");
        }
    };
    const Answers fourth{3};
    for(unsigned row:preferred) {
        if(row==preferred.back()) visit(1,0,row);
        const std::string spelling(words.FieldText(row,1)),reading(words.FieldText(row,2));
        capacity_test::Lesson(talk,body,font,0,row,false,0,&fourth,reading,spelling,nullptr,true);
    }
    words.BeginConversation();
    Check(words.CountMatches(primary)==all.size(),"The primary list lost a starting word");
    for(unsigned i=0;i<all.size();++i) {
        Check(!words.MatchesPredicate(all[i],extra),"A positive starting word remained");
        visit(unsigned(all.size()),i,all[i]);
    }
    if(!species) {
        // Fork each draw from the same resident. The notebook can remove
        // the only preferred word, but the original 17 remain eligible.
        const Answers item{12,1};
        capacity_test::Lesson(talk,body,font,0,163,false,13,&item);
        words.BeginConversation();
        Check(words.CountMatches(primary)==18 && words.MatchesPredicate(163,primary) &&
              words.MatchesPredicate(163,extra) && (words.FieldInt(163,8)&4),
              "Lesson did not add the only preferred item");
        visit(1,0,163);

        gameplay::RoomNotebook memo;
        const auto press=[&](unsigned key) { memo.Step(0); memo.Step(key); };
        memo.Open(words,0);
        press(0x80);
        Check(memo.list_ready() && memo.tab()==13 && memo.count()==1 &&
              memo.selected_item()->row==163 && !memo.selected_item()->protected_word,
              "Date list did not isolate the new lesson");
        press(0x2000);
        for(unsigned i=0;i<30 && !memo.actions_ready();++i) memo.Step(0);
        Check(memo.actions_ready(),"Item actions did not open");
        press(0x40);
        press(0x2000);
        for(unsigned i=0;i<60 && memo.active_delete_choice()<0;++i) memo.Step(0);
        Check(memo.active_delete_choice()==0,"No item deletion confirmation");
        press(0x2000);
        for(unsigned i=0;i<60 && !memo.deletion_pending();++i) memo.Step(0);
        Check(memo.deletion_pending(),"Notebook did not request removal of the item");
        memo.FinishDeletion(words);
        Check(memo.list_ready() && !memo.count() && !words.HasField(163,0) &&
              words.CountMatches(primary)==all.size() && !(words.FieldInt(all.front(),8)&4),
              "Deleting the lesson changed the starting item pool");
        press(0x4000);
        memo.Step(0);
        Check(!memo.visible(),"Notebook did not close");
        visit(unsigned(all.size()),0,all.front());
    }
    std::cout<<"Starting preference actor "<<species<<" opinions "<<preferred.size()
             <<" final 1 fallback "<<all.size()<<'\n';
}

// Partner rank 3 can draw Toro's last match for Robo rank 186 even
// after its reading is confirmed. Compare two draws on the same card.
void InheritedPartner(const std::filesystem::path& dir,const recovered::PackageView& font,
                      const ReturnedVisit& corrected,unsigned minute,ObservedProgram& seen) {
    auto met=std::make_unique<ReturnedVisit>(corrected);
    gameplay::RoomInventory inventory;
    PrepareDisclosedCard(dir,font,1,met->talk,met->body,inventory);
    constexpr unsigned primary=0x8bbf, row=141, partner=0x679a1, topic=0x5a09f;
    for(unsigned pick:{0u,3u}) {
        auto run=std::make_unique<ReturnedVisit>(*met);
        auto& talk=run->talk;
        auto& body=run->body;
        auto& words=talk.vocabulary();
        gameplay::RoomActivityEvent events;
        std::string error;
        if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::robo)) throw std::runtime_error(error);
        events.StartActorScript(minute);
        events.FinishIntroduction(minute);
        events.BindPartnerTopic([&talk] {return talk.PartnerTopic();});
        words.BeginConversation();
        const auto choice=events.SelectPartnerTopic();
        Check(choice.topic_pc==partner && words.CountMatches(primary)==1 && words.MatchesPredicate(row,primary) &&
              (words.FieldInt(row,0)&0x2000) && !words.MatchesPredicate(row,0x29e5) &&
              words.MatchesPredicate(134,0xb839,0) && words.MatchesPredicate(row,0xb839,1) &&
              talk.BeginOrdinaryTopic(choice),"Missing Robo's inherited partner question");
        const auto trace=talk_sweep::Track(talk,true);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,2,"Robo partner reading");
        const unsigned expected=pick?row:134;
        bool selected=false,drawn=false,shown=false;
        unsigned answers=0;
        for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Unexpected empty partner request");
                const auto pause=talk_sweep::Observe(talk);
                if(!selected) {
                    Check(pause.resume==0x679cc && *bound==40,"Missing mode-3 partner selection");
                    talk.SupplyRandom(3);
                    selected=true;
                } else if(!drawn) {
                    Check(pause.topic==topic && pause.resume==0x124e && *bound==4,
                          "Wrong union of partner words");
                    talk.SupplyRandom(pick);
                    Check((words.FieldInt(expected,11)&2) && (words.FieldInt(row,0)&0x2000) &&
                          words.CountMatches(primary)==unsigned(!pick),"Partner drew the wrong word");
                    drawn=true;
                } else talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            const unsigned button=talk.answer_interactive() && !answers?0x2000:0;
            talk.Step(button,true,body.command_ready(),&font,false,{},&rng);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto command=talk.actor_command()) Check(body.Request(*command),"Missing partner motion");
            body.SetMood(talk.mood());
            Check(!talk.ordinary_frontier(),"Unsupported Robo partner procedure");
            if(button) {
                Check(talk.answer_closing() && talk.last_answer()==1,"Partner answer ignored");
                ++answers;
            }
            if(!shown && talk.message_pc()==0x5a0fc && talk.message_indirect_topic()==topic) {
                const auto& uses=talk.message_word_operands();
                Check(drawn && !uses.empty() && uses.back().row==int(expected) && uses.back().field==1 &&
                      uses.back().local==3 && talk.text().substr(uses.back().offset,uses.back().length)==
                      words.FieldText(expected,1),"Wrong inherited partner substitution");
                shown=true;
            }
        }
        Check(shown && answers==1 && talk.finished() && talk.ordinary_source_return() &&
              !talk.ordinary_rejected() && !events.SelectPartnerTopic().topic_pc &&
              talk.fallback_list().PartnerCandidateCount()==39 && !HistoryCursor(talk.fallback_list()) &&
              words.CountMatches(primary)==1 && (words.FieldInt(row,0)&0x2000) &&
              !events.FinishExternalContact(minute,true,&rng),"Partner marks survived the successful return");
        Check(std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
            return step.site==0x5a184 && step.opcode==0x31;
        }),"Missing the successful partner return");
        RecordProgram(seen,*trace);

        // Only a new contact can now select the ordinary dispatcher.
        words.BeginConversation();
        TopicProbe next;
        next.draws[0x41a5b]={1,0,0,talk_sweep::Kind::lookup};
        timed_question::Visit(talk,body,font,1,186,0x41a4a,false,{0,0},next,seen);
        const auto& uses=next.operands.at(0x41af7);
        Check(next.draws.at(0x41a5b).used==1 && !uses.empty() && uses.front().row==int(row) &&
              uses.front().field==1,"New contact lost the confirmed word");
    }
    std::cout<<"Robo partner rank 3 confirmed reading picks 0 3 remaining 1 0 next rank 186 direct 2\n";
}

// A fresh Robo has three matches for rank 186. Replacement preserves
// the previous companion's dictionary, including Toro's single match.
void InheritedReading(const std::filesystem::path& dir,gameplay::AcceptedProfile profile,
                      const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                      ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>();
    auto& talk=state->talk;
    state->body=actor;
    gameplay::RoomVocabulary previous;
    std::string error;
    if(!talk.Load(dir,profile,error)) throw std::runtime_error(error);
    profile.actor=0;
    if(!previous.Load(dir,profile,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Robo inherited reading");
    const auto minute=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    previous.SetCalendarMinute(minute);
    previous.StartActorScript(rng.NextC3234(),&rng);
    auto& words=talk.vocabulary();
    words.InheritDictionary(previous.DictionarySaveTable(),previous.RelationGroupCounter());
    talk.SetCalendarMinute(minute);
    words.StartActorScript(rng.NextC3234(),&rng);
    talk.EnterWithoutIntroduction();
    talk.SetRoomDay(1);

    constexpr unsigned row=141, primary=0x8bbf, reading=0x29e5;
    words.BeginConversation();
    Check(words.CountMatches(primary)==1 && words.MatchesPredicate(row,primary) &&
          !words.CountMatches(reading) && words.MatchesPredicate(row,0x8bc5),
          "Unexpected inherited words for Robo");
    const std::string spelling(words.FieldText(row,1)),kana(words.FieldText(row,2));
    const Answers fourth{3};
    capacity_test::Lesson(talk,state->body,font,0,row,false,0,&fourth,kana,spelling,nullptr,true);
    words.BeginConversation();
    Check(!words.MatchesPredicate(row,0x8bc5) && words.CountMatches(primary)==1 &&
          words.CountMatches(reading)==1 && words.MatchesPredicate(row,reading),
          "The repeat did not enable the single reading question");

    // Observe the marked row before the reading dialog. This copied
    // contact stops here and contributes no instructions to coverage.
    {
        auto pending=std::make_unique<gameplay::RoomTalkState>(talk);
        Check(pending->BeginOrdinaryTopic(talk.reading_entry()),"Missing Robo reading");
        pending->Step(0,true,true,&font);
        Check(pending->random_requested()==1 && talk_sweep::Observe(*pending).resume==0x4e2f,
              "Expected the inherited reading draw");
        pending->SupplyRandom(0);
        Check((pending->vocabulary().FieldInt(row,11)&2) && !pending->vocabulary().CountMatches(primary),
              "Reading the only word did not exhaust the primary group");
    }
    // A successful draw ends this contact, including when the reading changes.
    TopicProbe edit;
    edit.draws[0x4e2f]={1,0,0,talk_sweep::Kind::lookup};
    const auto corrected=kana.substr(2);
    edit.entries={corrected};
    Paths path{Draws::zero,false,true};
    Counts visits;
    RunPath(talk,state->body,font,1,0,0,talk.reading_entry(),path,{1,0,0},visits,nullptr,state.get(),&edit);
    Check(visits.direct==1 && visits.accepted==3 && edit.draws.at(0x4e2f).used==1 &&
          words.FieldText(row,1)==spelling && words.FieldText(row,2)==corrected &&
          (words.FieldInt(row,0)&0x2000) && !words.CountMatches(reading) && words.CountMatches(primary)==1,
          "Robo did not finish correcting the inherited reading");
    edit.Expect(0x4242,spelling);
    edit.Expect(0x425f,kana);
    edit.Expect(0xcd78,corrected);
    InheritedPartner(dir,font,*state,minute,seen);

    // Start the next contact. On rejection ChooseNamedTopic resumes at
    // fallback, with no second BeginConversation between these two roots.
    words.BeginConversation();
    Check(talk.BeginOrdinaryTopic(talk.reading_entry()),"Cannot recheck the corrected row");
    talk.Step(0,true,true,&font);
    Check(talk.finished() && talk.ordinary_rejected() && !talk.random_requested() &&
          words.CountMatches(primary)==1 && words.MatchesPredicate(row,primary),
          "A rejected reading exhausted the inherited word");
    TopicProbe fallback;
    fallback.draws[0x41a5b]={1,0,0,talk_sweep::Kind::lookup};
    timed_question::Visit(talk,state->body,font,1,186,0x41a4a,false,{0,0},fallback,seen);
    const auto& used=fallback.operands.at(0x41af7);
    Check(fallback.draws.at(0x41a5b).used==1 && !used.empty() && used.front().row==int(row) &&
          used.front().field==1 && used.front().local==1,"Robo lost the inherited spelling");
    fallback.Expect(0x41af7,spelling);
    std::cout<<"Robo inherited reading rank 186 during draw 0 after rejection 1 direct 1\n";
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

// Day group 1, row 7. A liked food skips the short teaching exit.
// The second reply can use a separate living thing or its fallback.
void UsagiFoodQuestion(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                       const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                       ObservedProgram& seen) {
    constexpr unsigned topic=0x4f919;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::usagi)) throw std::runtime_error(error);
    calendar.SetStayDay(1,14,original.progress_flags());
    recovered::RngNativeOwner draws;
    // The day threshold rolls 22, then index 6 selects row 7 from rows 1 through 8.
    draws.ApplyInitializerTimeT32(116,1,"Usagi first day food question");
    const auto choice=calendar.SelectDayGroup(draws);
    Check(choice.topic_pc==topic && choice.selected_row==7 && !choice.queued && !choice.progress_on_success,
          "Usagi did not select day-group row 7");

    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& words=state->talk.vocabulary();
    const auto& pool=talk_sweep::ReadSpeech(original).pool;
    const std::vector<std::string> menu{pool.at(0xf1bc),pool.at(0xf1c1),pool.at(0xf1c6)};
    std::set<unsigned> commands;
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,8);
    const auto ask=[&](unsigned answer,unsigned variant,bool animal) {
        auto talk=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*talk,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x9379]={1,0,0,talk_sweep::Kind::lookup};
        if(animal) probe.draws[0x124e]={1,0,0,talk_sweep::Kind::lookup};
        if(answer<2) probe.draws[answer?0x4fa65:0x4f9f0]={2,variant};
        RunPath(std::move(*talk),state->body,font,2,0,7,topic,path,{answer},totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==1 && probe.options.size()==1 &&
              probe.options.front()==menu && probe.messages.count(0x4f98d) &&
              PromptReturns(*trace,2,1,false)==Answers{0x4f967} &&
              std::all_of(probe.draws.begin(),probe.draws.end(),[](const auto& d){return d.second.used==1;}) &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x4fb24 && step.opcode==0x31;
              }),"Usagi stopped at the editor or skipped the food question");
        if(answer==2) {
            probe.Expect(0x4faca,"Nana");
            Check(probe.messages.count(0x4faeb),"Missing Usagi's third reply");
        } else {
            const unsigned lines[][2]{{0x4f9f9,0x4fa1b},{0x4fa6e,0x4fa8e}};
            const auto site=lines[answer][variant];
            Check(probe.messages.count(answer?0x4fa49:0x4f9d4) && !probe.messages.count(lines[answer][1-variant]),
                  "Wrong variation of Usagi's reply");
            const auto& uses=probe.operands.at(site);
            if(answer && !animal) {
                probe.Expect(site,pool.at(0xf1b3));
                Check(uses.empty(),"Usagi attached a learned row to the fallback");
            } else {
                const auto row=163+answer;
                const auto form=words.ResolveDisplayName(row);
                Check(uses.size()==1 && uses[0].row==int(row) && uses[0].local==answer+1 &&
                      uses[0].field==form.field &&
                      probe.messages.at(site).substr(uses[0].offset,uses[0].length)==form.text,
                      "Usagi's reply displayed the wrong taught word");
            }
        }
        for(const auto& step:trace->program)
            if(step.site>=topic && step.site<=0x4fb24) commands.insert(step.site);
        RecordProgram(seen,*trace);
    };
    words.BeginConversation();
    Check(words.CountMatches(0x835b)==1 && words.MatchesPredicate(163,0x835b) && !words.CountMatches(0x836d),
          "Wrong food or premature living thing in Usagi's dictionary");
    for(unsigned answer=0;answer<3;++answer)
        for(unsigned variant=0;variant<(answer==2?1u:2u);++variant) ask(answer,variant,false);
    capacity_test::Lesson(state->talk,state->body,font,1,164,false,9);
    words.BeginConversation();
    Check(words.CountMatches(0x835b)==1 && words.CountMatches(0x836d)==1 && words.MatchesPredicate(164,0x836d),
          "The second lesson did not supply Usagi's optional word");
    ask(1,0,true);
    ask(1,1,true);
    // The remaining three instructions are the early return at 4F96B.
    Check(commands.size()==95,"Usagi's known-food routes missed a command");
}

// Row 17 asks separately for a disliked place and a disliked activity.
// Once both are known, a third lookup can replace a starting occupation.
void UsagiDislikes(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                   const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                   const TeachingPaths& ratings,ObservedProgram& seen) {
    constexpr unsigned topic=0x50af5;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::usagi)) throw std::runtime_error(error);
    calendar.SetStayDay(13,14,2);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Usagi penultimate day");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<10 && choice.topic_pc!=topic;++n)
        choice=calendar.SelectPenultimateTopic(draws);
    Check(choice.topic_pc==topic && choice.selected_row==17 && choice.progress_on_success==0x200,
          "Missing Usagi's penultimate day topic");

    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& words=state->talk.vocabulary();
    constexpr std::pair<int,int> kinds[]{{64,32},{16,34},{8,4}};
    constexpr unsigned filters[]{0x847b,0x848d,0x849c};
    std::set<unsigned> commands;
    for(unsigned n=0;n<=3;++n) {
        if(n) {
            auto path=ratings.at(kinds[n-1]);
            path.push_back(3); // Fourth answer in the five-way preference menu.
            capacity_test::Lesson(state->talk,state->body,font,n-1,162+n,false,path.front()+1,&path);
        }
        words.BeginConversation();
        Check(words.CountMatches(filters[0])==unsigned(n>=1) && words.CountMatches(filters[1])==unsigned(n>=2),
              "Wrong number of disliked places or activities");
        for(unsigned i=0;i<n;++i)
            Check(words.MatchesPredicate(163+i,filters[i]) && (words.FieldInt(163+i,12)&0x1e)==8,
                  "Usagi lost a negative rating");
        const bool complete=n>=2;
        for(unsigned answer=complete?0u:1u;answer<2;++answer) {
            auto visit=std::make_unique<gameplay::RoomTalkState>(state->talk);
            visit->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
                {2026,12,1,12,0})));
            visit->SetRoomDay(13);
            auto flags=visit->ProgressFlagWords();
            flags[0].word|=2;
            visit->RestoreContactHistory(visit->ContactHistoryTables(),flags);
            const auto trace=talk_sweep::Track(*visit,true);
            Counts totals;
            Paths paths{Draws::zero,false,true};
            TopicProbe probe;
            probe.draws[0x9379]={1,0,0,talk_sweep::Kind::lookup,0u};
            RunPath(std::move(*visit),state->body,font,2,0,17,topic,paths,{answer},totals,&choice,nullptr,&probe);
            const unsigned known=complete?2u:n;
            const auto gates=PromptReturns(*trace,2,known,!complete);
            const auto exit=n==0?0x50b5au:n==1?0x50bc7u:0x50d38u;
            Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
                  gates==(n?Answers{0x50b54,0x50bc1}:Answers{0x50b54}) &&
                  probe.draws.at(0x9379).used==known && probe.messages.count(0x50cf6)==unsigned(complete) &&
                  std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                      return step.site==exit && step.opcode==0x31;
                  }),"Usagi stopped at the wrong word or return");
            if(complete) {
                const auto expect=[&](unsigned site,unsigned local,unsigned row) {
                    const auto form=words.ResolveDisplayName(row);
                    const auto& uses=probe.operands.at(site);
                    Check(std::any_of(uses.begin(),uses.end(),[&](const auto& word) {
                        return word.local==local && word.row==int(row) && word.field==form.field &&
                               probe.messages.at(site).substr(word.offset,word.length)==form.text;
                    }),"Usagi substituted the wrong name in the departure story");
                };
                expect(0x50be7,4,n==3?165u:10u);
                expect(0x50cb1,1,163);
                expect(0x50cb1,3,164);
            }
            for(const auto& step:trace->program)
                if(step.site>=topic && step.site<=0x50d38) commands.insert(step.site);
            RecordProgram(seen,*trace);
        }
    }
    Check(commands.size()==99,"Usagi missed a command in the three departure paths");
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

// Robo first needs a title, then a person with both traits 6 and 10.
// Answer the same trait question negatively, then positively.
void RoboStoryTraits(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                     const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                     ObservedProgram& seen) {
    constexpr unsigned topic=0x65bad;
    auto person=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    capacity_test::Lesson(person->talk,person->body,font,0,163,false,1,nullptr,"\x82\xc8");
    RepeatForTraits(person->talk,person->body,font,1,1,1,TraitPolicy::roles,"Robo story traits");
    auto negative=std::make_unique<ReturnedVisit>(),positive=std::make_unique<ReturnedVisit>();
    RepeatLesson(person->talk,person->body,font,1,AnotherWord::explain_no,10u,nullptr,negative.get());
    RepeatLesson(negative->talk,negative->body,font,1,AnotherWord::explain_yes,10u,nullptr,positive.get());
    const Answers title{10,1,3,0,0}; // Same three title groups as ordinary rank 356.
    for(auto* state:{negative.get(),positive.get()}) {
        capacity_test::Lesson(state->talk,state->body,font,1,164,false,11,&title);
        auto& words=state->talk.vocabulary();
        words.BeginConversation();
        const bool eligible=state==positive.get();
        Check((words.MatchesPredicate(164,0xc848,0) || words.MatchesPredicate(164,0xc848,1) ||
               words.MatchesPredicate(164,0xc848,2)) && words.MatchesPredicate(164,0xc850) &&
              (words.FieldInt(163,15)&0x440)==0x440 &&
              (words.FieldInt(163,14)&0x440)==(eligible?0x440:0x40) &&
              words.MatchesPredicate(163,0xc86b)==eligible,"Robo lost the revised trait or title");
    }

    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::robo)) throw std::runtime_error(error);
    events.SetStayDay(23,24,0x10);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Robo story after repeat lessons");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<10 && choice.topic_pc!=topic;++n)
        choice=events.SelectPenultimateTopic(draws);
    Check(choice.topic_pc==topic && choice.selected_row==63 && choice.progress_on_success==0x400,
          "Missing Robo story on the extended stay");

    std::set<unsigned> commands;
    const auto play=[&](const ReturnedVisit& state,unsigned known,unsigned answer) {
        auto run=std::make_unique<gameplay::RoomTalkState>(state.talk);
        run->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,12,11,12,0})));
        run->SetRoomDay(23);
        auto flags=run->ProgressFlagWords();
        flags[0].word|=0x10;
        run->RestoreContactHistory(run->ContactHistoryTables(),flags);
        run->vocabulary().BeginConversation();
        const auto trace=talk_sweep::Track(*run,true);
        Counts totals;
        Paths paths{Draws::zero,false,true};
        TopicProbe probe;
        const bool complete=known==2;
        const Answers path=complete?Answers{0,answer}:Answers{answer};
        RunPath(std::move(*run),state.body,font,1,0,63,topic,paths,path,totals,&choice,nullptr,&probe);
        const auto gates=PromptReturns(*trace,1,known,known<2);
        const unsigned exit=known==0?0x65c0du:known==1?0x65c69u:0x65e26u;
        Check(totals.direct==1 && totals.accepted==path.size() && totals.alternate==answer &&
              gates==(known?Answers{0x65c07,0x65c63}:Answers{0x65c07}) &&
              probe.messages.count(0x65e08)==unsigned(known==2) &&
              std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==exit && step.opcode==0x31;
              }),"Robo took the wrong word prompt or return");
        if(complete) {
            const auto& pool=talk_sweep::ReadSpeech(state.talk).pool;
            Check(probe.options.size()==2 && probe.options.back().size()==2 &&
                  probe.options.back()[0]==pool.at(0xe48f) && probe.options.back()[1]==pool.at(0xbd70),
                  "Wrong choices in the final Robo story");
            const auto expect=[&](unsigned line,unsigned local,unsigned row) {
                const auto form=state.talk.vocabulary().ResolveDisplayName(row);
                const auto& uses=probe.operands.at(line);
                Check(std::any_of(uses.begin(),uses.end(),[&](const auto& word) {
                    return word.local==local && word.row==int(row) && word.field==form.field &&
                           probe.messages.at(line).substr(word.offset,word.length)==form.text;
                }),"Robo did not use the learned title and name");
            };
            expect(0x65cb2,1,164);
            expect(0x65cd7,3,163);
            Check(probe.messages.count(0x65ddb)==1-answer && probe.messages.count(0x65dee)==answer,
                  "Wrong Robo story reply");
        }
        for(const auto& step:trace->program)
            if(step.site>=topic && step.site<=0x65e26) commands.insert(step.site);
        RecordProgram(seen,*trace);
    };
    play(*person,0,1);
    play(*negative,1,1);
    for(unsigned answer:{0u,1u}) play(*positive,2,answer);
    Check(commands.size()==145,"Incomplete Robo story after correcting a trait");
}

// The first robot is the small one. Two endings instead ask for a
// large robot, so those lines cannot assume the same dictionary row.
void RoboContest(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                 const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers animal{8,0,0,0},robot{4,0,0,0};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,9,&animal);
    capacity_test::Lesson(state->talk,state->body,font,1,164,false,5,&robot);
    RepeatForTraits(state->talk,state->body,font,1,1,2,TraitPolicy::roles,"Contest traits");
    const auto& words=state->talk.vocabulary();
    Check(words.MatchesPredicate(163,0x4167) && words.MatchesPredicate(164,0x4152) &&
          !words.MatchesPredicate(164,0x418b),"Incorrect size filters for the contest");
    unsigned matches=0;
    const auto newAnimal=capacity_test::Word(3);
    for(bool repeat:{false,true}) for(unsigned result:{0u,1u}) for(unsigned reply:{0u,1u}) {
        TopicProbe visit;
        if(repeat) visit.entries.push_back(std::string(words.FieldText(163,1)));
        visit.entries.push_back(newAnimal);
        Answers buttons(repeat?4u:3u);
        buttons.push_back(reply);
        visit.draws[0x1647e]={2,result};
        CheckProfileTopic(state->talk,state->body,font,1,496,0x16302,buttons,visit,{{0x1647f,result+1}},seen);
        constexpr unsigned endings[]{0x164c9,0x164f6,0x1655c,0x16589};
        const auto ending=endings[result*2+reply];
        for(auto line:endings)
            Check(visit.messages.count(line)==unsigned(ending==line),"Wrong contest winner");
        Check(visit.messages.count(0x41c5)==unsigned(repeat) &&
              visit.messages.count(0x16495)==1-result && visit.messages.count(0x16532)==result,
              "Wrong response after giving Robo an animal name");
        if(repeat) visit.Expect(0x3fce,std::string(words.FieldText(163,1)));
        visit.Expect(ending,newAnimal);
        bool mentioned=false;
        for(const auto& part:visit.operands.at(ending))
            if(part.local==5 && part.row==165 && part.field==1) mentioned=true;
        Check(mentioned,"Robo used the old animal in the result");
        visit.Expect(ending,result==reply ? std::string(words.FieldText(164,1)) :
                     talk_sweep::ReadSpeech(state->talk).pool.at(0x36c4));
        ++matches;
    }
    std::cout<<"Robo contest returned "<<matches<<'\n';
}
// Start at the key-200 selector. The day and earlier visit are outside
// this test. Consuming six direct rows brings row 86 into the eight
// candidates for the first time.
void InuLastCatalogWord(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                        const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                        ObservedProgram& seen) {
    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,4,"Inu final key-200 entry");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<14;++n) {
        choice=events.SelectCatalogTopic(200,false,draws);
        const auto& rows=choice.eligible_rows;
        Check(choice.selected_row && (std::find(rows.begin(),rows.end(),86u)!=rows.end())==(n>=6),
              "Wrong candidate window for Inu's final key-200 entry");
        if(choice.selected_row==86) break;
    }
    Check(choice.selected_row==86 && choice.topic_pc==0x54a53,"Missing Inu catalog row 86");

    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers other{15,1},match{15,3};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,16,&other);
    capacity_test::Lesson(state->talk,state->body,font,1,164,false,16,&match);
    auto& words=state->talk.vocabulary();
    words.BeginConversation();
    Check(words.FieldInt(163,7)==32768 && words.FieldInt(163,8)==2 && (words.FieldInt(163,12)&6) &&
          words.FieldInt(164,7)==32768 && words.FieldInt(164,8)==1 && (words.FieldInt(164,12)&6) &&
          words.FieldText(163,1)!=words.FieldText(164,1) &&
          !words.MatchesPredicate(163,0x820c) && words.MatchesPredicate(164,0x820c) &&
          words.CountMatches(0x820c)==1,"Wrong Inu lesson subtype or rating");

    for(unsigned draw:{0u,1u}) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*visit,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
        probe.draws[0x984a]={2,draw};
        RunPath(std::move(*visit),state->body,font,3,0,*choice.selected_row,*choice.topic_pc,
                path,{},totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && !totals.accepted && probe.options.empty() &&
              probe.draws.at(0x931b).used==1 && probe.draws.at(0x984a).used==1 &&
              PromptReturns(*trace,3,1,false)==Answers{0x54ab4} &&
              probe.messages.count(0x9852)==draw && probe.messages.count(0x9861)==1-draw &&
              probe.messages.count(0x54c52) &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x54c6c && step.opcode==0x31;
              }),"Inu missed the learned-word response or the catalog return");
        probe.Expect(0x54acd,std::string(words.FieldText(0,1)));
        probe.Expect(0x54c09,std::string(words.FieldText(600,1)));
        probe.Expect(0x54c34,std::string(words.FieldText(0,1)));
        const auto mention=[&](unsigned site,unsigned control) {
            const auto& used=probe.operands.at(site);
            Check(used.size()==1 && used.front().row==164 && used.front().field==1 &&
                  used.front().local==1 && used.front().control_pc==control &&
                  probe.messages.at(site).substr(used.front().offset,used.front().length)==words.FieldText(164,1),
                  "Inu did not reuse the matching spelling");
        };
        mention(0x54b5b,0x54b5e);
        mention(0x54c34,0x54c3e);
        RecordProgram(seen,*trace);
    }
}

// On day 13, a liked word with a confirmed first trait opens a choice
// between an existing word and the one the player taught Inu.
void InuDayThirteen(const std::filesystem::path& dir,const ReturnedVisit& state,
                    const recovered::PackageView& font,ObservedProgram& seen) {
    const auto& words=state.talk.vocabulary();
    Check(words.CountMatches(0x80b5)==1 && words.MatchesPredicate(163,0x80b5),
          "Wrong learned word for Inu on day 13");
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    // Model the completed scheduled visit at the selector boundary.
    calendar.SetStayDay(13,14,2);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(3,1,"Inu day 13 after trait lessons");
    const auto choice=calendar.SelectPenultimateTopic(draws);
    Check(choice.topic_pc==0x53484 && choice.selected_row==76 && choice.progress_on_success==0x200,
          "Missing Inu's day 13 comparison");

    const auto& pool=talk_sweep::ReadSpeech(state.talk).pool;
    const auto learned=words.DisplayName(163),other=words.DisplayName(37);
    const std::vector<std::string> first{pool.at(0xc1b7),pool.at(0xd272)};
    const std::vector<std::string> second{other,learned,pool.at(0x9f9c)};
    constexpr unsigned endings[]{0x535de,0x536b2,0x53709,0x53768};
    for(unsigned i=0;i<std::size(endings);++i) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(state.talk);
        visit->SetRoomDay(13);
        visit->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,1,12,0})));
        const auto trace=talk_sweep::Track(*visit,true);
        Counts totals;
        Paths paths{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
        const Answers path=i ? Answers{1,i-1} : Answers{0};
        RunPath(std::move(*visit),state.body,font,3,0,76,0x53484,paths,path,totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==path.size() && probe.draws.at(0x931b).used==1 &&
              PromptReturns(*trace,3,1,false)==Answers{0x534e8} && probe.options.size()==path.size() &&
              probe.options.front()==first && (!i || probe.options.back()==second) &&
              probe.messages.count(endings[i]) &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x537a1 && step.opcode==0x31;
              }),"Inu missed the day 13 menu, reply or return");
        probe.Expect(0x53516,other);
        probe.Expect(0x53541,learned);
        if(i==1) {
            probe.Expect(0x5368a,words.DisplayName(21));
            probe.Expect(0x536b2,learned);
        } else if(i==2) {
            probe.Expect(0x536e6,learned);
            probe.Expect(0x53709,other);
        }
        RecordProgram(seen,*trace);
    }
}

// First-day row 62 asks about a learned occupation. Both replies
// continue to the same two-character abbreviation and closing.
void InuOccupationQuestion(const std::filesystem::path& dir,const ReturnedVisit& state,
                           const recovered::PackageView& font,ObservedProgram& seen) {
    const auto& words=state.talk.vocabulary();
    const auto word=words.DisplayName(163);
    Check(words.CountMatches(0x7f5d)==1 && words.MatchesPredicate(163,0x7f5d) && word.size()==8,
          "Missing Inu's four-character occupation");

    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    // The day-one roll is 37, then slot 5 selects row 62 from rows 57 to 64.
    draws.ApplyInitializerTimeT32(4,1,"Inu first day occupation");
    const auto choice=calendar.SelectDayGroup(draws);
    Check(choice.topic_pc==0x51d23 && choice.selected_row==62 && !choice.queued && !choice.progress_on_success,
          "Inu missed day-group row 62");

    const auto& pool=talk_sweep::ReadSpeech(state.talk).pool;
    const std::vector<std::string> menu{pool.at(0xc0a9),pool.at(0xca22)};
    for(unsigned answer:{0u,1u}) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(state.talk);
        const auto trace=talk_sweep::Track(*visit,true);
        Counts totals;
        Paths paths{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
        probe.draws[0x9c62]={9,0};
        RunPath(std::move(*visit),state.body,font,3,0,62,0x51d23,paths,{answer},totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
              probe.options.size()==1 && probe.options.front()==menu &&
              probe.draws.at(0x931b).used==1 && probe.draws.at(0x9c62).used==1 &&
              PromptReturns(*trace,3,1,false)==Answers{0x51d7d} && probe.messages.count(0x9c6b),
              "Inu did not complete the first-day occupation question");
        for(unsigned site:{0x51db2u,0x51dffu,0x51e55u}) probe.Expect(site,word);
        // BI 52 takes two double-byte characters starting at character zero.
        const auto& short_line=probe.messages.at(0x51e91);
        Check(short_line.size()==26 && short_line.substr(9,4)==word.substr(0,4) &&
              probe.operands.at(0x51e91).empty(),"Wrong abbreviated occupation or retained full-word link");
        Answers returns;
        for(const auto& step:trace->program)
            if(step.opcode==0x31 && (step.site==0x9e8b || step.site==0x51eb5 || step.site==0x655be))
                returns.push_back(step.site);
        Check(returns==Answers{0x9e8b,0x51eb5,0x655be},"Wrong Inu closing, story or farewell return");
        RecordProgram(seen,*trace);
    }
}

// On day 23 Inu first needs a liked occupation with its first trait confirmed.
// The second lookup accepts either occupation, except for the one just used.
void InuOccupations(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                    const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                    ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& words=talk.vocabulary();
    capacity_test::Lesson(talk,state->body,font,0,163,false,3);
    words.BeginConversation();
    Check(words.MatchesPredicate(163,0x836b) && !words.CountMatches(0x8359) && !words.CountMatches(0x80b5),
          "An occupation qualified before the trait lesson");
    InuOccupationQuestion(dir,*state,font,seen);
    RepeatForTraits(talk,state->body,font,3,1,1,TraitPolicy::roles,"Inu occupation traits");
    capacity_test::Lesson(talk,state->body,font,1,164,false,3);
    words.BeginConversation();
    Check(words.CountMatches(0x8359)==1 && words.MatchesPredicate(163,0x8359) &&
          (words.FieldInt(163,14)&words.FieldInt(163,15)&1) &&
          words.MatchesPredicate(163,0x836b) && words.MatchesPredicate(164,0x836b) &&
          words.FieldInt(164,4)<5,"Wrong occupations for Inu's extended stay");
    InuDayThirteen(dir,*state,font,seen);

    // As in CheckStayDays, model the completed visit at the selector boundary.
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,11,12,0})));
    talk.SetRoomDay(23);
    auto flags=talk.ProgressFlagWords();
    flags[0].word|=0x10;
    talk.RestoreContactHistory(talk.ContactHistoryTables(),flags);
    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    events.SetStayDay(23,24,talk.progress_flags());
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,4,"Inu occupations");
    gameplay::RoomEventSelection choice;
    for(unsigned i=0;i<256 && choice.topic_pc!=0x55ac9;++i) {
        auto available=events;
        choice=available.SelectPenultimateTopic(draws);
    }
    Check(choice.topic_pc==0x55ac9 && choice.selected_row==94 && choice.progress_on_success==0x400,
          "Missing Inu's extended-stay occupation topic");

    for(unsigned answer:{0u,1u}) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(talk);
        const auto trace=talk_sweep::Track(*visit,true);
        Counts totals;
        Paths paths{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
        probe.draws[0x124e]={1,0,0,talk_sweep::Kind::lookup};
        RunPath(std::move(*visit),state->body,font,3,0,0,0x55ac9,paths,{answer},totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
              probe.options.size()==1 && probe.options.front().size()==2 &&
              probe.draws.at(0x931b).used==1 && probe.draws.at(0x124e).used==1 &&
              PromptReturns(*trace,3,1,false)==Answers{0x55b23} && probe.messages.count(0x55c84) &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x55ca0 && step.opcode==0x31;
              }),"Inu stopped at the occupation prompt or missed the later return");
        const auto expect=[&](unsigned site,unsigned local,int row) {
            const auto form=words.ResolveDisplayName(unsigned(row));
            const auto& uses=probe.operands.at(site);
            Check(std::any_of(uses.begin(),uses.end(),[&](const auto& word) {
                return word.local==local && word.row==row && word.field==form.field &&
                       probe.messages.at(site).substr(word.offset,word.length)==form.text;
            }),"Inu repeated or replaced the wrong occupation");
        };
        expect(0x55b3c,1,163);
        expect(0x55bc3,1,163);
        expect(0x55bda,3,164);
        RecordProgram(seen,*trace);
    }
}

// A confirmed activity opens the day 23 story. Inu then needs a person
// and another activity for the same line. Keep the day 2 lessons separate.
void InuActivityStory(const std::filesystem::path& dir,const ReturnedVisit& before,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(before);
    auto& talk=state->talk;
    auto& words=talk.vocabulary();
    capacity_test::Lesson(talk,state->body,font,1,164,false,2);
    capacity_test::Lesson(talk,state->body,font,2,165,false,6);
    words.BeginConversation();
    Check(words.CountMatches(0x82e4)==1 && words.MatchesPredicate(163,0x82e4) &&
          words.CountMatches(0x82f6)==1 && words.MatchesPredicate(164,0x82f6) &&
          words.MatchesPredicate(163,0x8305) && words.MatchesPredicate(165,0x8305) &&
          words.FieldInt(165,4)<5,"Wrong activities or person for Inu on day 23");

    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    // Model the completed scheduled visit at the selector boundary.
    calendar.SetStayDay(23,24,0x10);
    talk.SetRoomDay(23);
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,11,12,0})));
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(4,1,"Inu day 23 after activity lessons");
    const auto choice=calendar.SelectPenultimateTopic(draws);
    Check(choice.topic_pc==0x5562d && choice.selected_row==92 && choice.progress_on_success==0x400 &&
          !(talk.progress_flags()&0x400),"Missing Inu's day 23 activity story");

    const auto trace=talk_sweep::Track(talk,true);
    Counts totals;
    Paths paths{Draws::zero,false,true};
    TopicProbe probe;
    probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
    probe.draws[0x124e]={1,0,0,talk_sweep::Kind::lookup,0u};
    RunPath(talk,state->body,font,3,0,92,0x5562d,paths,{},totals,&choice,nullptr,&probe);
    Check(totals.direct==1 && !totals.accepted && probe.options.empty() &&
          probe.draws.at(0x931b).used==1 && probe.draws.at(0x124e).used==2 &&
          PromptReturns(*trace,3,1,false)==Answers{0x55683} &&
          std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
              return step.site==0x55840 && step.opcode==0x31;
          }),"Inu stopped at the activity prompt or missed the final return");
    for(unsigned site:{0x55694u,0x556b5u,0x556e1u,0x55705u,0x55754u,0x55792u,
                       0x557a4u,0x557c2u,0x557f0u,0x55816u,0x5582au})
        Check(probe.messages.count(site),"Missing line in Inu's activity story");
    const auto& uses=probe.operands.at(0x55754);
    Check(uses.size()==3,"Missing words in Inu's activity story");
    constexpr unsigned locals[]{2,3,1};
    for(unsigned i=0;i<3;++i) {
        const auto row=162+locals[i];
        const auto form=words.ResolveDisplayName(row);
        const auto& use=uses[i];
        Check(use.local==locals[i] && use.row==int(row) && use.field==form.field &&
              probe.messages.at(0x55754).substr(use.offset,use.length)==form.text,
              "Inu mixed up the person and the two activities");
    }
    RecordProgram(seen,*trace);
}

// On day 13, an activity with trait 14 opens row 74. The second lookup
// supplies a person the player taught Inu.
void InuActivityQuestion(const std::filesystem::path& dir,const ReturnedVisit& before,
                         const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(before);
    auto& talk=state->talk;
    capacity_test::Lesson(talk,state->body,font,1,164,false,2);
    auto& words=talk.vocabulary();
    words.BeginConversation();
    Check(words.CountMatches(0x806d)==1 && words.MatchesPredicate(163,0x806d) &&
          words.CountMatches(0x807f)==1 && words.MatchesPredicate(164,0x807f),
          "Wrong activity or person for Inu's day 13 question");

    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    // Model the completed scheduled visit at the selector boundary.
    calendar.SetStayDay(13,14,2);
    talk.SetRoomDay(13);
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,1,12,0})));
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(2,1,"Inu day 13 activity question");
    const auto choice=calendar.SelectPenultimateTopic(draws);
    Check(choice.topic_pc==0x5304b && choice.selected_row==74 && choice.progress_on_success==0x200 &&
          !(talk.progress_flags()&0x200),"Missing Inu's day 13 activity question");

    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const std::vector<std::string> menu{pool.at(0xc4b3),pool.at(0xc292)};
    for(unsigned answer:{0u,1u}) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(talk);
        const auto trace=talk_sweep::Track(*visit,true);
        Counts totals;
        Paths paths{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
        probe.draws[0x124e]={1,0,0,talk_sweep::Kind::lookup};
        RunPath(std::move(*visit),state->body,font,3,0,74,0x5304b,paths,{answer},totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==1 && totals.alternate==answer &&
              probe.draws.at(0x931b).used==1 && probe.draws.at(0x124e).used==1 &&
              PromptReturns(*trace,3,1,false)==Answers{0x530ab} &&
              probe.options.size()==1 && probe.options.front()==menu &&
              probe.messages.count(0x531df)==1-answer && probe.messages.count(0x53202)==1-answer &&
              probe.messages.count(0x53231)==answer && probe.messages.count(0x53248)==answer &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x5327b && step.opcode==0x31;
              }),"Wrong Inu activity question, reply or return");
        const auto& uses=probe.operands.at(0x5314d);
        Check(uses.size()==2 && uses[0].local==1 && uses[0].row==163 &&
              uses[1].local==3 && uses[1].row==164,"Inu mixed up the activity and person");
        probe.Expect(0x530f1,words.DisplayName(164));
        probe.Expect(0x53119,words.DisplayName(164));
        probe.Expect(0x5314d,words.DisplayName(163));
        probe.Expect(0x5314d,words.DisplayName(164));
        RecordProgram(seen,*trace);
    }
}

// The early returns in these day and hour topics accept a request for
// a missing word. Teach the word first so the conversation continues.
void InuCalendar(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                 const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                 ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& words=talk.vocabulary();
    capacity_test::Lesson(talk,state->body,font,0,163,false,6);
    words.BeginConversation();
    Check(words.FieldInt(163,7)==32 && !words.CountMatches(0x806d) && !words.CountMatches(0x82e4) &&
          !words.CountMatches(0x8dc2) && !words.CountMatches(0x901c),
          "An action qualified before Inu learned its trait");
    RepeatForTraits(talk,state->body,font,3,1,1,TraitPolicy::roles,"Inu calendar traits");
    InuActivityQuestion(dir,*state,font,seen);
    InuActivityStory(dir,*state,font,seen);
    capacity_test::Lesson(talk,state->body,font,1,164,false,8);
    capacity_test::Lesson(talk,state->body,font,2,165,false,15);
    words.BeginConversation();
    Check((words.FieldInt(163,14)&words.FieldInt(163,15)&0x4000)!=0,
          "The repeat lessons missed Inu's action trait");

    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::inu)) throw std::runtime_error(error);
    talk.SetRoomDay(2);
    events.SetStayDay(2,14,talk.progress_flags());
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,4,"Inu calendar after lessons");
    struct Case { int hour; unsigned slot,topic,filter,row,gate,line,exit,questions; };
    constexpr Case cases[]{
        { 7,44,0x5e1a9,0x8dc2,163,0x5e20f,0x5e2be,0x5e3b2,1},
        {12,58,0x51425,0x7f15,164,0x51490,0x514e7,0x515f5,2},
        {19,51,0x607d6,0x8fec,165,0x60837,0x60888,0x60942,0},
        {19,53,0x60a54,0x901c,163,0x60abb,0x60bae,0x60c0c,0}
    };
    for(const auto& item:cases) {
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,11,20,item.hour,0})));
        Check(words.CountMatches(item.filter)==1 && words.MatchesPredicate(item.row,item.filter),
              "Missing learned word for Inu's calendar");
        gameplay::RoomEventSelection choice;
        for(unsigned n=0;n<2048 && choice.topic_pc!=item.topic;++n) {
            // Keep each candidate eligible while varying the incoming RNG.
            auto available=events;
            choice=item.hour==12 ? available.SelectDayGroup(draws) :
                available.SelectCatalogTopic(100+item.hour/3,false,draws);
        }
        Check(choice.topic_pc==item.topic && choice.selected_row==item.slot,"Wrong Inu calendar row");
        Paths paths{Draws::zero,false,true};
        for(std::size_t i=0;i<paths.pending.size();++i) {
            auto visit=std::make_unique<gameplay::RoomTalkState>(talk);
            const auto trace=talk_sweep::Track(*visit,true);
            Counts totals;
            TopicProbe probe;
            probe.draws[0x931b]={1,0,0,talk_sweep::Kind::lookup};
            RunPath(std::move(*visit),state->body,font,3,0,0,item.topic,paths,paths.pending[i],
                    totals,&choice,nullptr,&probe);
            const auto& uses=probe.operands.at(item.line);
            Check(totals.direct==1 && totals.accepted==item.questions && probe.draws.at(0x931b).used==1 &&
                  PromptReturns(*trace,3,1,false)==Answers{item.gate} &&
                  std::any_of(uses.begin(),uses.end(),[&](const auto& word) {
                      return word.local==1 && word.row==int(item.row) && word.field==1 &&
                             probe.messages.at(item.line).substr(word.offset,word.length)==words.FieldText(item.row,1);
                  }) && std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                      return step.site==item.exit && step.opcode==0x31;
                  }),"Inu missed the learned spelling or the later calendar return");
            RecordProgram(seen,*trace);
        }
        Check(paths.pending.size()==(1u<<item.questions),"Missing Inu calendar answer combination");
    }
    std::cout<<"Inu calendar learned rows 3 topics 4 later returns 8\n";
}

// The thread story needs a gift the player likes and optional company.
// Two people with the same category differ in their relationship to the player.
void InuThread(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
               const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const Answers gift{7,0,0,0};
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,8,&gift);
    RepeatForTraits(state->talk,state->body,font,3,1,1,TraitPolicy::roles,"Gift traits");
    Check(state->talk.vocabulary().MatchesPredicate(163,0x5201),"No matching gift in Inu's thread story");
    unsigned named=0,plain=0;
    for(unsigned relation:{0u,3u}) {
        auto after=std::make_unique<ReturnedVisit>(*state);
        const Answers path{1,0,relation,0,0,0};
        capacity_test::Lesson(after->talk,after->body,font,1,164,false,2,&path);
        after->talk.vocabulary().BeginConversation();
        const auto& words=after->talk.vocabulary();
        const bool partner=relation==3;
        Check(words.MatchesPredicate(164,0x521f)==partner,"Wrong relationship in the thread story");
        for(unsigned answer:{0u,1u}) {
            TopicProbe visit;
            CheckProfileTopic(after->talk,after->body,font,3,346,0x27440,{answer},visit,{},seen);
            Check(visit.messages.count(0x2762e)==unsigned(partner) &&
                  visit.messages.count(0x27644)==unsigned(partner) &&
                  visit.messages.count(0x2766e)==unsigned(!partner) &&
                  visit.messages.count(0x276d2)==1-answer && visit.messages.count(0x27718)==answer &&
                  visit.messages.count(0x2774e),"Inu used the wrong thread story");
            visit.Expect(0x27584,std::string(words.FieldText(163,1)));
            if(partner) {
                const auto& parts=visit.operands.at(0x2762e);
                Check(!parts.empty() && parts.back().row==164 && parts.back().local==3,
                      "Inu lost the introduced person");
                visit.Expect(0x2762e,std::string(words.FieldText(164,parts.back().field)));
                ++named;
            } else ++plain;
        }
    }
    std::cout<<"Inu thread story named "<<named<<" plain "<<plain<<'\n';
}
// An exclusion after the word draw compares the written form only.
// Compare hiragana and katakana with the same reading. The kanji form is already known.
void ToroRomance(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                 const recovered::PackageView& font,ObservedProgram& seen) {
    const auto speech=talk_sweep::ReadSpeech(original);
    const auto& reading=speech.pool.at(0xec00);
    unsigned declined=0,accepted=0;
    Check(original.vocabulary().FieldText(88,1)==speech.pool.at(0xec09),"Lost the original kanji entry");
    const std::string katakana="\x83\x8c\x83\x93\x83\x41\x83\x43";
    for(const auto& spelling:{reading,katakana}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,17,nullptr,reading,spelling);
        state->talk.vocabulary().BeginConversation();
        Check(state->talk.vocabulary().FieldInt(163,7)==65536 &&
              state->talk.vocabulary().MatchesPredicate(163,0x9f3a),"Wrong word for the romance question");
        const bool excluded=spelling==reading;
        for(unsigned answer=0;answer<(excluded?1u:2u);++answer) {
            TopicProbe visit;
            timed_question::Visit(state->talk,state->body,font,0,310,0x5c4ae,excluded,
                                  excluded?Answers{}:Answers{answer},visit,seen);
            Check(visit.messages.count(0x5c4f6)==unsigned(!excluded) &&
                  visit.messages.count(0x5c54e)==unsigned(!excluded),"Incorrect romance filter");
            if(excluded) ++declined;
            else {
                visit.Expect(0x5c4f6,spelling);
                const auto& parts=visit.operands.at(0x5c4f6);
                Check(parts.size()==1 && parts[0].row==163,"Wrong romance question word");
                ++accepted;
            }
        }
    }
    std::cout<<"Toro romance spellings declined "<<declined<<" answered "<<accepted<<'\n';
}
// CT529B requires a positive rating on a matching word. A free lesson
// with its original spelling reaches the five-way opinion question.
// Keep the spelling and reading from the local dictionary throughout.
void ToroStartingRatings(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                         const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& body=state->body;
    auto& words=talk.vocabulary();
    const auto serial=talk.learned_word_serial();
    constexpr unsigned filter=0x529b,rank=914,topic=0x254d0;
    words.BeginConversation();
    Check(words.CountMatches(filter)==30,"Unexpected number of positive starting words");
    unsigned changed=0;
    for(unsigned row=1;row<=162;++row) {
        if(!words.MatchesPredicate(row,filter)) continue;
        const std::string spelling(words.FieldText(row,1)),reading(words.FieldText(row,2));
        Check(words.FindWritten(spelling)==int(row) && !reading.empty() &&
              (words.FieldInt(row,0)&0x10) && words.FieldInt(row,12)==2,"Wrong starting word");
        if(changed==29) {
            // Control on a copy. The last matching word must be spoken twice.
            TopicProbe last;
            timed_question::Visit(talk,body,font,0,rank,topic,false,{0},last,seen);
            last.Expect(0x2552b,spelling);
            last.Expect(0x25593,spelling);
        }
        Check(talk.BeginTeaching(),"Could not repeat a starting word");
        unsigned previous=0,editors=0,answers=0;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty starting word draw");
                talk.SupplyRandom(0);
            }
            if(talk.word_entry_requested()) {
                Check(++editors==1,"Unexpected second starting word editor");
                talk.FinishWordEntry(spelling,reading);
            }
            unsigned button=0;
            if(talk.answer_interactive() && !previous) {
                Check(!answers && talk.answer_options().size()==5,"Missing starting word rating");
                button=talk.answer_cursor()==3 ? 0x2000u : 0x40u;
                answers+=button==0x2000;
            }
            talk.Step(button,true,body.command_ready(),&font);
            previous=button;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Starting word frontier "+std::to_string(*pc));
            if(button==0x2000) Check(talk.last_answer()==4,"Wrong starting word answer");
            if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported starting word motion");
            body.SetMood(talk.mood());
        }
        ++changed;
        Check(talk.finished() && talk.ordinary_source_return() && editors==1 && answers==1 &&
              talk.learned_word_serial()==serial && !words.HasField(163,0) &&
              words.FieldText(row,1)==spelling && words.FieldText(row,2)==reading &&
              words.FieldInt(row,12)==0x108 && !words.MatchesPredicate(row,filter) &&
              words.CountMatches(filter)==30-changed,"The rating did not remove exactly one word");
    }
    words.BeginConversation();
    Check(changed==30 && !words.CountMatches(filter),"A repeat mark hid a positive word");
    TopicProbe retry;
    timed_question::Visit(talk,body,font,0,rank,topic,true,{},retry,seen);
    // RecordProgram stores opcode + 1 and two direction bits starting at bit 9.
    Check(!retry.messages.count(0x25510) && seen.sites.at(0x254f2)==0x612 &&
          seen.sites.at(0x254f8)==0x32,"Missing both lookup outcomes or the refusal return");
    std::cout<<"Toro starting ratings "<<changed<<" rank "<<rank<<" last 1 retry 1\n";
}

// Ask one question until its own answers exclude every matching word.
// Only the unmodified dispatcher advances the list of the last 100 topics.
struct TraitQuestion {
    unsigned rank, topic, branch, predicate, trait, words, questions;
};

void ExhaustTrait(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                  const recovered::PackageView& font,ObservedProgram& seen,TraitQuestion q) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    std::set<int> answered;
    unsigned gaps=0,accepted=0,intervals=0;
    for(unsigned i=0;i<=q.words;++i) {
        const bool empty=i==q.words;
        auto& current=state->talk;
        // Project the fresh lookup on a copy. The live reset belongs to the call.
        auto words=current.vocabulary();
        words.BeginConversation();
        Check(words.CountMatches(q.predicate)==q.words-i,"Unexpected number of words before the question");
        const auto rank=PlaceRank(current,q.topic);
        if(!i) Check(rank==q.rank,"Wrong first trait question");
        const auto count=current.fallback_list().CandidateCount();
        const auto path=talk_sweep::Track(current,true);
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe visit;
        Counts results;
        Paths choices{Draws::zero,false,false};
        Answers prefix;
        if(!empty) {
            prefix.resize(q.questions);
            prefix.back()=i%2;
        }
        RunPath(std::move(current),std::move(state->body),font,0,count,rank,q.topic,
                choices,prefix,results,nullptr,after.get(),&visit);
        CheckRepeatExit(*path,q.branch,empty);
        RecordProgram(seen,*path);
        if(empty) {
            Check(results.retried==1 && !results.direct,"Empty trait set did not select another topic");
            break;
        }
        Check(results.direct==1 && results.accepted==q.questions,"Missing trait replies");
        const auto& changed=after->talk.vocabulary();
        const int mask=1<<q.trait;
        int word=-1;
        for(int id=1;id<=162;++id) {
            if(!words.MatchesPredicate(id,q.predicate) || !(changed.FieldInt(id,15)&mask)) continue;
            Check(word==-1 && answered.insert(id).second,"Two trait updates or a duplicate word");
            word=id;
        }
        Check(word!=-1 && (changed.FieldInt(word,14)&mask)==(i%2?0:mask),
              "Trait answer did not update its own word");
        bool printed=false;
        for(const auto& [pc,uses]:visit.operands) for(const auto& use:uses) if(use.row==word) {
            const auto part=visit.messages.at(pc).substr(use.offset,use.length);
            Check((use.field==1 || use.field==13) && !part.empty() && part==words.FieldText(word,use.field),
                  "The trait question displayed another word");
            printed=true;
        }
        Check(printed,"Missing spoken trait word");
        accepted+=results.accepted;
        state=std::move(after);
        unsigned draws=0;
        const auto interval=WaitForRepeat(state,font,0,q.topic,draws);
        Check(draws==100 && interval.runs==interval.direct+interval.retried,
              "Incomplete dispatcher interval between trait questions");
        gaps+=interval.runs;
        intervals+=draws;
    }
    Check(answered.size()==q.words && accepted==q.words*q.questions && intervals==q.words*100,
          "Incomplete trait history");
    std::cout<<"Trait exhaustion rank "<<q.rank<<" bit "<<q.trait<<" words "<<answered.size()
             <<" answers "<<accepted<<" draws "<<intervals<<" contacts "<<gaps<<" retry 1\n";
}

// Day group 1 asks for a food only when the player has not taught a
// liked one. Change just the last answer of the same lesson.
void KaeruFood(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
               const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
               ObservedProgram& seen) {
    constexpr unsigned topic=0x54438;
    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    events.SetStayDay(1,14,original.progress_flags());
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru first day food");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<256 && choice.topic_pc!=topic;++n) {
        auto available=events;
        choice=available.SelectDayGroup(draws);
    }
    Check(choice.topic_pc==topic && choice.selected_row==1,"Missing Kaeru food topic");
    for(bool liked:{false,true}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        const Answers lesson{7,0,0,0,liked?0u:4u};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,8,&lesson);
        auto& words=state->talk.vocabulary();
        words.BeginConversation();
        Check(words.FieldInt(163,7)==128 && words.FieldInt(163,12)==(liked?0x84:0x210) &&
              words.CountMatches(0x8274)==unsigned(liked) && words.MatchesPredicate(163,0x8274)==liked,
              "Kaeru ignored the food rating");
        const auto trace=talk_sweep::Track(state->talk,true);
        Counts result;
        TopicProbe visit;
        Paths path{Draws::zero,false,true};
        if(liked) visit.draws[0x92a4]={1,0,0,talk_sweep::Kind::lookup};
        else path.quiz_choices={3,2};
        RunPath(state->talk,state->body,font,4,0,0,topic,path,liked?Answers{}:Answers{2,1},
                result,&choice,nullptr,&visit);
        Check(result.direct==1 && result.accepted==(liked?0u:2u) &&
              PromptReturns(*trace,4,unsigned(liked),!liked)==Answers{0x54491} &&
              std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==(liked?0x54627u:0x54497u) && step.opcode==0x31;
              }),"Wrong Kaeru food branch or return");
        if(!liked) {
            const auto& pool=talk_sweep::ReadSpeech(state->talk).pool;
            Check(visit.options==std::vector<std::vector<std::string>>{
                      {pool.at(0x9ee4),pool.at(0x9eef),pool.at(0x9efa)},{pool.at(0x9ee4),pool.at(0x9eef)}} &&
                  visit.messages.count(0x8ed0) && visit.messages.count(0x3e5f) &&
                  !visit.messages.count(0x544b3),"Missing clarification or refusal for Kaeru's food");
        } else {
            Check(visit.draws.at(0x92a4).used==1 && visit.options.empty() &&
                  visit.messages.count(0x545f0),"Kaeru repeated the question or missed the ending");
            // The first reply uses both foods. Local 1 later holds a place.
            const auto check=[&](unsigned line,unsigned control,unsigned local,int row) {
                const auto& uses=visit.operands.at(line);
                Check(std::count_if(uses.begin(),uses.end(),[&](const auto& word) {
                    return word.control_pc==control && word.local==local && word.row==row && word.field==1 &&
                           visit.messages.at(line).substr(word.offset,word.length)==words.FieldText(row,1);
                })==1,"Kaeru used a different word in the food story");
            };
            check(0x54506,0x54508,1,163);
            check(0x54506,0x54510,3,27);
            check(0x5459b,0x5459d,1,131);
        }
        RecordProgram(seen,*trace);
    }
}

// Row 81 asks the player to enter a place. Keep the existing evening
// fixture and replay the actual place lesson up to the preference menu.
void KaeruEveningPlace(const ReturnedVisit& before,const gameplay::RoomActivityEvent& events,
                       unsigned key,const recovered::PackageView& font,
                       const TeachingPaths& ratings,ObservedProgram& seen) {
    constexpr unsigned topic=0x5ebeb;
    auto lesson=std::make_unique<ReturnedVisit>(before);
    auto path=ratings.at({64,32});
    path.push_back(3);
    capacity_test::Lesson(lesson->talk,lesson->body,font,1,164,false,path.front()+1,&path,"\x82\xc8");
    const auto& learned=lesson->talk.vocabulary();
    auto restored=std::make_unique<gameplay::RoomTalkState>(before.talk);
    auto& words=restored->vocabulary();
    words.RestoreSaveTables(learned.DictionarySaveTable(),learned.QuestionSaveTable());
    const std::string place(words.FieldText(164,1));
    Check(!place.empty() && words.FindWritten(place)==164 && words.CountMatches(0x8d8c)==1 &&
          words.MatchesPredicate(164,0x8d8c),"Missing Kaeru's disliked place after reloading the lesson");

    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru evening place");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<128 && choice.topic_pc!=topic;++n) {
        auto available=events;
        choice=available.SelectCatalogTopic(key,false,draws);
    }
    Check(choice.topic_pc==topic && choice.selected_row==81 && choice.eligible_rows.size()==8,
          "Missing Kaeru evening place in the live catalog");
    for(unsigned reply:{0u,1u,2u}) {
        auto replay=std::make_unique<gameplay::RoomTalkState>(*restored);
        const auto trace=talk_sweep::Track(*replay,true);
        TopicProbe visit;
        visit.expected_reservation=165;
        visit.entries={reply?place:std::string{}};
        Paths plan{Draws::zero,false,true};
        Answers answers{0};
        if(reply) answers.push_back(reply-1);
        Counts result;
        RunPath(std::move(*replay),lesson->body,font,4,0,0,topic,plan,answers,result,&choice,nullptr,&visit);
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const auto reached=[&](unsigned pc,Outcome outcome) {
            return std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                return step.site==pc && step.outcome==outcome;
            })==1;
        };
        Check(result.direct==1 && result.accepted==answers.size() && visit.observed_reservations==1 &&
              reached(0x5edcf,Outcome::target_frame) &&
              reached(0x5edda,reply?Outcome::jump:Outcome::fallthrough) &&
              reached(reply?0x5f048:0x5ede0,Outcome::other) &&
              visit.messages.count(0x5ef56)==unsigned(reply!=0),
              "Wrong Kaeru editor result or return");
        if(reply) {
            const auto& use=visit.operands.at(0x5edfd);
            Check(use.size()==1 && use.front().row==164 && use.front().local==6 &&
                  use.front().field==1 && use.front().control_pc==0x5ee08 &&
                  visit.messages.at(0x5edfd).substr(use.front().offset,use.front().length)==place &&
                  reached(0x5eed2,Outcome::other) && visit.options.back().size()==2 &&
                  result.alternate==unsigned(reply==2),"Kaeru lost the loaded place or follow-up");
        }
        RecordProgram(seen,*trace);
    }
}

// The evening question needs a learned joke. After either menu answer
// the script can repeat it or choose one of three other lines.
void KaeruJoke(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
               const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
               const TeachingPaths& ratings,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& words=talk.vocabulary();
    Check(!words.CountMatches(0x8e00),"Unexpected starting joke");
    const Answers lesson{15,1};
    capacity_test::Lesson(talk,state->body,font,0,163,false,16,&lesson);
    words.BeginConversation();
    Check(words.FieldInt(163,7)==32768 && words.FieldInt(163,8)==2 &&
          words.CountMatches(0x8e00)==1 && words.MatchesPredicate(163,0x8e00),
          "Kaeru did not learn an eligible joke");

    constexpr unsigned topic=0x5f049, hour=19;
    talk.SetRoomDay(2);
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
        {2026,11,20,hour,0})));
    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru evening joke");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<128 && choice.topic_pc!=topic;++n) {
        auto available=events;
        choice=available.SelectCatalogTopic(100+hour/3,false,draws);
    }
    Check(choice.topic_pc==topic && choice.selected_row==82,"Wrong Kaeru joke row");

    constexpr unsigned lines[]{0x5f127,0x5f140,0x5f15b,0x5f187};
    for(unsigned answer:{0u,1u}) for(unsigned variant=0;variant<4;++variant) for(unsigned ending:{0u,1u}) {
        auto replay=std::make_unique<gameplay::RoomTalkState>(talk);
        const auto trace=talk_sweep::Track(*replay,true);
        Counts result;
        TopicProbe visit;
        visit.draws[0x92a4]={1,0,0,talk_sweep::Kind::lookup};
        visit.draws[0x5f122]={2,unsigned(!variant)};
        if(variant) visit.draws[0x5f137]={3,variant-1};
        visit.draws[0x5f1cb]={2,ending};
        Paths path{Draws::zero,false,true};
        RunPath(std::move(*replay),state->body,font,4,0,0,topic,path,{answer},result,&choice,nullptr,&visit);
        Check(result.direct==1 && result.accepted==1 && result.alternate==answer &&
              visit.options.size()==1 && visit.options.front().size()==2 &&
              PromptReturns(*trace,4,1,false)==Answers{0x5f094} &&
              std::all_of(visit.draws.begin(),visit.draws.end(),[](const auto& pair) {
                  return pair.second.used==1;
              }),"Kaeru skipped the joke lookup, answer or draw");
        for(unsigned pc:lines)
            Check(visit.messages.count(pc)==unsigned(pc==lines[variant]),"Wrong Kaeru joke line");
        if(!variant) {
            const auto& uses=visit.operands.at(0x5f127);
            Check(uses.size()==1 && uses[0].row==163 && uses[0].local==1 && uses[0].field==1 &&
                  uses[0].control_pc==0x5f12a &&
                  visit.messages.at(0x5f127).substr(uses[0].offset,uses[0].length)==words.FieldText(163,1),
                  "Kaeru repeated a different joke");
        }
        unsigned arm=0;
        for(const auto& step:trace->program)
            if(step.site==0x5f138 && step.opcode==0x13) arm=step.arm;
        Check(arm==variant && visit.messages.count(0x5f236)==ending &&
              visit.messages.count(0x5f2e4)==1-ending &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x5f306 && step.opcode==0x31;
              }),"Wrong Kaeru joke switch, ending or return");
        RecordProgram(seen,*trace);
    }
    KaeruEveningPlace(*state,events,100+hour/3,font,ratings,seen);
}

// Kaeru 1D703 looks for a card received from a peer. A name from a
// local introduction can occupy the same row without meeting CT49E3.
void KaeruStory(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                ObservedProgram& seen) {
    enum class Entry {none, local, received, restored, removed};
    unsigned named=0, fallback=0;
    for(auto source:{Entry::none,Entry::local,Entry::received,Entry::restored,Entry::removed}) {
        const bool present=source==Entry::received || source==Entry::restored;
        auto talk=source==Entry::none || source==Entry::local ? original : ReceivedCardFrom(original,dir,0);
        auto& words=talk.vocabulary();
        if(source==Entry::local)
            Check(words.IntroduceVisitor("MINA",14140079)==601,"Wrong local visitor");
        if(source==Entry::restored)
            words=original.vocabulary().WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
        if(source==Entry::removed) Check(words.EraseFriendCard(1),"The test card was not removable");
        Check(words.CountMatches(0x49e3)==unsigned(present) && words.MatchesPredicate(601,0x49e3)==present,
              "Kaeru used the wrong friend filter");
        for(unsigned answer=0;answer<3;++answer) {
            TopicProbe visit;
            timed_question::Visit(talk,actor,font,4,457,0x1d703,false,{answer},visit,seen);
            Check(visit.messages.count(0x1d725)==unsigned(present) &&
                  visit.messages.count(0x1d735)==unsigned(!present) && visit.messages.count(0x1d78e),
                  "The card and fallback greetings did not converge");
            if(present) {
                const auto& names=visit.operands.at(0x1d725);
                Check(names.size()==1 && names[0].row==601 && names[0].field==1 && names[0].local==0,
                      "The opening did not name the card owner");
                visit.Expect(0x1d725,"MINA");
                ++named;
            } else {
                Check(visit.messages.at(0x1d735).find("MINA")==std::string::npos,"Stale name after card change");
                ++fallback;
            }
        }
    }
    std::cout<<"Kaeru childhood named "<<named<<" fallback "<<fallback<<" restored 3 removed 3\n";
}

// In the ordinary creature conversation, declining to name a creature
// can refer to the player's town. Use the actual second answer with and
// without the earlier calendar lesson. Its lookup is not the editor filter.
void KaeruResident(const gameplay::RoomTalkState& room,const gameplay::ColdRoomActor& body,
                   const recovered::PackageView& font,bool known,ObservedProgram& seen) {
    TopicProbe reply;
    CheckProfileTopic(room,body,font,4,98,0x48baa,{1},reply,{},seen);
    Check(reply.messages.count(0x48dbc) && reply.messages.count(0x48e3d) &&
          reply.messages.count(0x48df0)==unsigned(known) && reply.messages.count(0x48e11)==unsigned(known) &&
          !reply.messages.count(0x48c43),"The creature question ignored the residence");
    if(known) {
        const auto& terms=reply.operands.at(0x48df0);
        Check(terms.size()==1 && terms.front().row==163 && terms.front().field==1 &&
              terms.front().local==6,"The creature reply used a different place");
        reply.Expect(0x48df0,std::string(room.vocabulary().FieldText(163,1)));
    }
}

// The evening question asks for a learned residence. Start each answer
// from the completed address lesson and the same eligible calendar row.
void KaeruEvening(const std::filesystem::path& dir,ReturnedVisit& state,
                  const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x5e59a, hour=19;
    auto& talk=state.talk;
    talk.SetRoomDay(2);
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
        {2026,11,20,hour,0})));
    auto& words=talk.vocabulary();
    words.BeginConversation();
    Check(words.CountMatches(0x8cae)==1 && words.MatchesPredicate(163,0x8cae),
          "Kaeru needs the learned address for the evening question");

    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru evening after the address lesson");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<128 && choice.topic_pc!=topic;++n) {
        auto available=events;
        choice=available.SelectCatalogTopic(100+hour/3,false,draws);
    }
    Check(choice.topic_pc==topic && choice.selected_row==78 && !choice.progress_on_success,
          "Missing Kaeru evening row");

    for(unsigned answer:{0u,1u}) {
        auto replay=std::make_unique<gameplay::RoomTalkState>(talk);
        const auto trace=talk_sweep::Track(*replay,true);
        Counts result;
        TopicProbe visit;
        visit.draws[0x92a4]={1,0,0,talk_sweep::Kind::lookup};
        Paths path{Draws::zero,false,true};
        RunPath(std::move(*replay),state.body,font,4,0,0,topic,path,{answer},result,&choice,nullptr,&visit);
        const auto& names=visit.operands.at(0x5e624);
        Check(result.direct==1 && result.accepted==1 && visit.draws.at(0x92a4).used==1 &&
              PromptReturns(*trace,4,1,false)==Answers{0x5e5f8} &&
              std::count_if(names.begin(),names.end(),[&](const auto& word) {
                  return word.row==163 && word.local==1 && word.field==1 && word.control_pc==0x5e626 &&
                         visit.messages.at(0x5e624).substr(word.offset,word.length)==words.FieldText(163,1);
              })==1,"Kaeru did not use the learned address in the evening");
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        Check(visit.options.size()==1 && visit.options.front().size()==2 &&
              visit.messages.count(0x5e755)==unsigned(!answer) && visit.messages.count(0x5e8e8)==answer &&
              std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==0x5e65f && step.opcode==0x11 &&
                         step.outcome==(answer?Outcome::jump:Outcome::fallthrough);
              })==1 && std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x5e911 && step.opcode==0x31;
              }),"Wrong Kaeru evening answer or return");
        RecordProgram(seen,*trace);
    }
}

// The calendar asks where the player lives. Its entry supplies both the
// place class and the residence flag. A free place lesson alone cannot
// substitute for the answer to this question.
void Residence(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
               const gameplay::ColdRoomActor& actor,
               const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    struct Script {
        unsigned entry,lookup,first,yes,no;
    };
    constexpr Script rooms[]{
        {0x11ceb,0x2de3,0x11ad8,0x11b35,0},
        {0x126e2,0x2eb5,0x124ea,0x12511,0},
        {0x122be,0x2b79,0x11ebc,0x12006,0x120fc},
        {0x12cf5,0x2ade,0x12adf,0x12b29,0},
        {0x12831,0x2cf5,0x1254d,0x125db,0x1266e}
    };
    const auto& route=rooms[species];
    const std::string name="\x82\xc9\x82\xcc";
    const unsigned variants=route.no?2:1;
    for(unsigned reply=0;reply<variants;++reply) {
        auto talk=std::make_unique<gameplay::RoomTalkState>(original);
        auto after=std::make_unique<ReturnedVisit>();
        const auto trace=talk_sweep::Track(*talk,true);
        TopicProbe visit;
        visit.expected_reservation=163;
        visit.entries={name};
        Paths plan{Draws::zero,false,true};
        plan.quiz_choices={3,2,5};
        Answers answers{0,0,0};
        if(route.no) {
            plan.quiz_choices.push_back(2);
            answers.push_back(reply);
        }
        Counts result;
        RunPath(std::move(*talk),actor,font,species,1,0,route.entry,plan,answers,result,
                nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(result.direct==1 && result.accepted==answers.size() && visit.observed_reservations==1 &&
              after->talk.learned_word_row()==163 && words.FieldText(163,1)==name && words.FieldText(163,2)==name &&
              words.FieldInt(163,7)==64 && words.FieldInt(163,8)==0x120 &&
              words.MatchesPredicate(163,route.lookup),"Wrong address from the calendar question");
        const auto& mention=visit.operands.at(route.first);
        Check(mention.size()==1 && mention.front().row==163 && mention.front().field==1 &&
              visit.messages.count(route.yes)==unsigned(!reply) && visit.messages.count(route.no)==reply,
              "The residence reply lost the town or took the wrong answer");
        visit.Expect(route.first,name);
        RecordProgram(seen,*trace);
        if(species==4) {
            Check(!original.vocabulary().CountMatches(0x8cae),"Unexpected starting address for Kaeru");
            KaeruResident(after->talk,after->body,font,true,seen);
            KaeruEvening(dir,*after,font,seen);
        }
    }
    if(species==4) {
        KaeruResident(original,actor,font,false,seen);
        std::cout<<"Kaeru creature residence 2 unregistered 1 mentions 2\n";
    }
    std::cout<<"Residence actor "<<species<<" town 163 class 64 detail 288 answers "<<variants<<'\n';
}
} // namespace known_word
