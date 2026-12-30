// Stream two full passes through a resident's ordinary list. Each new
// conversation keeps the preceding actor, vocabulary and script state.
namespace roster_history {
using List = gameplay::RoomFallbackList;

std::vector<unsigned> Entries(const std::filesystem::path& dir, unsigned actor, unsigned count) {
    constexpr const char* names[]{"toro","robo","usagi","inu","kaeru"};
    std::ifstream input(dir/(std::string(names[actor])+"-fallback-list.bin"),std::ios::binary);
    auto word=[&]() {
        std::uint32_t x{};
        for (unsigned shift=0;shift<32;shift+=8) {
            const int c=input.get();
            Check(c>=0,"Incomplete ordinary list");
            x|=unsigned(c)<<shift;
        }
        return x;
    };
    Check(word()==0x324c4652 && word()==(0x90000000u|count),"Wrong history list");
    std::vector<unsigned> result;
    for (unsigned i=0;i<count;++i) {
        const auto entry=word();
        Check(entry>>28==7,"Expected a procedure in the history list");
        result.push_back(entry);
    }
    Check(word()==0x90000064 && std::set<unsigned>(result.begin(),result.end()).size()==count,
          "Ordinary list must start with distinct topics and 100 history cells");
    return result;
}

struct History {
    const List& initial;
    const std::vector<unsigned> entries;
    std::array<unsigned,100> ring{};
    unsigned draws{},restores{},expired{};

    void CheckState(const List& actual) const {
        const auto table=actual.SaveTable();
        const auto& body=table.children.at(0);
        const unsigned cursor=draws%100;
        Check(body.word==(0x90000064u|(cursor<<14)) && body.children.size()==100,
              "Incorrect cursor in the ordinary history");
        for (unsigned i=0;i<100;++i)
            Check(body.children[i].word==ring[i],"Ordinary history wrote to the wrong cell");
        Check(actual.CandidateCount()==entries.size()-std::min(draws,100u),
              "A previous conversation was dropped too early or stayed excluded");
        Check(gameplay::EncodeKscSaveGraph(actual.PartnerSaveTable().children.at(0))==
              gameplay::EncodeKscSaveGraph(initial.PartnerSaveTable().children.at(0)),
              "An ordinary question changed the independent partner list");
    }

    void RoundTrip(List& actual) {
        auto bytes=gameplay::EncodeKscSaveGraph(actual.SaveTable().children.at(0));
        std::size_t used=0;
        auto body=gameplay::DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
        Check(used==bytes.size() && used==404,"Incorrect ordinary history byte count");
        auto fresh=initial;
        fresh.RestoreSaveTable({0xb0000000u,{}, {std::move(body)}});
        CheckState(fresh);
        actual=std::move(fresh);
        ++restores;
    }

    void Draw(gameplay::RoomTalkState& talk,unsigned bound) {
        const unsigned i=draws%unsigned(entries.size());
        const unsigned expected=entries[i];
        // Ascending order. The preceding 100 values are excluded, wrapping
        // from the tail on the second pass. Earlier ranks remain available.
        const unsigned rank=i<100 ? 0u : i-100;
        auto& actual=talk.fallback_list();
        Check(bound==entries.size()-std::min(draws,100u) &&
              std::find(ring.begin(),ring.end(),expected)==ring.end(),"Invalid active history window");
        const auto evicted=ring[draws%100];
        talk.SupplyRandom(rank);
        ring[draws++%100]=expected;
        CheckState(actual);
        if (evicted) {
            const unsigned evicted_index=(draws-101)%unsigned(entries.size());
            const unsigned eligible_rank=std::min(evicted_index,unsigned(entries.size())-101);
            auto copy=actual;
            Check((copy.Consume(eligible_rank)|0x70000000u)==evicted,"Wrong topic after history expiry");
            ++expired;
        }
        if (draws%100==99 || draws%100<=1) RoundTrip(actual);
    }
};

// Track conversation variants on residents with prior lessons and real history.
// Copies can branch only between contacts, while no VM frame is live.
using Profile = roster_sweep::Profile;

enum class Replies { standard, last_first, second, speech, teach, teach_other };

void CheckRun(unsigned actor,Profile stage,unsigned roots,const roster_sweep::Counts& results) {
    const auto& c=results;
    Check(c.errors==0 && !c.sampled_out && !c.unstarted && !c.unreached && c.timeouts==c.menus &&
          c.trials==c.direct+c.retried+c.refused+c.recovered && ((!roots && !c.trials) || (roots && c.trials>=roots)),
          "Incomplete contact replay");
    std::cout<<"room_repeat actor="<<actor<<" profile="<<static_cast<unsigned>(stage)<<" roots="<<roots
             <<" paths="<<c.trials<<" direct="<<c.direct<<" retry="<<c.retried<<" refused="<<c.refused
             <<" recover="<<c.recovered<<" menus="<<c.menus<<" labels="<<c.labels
             <<" deadlines="<<c.timeouts<<" choices="<<c.planned<<std::endl;
    roster_sweep::WriteQuestions(c,actor,stage);
}

// Selectors skip the last 100 topics, including declined attempts. Observe an
// entry once before the pass and once after it first leaves this live ring.
struct Revisit {
    const std::set<unsigned> selected;
    const Replies policy;
    const std::optional<Profile> initial;
    const Profile returning;
    const bool follow;
    std::set<unsigned> seen;
    roster_sweep::Counts counts,queued;
    unsigned followups{},polls{},max_depth{};

    bool Teaching() const { return policy==Replies::teach || policy==Replies::teach_other; }

    bool Entering(unsigned draws,unsigned count) const {
        return Teaching() && draws && selected.count((draws-1)%count);
    }

    unsigned Answer(const gameplay::RoomTalkState& talk,bool first,unsigned choices,unsigned draws,unsigned count) const {
        if(Teaching() && !Entering(draws,count)) return choices>2 ? 2u : 0u;
        switch(policy) {
        case Replies::teach: return 0u;
        case Replies::teach_other: {
            // The first reply can change the next conversation even after
            // eviction from the selector. Leave the lesson prompts enabled.
            const auto pc=talk_sweep::Observe(talk).resume;
            return unsigned(pc==0x14ee8 || pc==0x1459e);
        }
        case Replies::standard: return first ? 0u : choices-1;
        case Replies::last_first: return first ? choices-1 : 0u;
        case Replies::second: return choices>1 ? 1u : 0u;
        case Replies::speech:
            // Choose a new suffix, accept the first preset and confirm it.
            return talk_sweep::Observe(talk).resume==0x56d13u ? 1u : 0u;
        }
        throw std::logic_error("Unknown contact reply policy");
    }

    void Probe(const recovered::PackageView& font,unsigned actor,const History& history,
               const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& body,
               recovered::RngNativeOwner& rng) {
        const auto start=history.draws;
        if(!start && !initial) return;
        if(start && (start<=history.ring.size() || seen.size()==selected.size())) return;
        auto excluded=[&](unsigned entry) {
            return std::find(history.ring.begin(),history.ring.end(),entry)!=history.ring.end();
        };
        for(unsigned index:selected) {
            if(seen.count(index) || (start && start<=index+history.ring.size())) continue;
            const auto entry=history.entries.at(index);
            Check(!excluded(entry),"A topic is still on the exclusion list");
            unsigned rank=0;
            for(unsigned k=0;k<index;++k) if(!excluded(history.entries[k])) ++rank;
            const auto& current=talk.fallback_list();
            auto snapshot=current;
            const auto target=snapshot.Consume(rank);
            Check((target|0x70000000u)==entry,"Revisit selected a different procedure");
            if(start && policy==Replies::speech && index==14) {
                const auto speech=talk_sweep::ReadSpeech(talk);
                Check(!speech.nil && speech.suffix!=speech.pool.at(0),"Unchanged suffix on second question");
            }
            roster_sweep::DelayedVisit next;
            roster_sweep::Exercise(font,actor,rank,talk,body,current,target,counts,true,
                                   follow ? &next : nullptr,0,Teaching());
            // A learned word can queue this same topic for another contact.
            // Continue only from the actual lesson's state and queue outcome.
            for(unsigned depth=1;next.talk;++depth) {
                Check(depth<=4,"Unexpected number of consecutive lessons");
                std::optional<unsigned> chosen;
                for(unsigned attempt=0;!chosen && attempt<500;++attempt) {
                    chosen=next.queue.Pop(rng);
                    ++polls;
                }
                Check(chosen && *chosen==target,"The original contact did not return from its queue");
                roster_sweep::DelayedVisit future;
                roster_sweep::Exercise(font,actor,rank,*next.talk,*next.actor,next.talk->fallback_list(),
                                       *chosen,queued,true,&future,depth);
                ++followups;
                max_depth=std::max(max_depth,depth);
                next=std::move(future);
            }
            Check(seen.insert(index).second,"Duplicated revisited entry");
            history.CheckState(talk.fallback_list());
        }
        if(!start) {
            Check(seen==selected,"Missing initial contact");
            CheckRun(actor,*initial,unsigned(seen.size()),counts);
            counts={};
            seen.clear();
        }
    }

    void Finish(unsigned actor) const {
        Check(seen==selected,"Missing repeat contact");
        CheckRun(actor,returning,unsigned(seen.size()),counts);
        if(follow) {
            Check(followups<=polls && max_depth<=followups,"Invalid pending topic counts");
            std::cout<<"room_queued actor="<<actor<<" contacts="<<followups<<" polls="<<polls
                     <<" depth="<<max_depth<<std::endl;
            CheckRun(actor,Profile::pending,followups,queued);
        }
    }
};

// The standard list, one new lesson and an empty primary filter reach
// three different word sources after the selector exhausts its tries.
enum class WordSource { standard, taught, player };
void ThirdAttempt(gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
                  const recovered::PackageView& font,unsigned actor,const History& initial,
                  WordSource source) {
    // These are positions in the original order before exclusions. Toro
    // skips two later-day topics. The other checks include prior topics,
    // a missing flag for Robo and time of day for Kaeru.
    constexpr unsigned positions[][3]{
        {846,847,1052}, {266,267,268}, {234,235,236}, {249,253,354}, {417,418,419}
    };
    constexpr unsigned seen[]{1u<<4,0,0x1c0,0x83,0};
    if (seen[actor]) {
        auto already_seen=talk.ContactHistoryTables();
        auto& flags=already_seen[1].children.at(0).children[0];
        flags.word=0x20000000u | seen[actor];
        talk.RestoreContactHistory(already_seen,talk.ProgressFlagWords());
    }
    auto& words=talk.vocabulary();
    if (source==WordSource::taught) capacity_test::Lesson(talk,body,font,0,163);
    if (source==WordSource::player) {
        // Only this negative control removes the primary predicate bit.
        for (unsigned i=0;i<600;++i)
            if (const auto flags=words.FieldInt(i,0);flags&4)
                words.WriteNumber(i,0,flags&~4);
    }
    const unsigned expected=source==WordSource::player ? 600u : source==WordSource::taught ? 163u : 1u;
    const auto usage=words.FieldInt(expected,4);
    Check(words.FieldInt(expected,15)==0,"Expected a word with no prior trait question");
    auto history=initial;
    const unsigned backup=actor==0 ? 0x2626 : actor==1 ? 0x2627 : 0x263c;
    Check(actor>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
          "No ordinary dispatcher for retry check");
    unsigned previous=0,questions=0,delay=0,reply=0,slot=0;
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+actor,1,"Ordinary retry");
    for (unsigned tick=0;!talk.finished();++tick) {
        Check(tick<20000 && !talk.ordinary_frontier() && !talk.word_entry_requested(),
              "Retry left the ordinary question path");
        if (const auto bound=talk.random_requested()) {
            if (talk_sweep::Observe(talk).kind==talk_sweep::Kind::roster) {
                unsigned i=history.draws;
                Check(i<3 && *bound==initial.entries.size()-i,"Wrong remaining list after rejection");
                const unsigned pos=positions[actor][i];
                talk.SupplyRandom(pos-i);
                history.ring[i]=history.entries.at(pos);
                ++history.draws;
                history.CheckState(talk.fallback_list());
            } else talk.SupplyRandom(0);
        }
        unsigned buttons=0;
        if (talk.answer_interactive() && !previous) {
            Check(history.draws==3 && !delay,"Question outside the third-attempt handler");
            buttons=0x2000;
            ++questions;
        }
        if (const auto action=talk.actor_command()) Check(body.Request(*action),"Invalid retry motion");
        if (!body.Advance()) throw std::runtime_error(body.error());
        talk.SetActorField50(int(body.source_field50()));
        talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
        if (!talk.error().empty()) throw std::runtime_error(talk.error());
        previous=buttons;
        const auto pause=talk_sweep::Observe(talk);
        if (pause.resume==backup+51) {
            Check(pause.block==backup && pause.caller==backup+119,"Lost the retry owner");
            if (!delay) slot=talk_sweep::RetryRow(talk);
            ++delay;
        }
        if (delay==60 && pause.caller==backup+55 && talk.message_pc()) reply=talk.message_pc();
    }
    std::cout<<"retry_question actor="<<actor<<" source="<<int(source)<<" draws="<<history.draws
             <<" row="<<slot<<" answers="<<questions<<" delay="<<delay<<" reply="<<reply
             <<" selected="<<words.FieldInt(slot,4)-usage<<" flags="<<words.FieldInt(slot,15)<<std::endl;
    Check(slot==expected && words.FieldInt(slot,15)==1 &&
          words.FieldInt(slot,4)==usage+int(source!=WordSource::player),
          "Wrong word, usage or recorded trait after the last attempt");
    Check(history.draws==3 && delay==60 && reply && questions==1 && talk.ordinary_source_return() &&
          !talk.ordinary_active() && !talk.ordinary_rejected() && !talk.TakeContactRecovery(),
          "Fallback question or closing response incomplete");
    history.CheckState(talk.fallback_list());
}

// Both the initial and the repeated call to list entry 973 read flag 83.
// Capture what the unmodified room actually stored, before the draw and
// at the active question. Do not mark the skipped prompt as answered.
struct SeenBeforeQuestion {
    unsigned draws{},answers{};
    std::shared_ptr<const gameplay::RoomScriptVisits> path;
    static bool Seen(const gameplay::RoomTalkState& talk) {
        const auto data=talk.ContactHistoryTables();
        const auto& flags=data.at(1).children.at(0).children;
        Check(flags.size()==6,"Unexpected ordinary flag array");
        return (flags.at(83/28).word&(1u<<(83%28)))!=0;
    }
    void Draw(gameplay::RoomTalkState& talk) {
        Check(!path && answers==draws,"Another draw before the guarded prompt");
        path=talk_sweep::Track(talk,true);
        Check(Seen(talk)==bool(draws),"Incorrect prior state for ordinary topic 973");
        ++draws;
    }
    void Answer(gameplay::RoomTalkState& talk) {
        const auto p=talk_sweep::Observe(talk);
        if(p.block!=0x1e581) return;
        Check(Seen(talk) && p.resume==0x1e765 && answers+1==draws,
              "Flag 83 was not set before the second branch");
        Check(path && !path->program.empty(),"Missing instructions before the guarded prompt");
        std::cout<<"guard_path "<<answers;
        for(const auto& point:path->program) std::cout<<' '<<((point.site<<8)|point.opcode);
        std::cout<<std::endl;
        ++answers;
    }
    void Returned(gameplay::RoomTalkState& talk) {
        if(!path) return;
        // The printed guard trace ends at the prompt. Keep observing the
        // actual reply until control returns to the ordinary dispatcher.
        unsigned exits=0;
        for(const auto& point:path->program) {
            Check(point.site<0x1e5a1 || point.site>=0x1e6bc,"Entered the skipped rank 973 question");
            if(point.site==0x1e7c7 && point.opcode==0x31) ++exits;
        }
        Check(answers==draws && exits==1 && Seen(talk),"Unexpected rank 973 return or flag");
        path.reset();
        talk_sweep::Track(talk);
    }
    void Finish() const {
        Check(draws==2 && answers==2 && !path,"Missing first or repeated ordinary topic 973");
        std::cout<<"room_seen actor=0 rank=973 draws="<<draws<<" replies="<<answers<<" skipped=2"<<std::endl;
    }
};

// Fork between contacts after one complete pass and 87 further draws.
// The oldest two topics (499, 500) replace the two refused topics in the
// candidate list as the selector writes slot 99 and then slot 0.
void InuAtWrap(const recovered::PackageView& font,const History& history,
               const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& body) {
    const auto clear=[](const gameplay::RoomTalkState& t) {
        return !(t.ContactHistoryTables().at(1).children.at(0).children.at(0).word & 0xffu);
    };
    Check(history.draws==599 && history.entries.size()==512 && clear(talk),
          "Unexpected Inu history after visiting every topic");
    for(unsigned relation:{1u,3u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{talk,body});
        const Answers path{1,0,relation,0,0,0};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,2,&path);
        const bool partner_first=relation==3;
        Check(clear(state->talk) &&
              state->talk.vocabulary().FieldInt(163,8)==(partner_first ? 34 : 14),
              "Inu's lesson changed the flags or missed the partner");
        const auto& roster=state->talk.fallback_list();
        history.CheckState(roster);
        // Original indices 87..498 are eligible. Taking 261 first shifts
        // 479 down one place because the newly eligible 499 follows both.
        const unsigned first=partner_first ? 174u : 392u;
        const unsigned second=partner_first ? 391u : 174u;
        auto remaining=roster;
        const auto root=remaining.Consume(first);
        Check(root==(partner_first ? 0x3244eu : 0x18073u) &&
              remaining.Consume(second)==(partner_first ? 0x18073u : 0x3244eu) &&
              HistoryCursor(remaining)==1 && remaining.CandidateCount()==412,
              "Wrong Inu refusal pair across the history wrap");

        roster_sweep::Counts calls;
        calls.dispatch.enabled=true;
        for(unsigned slot=0;slot<412;++slot) {
            // The complete third list is 87..500 except 261 and 479.
            // Reusing a numeric rank must still select a different topic.
            const unsigned index=87+slot+unsigned(slot>=174)+unsigned(slot>=391);
            auto copy=remaining;
            Check((copy.Consume(slot)|0x70000000u)==history.entries.at(index),
                  "Wrong Inu third candidate after the two exclusions");
            roster_sweep::Plan plan{root};
            roster_sweep::Trial(font,3,first,state->talk,state->body,roster,plan,{},calls,
                                nullptr,0,{second,slot});
            const auto& d=calls.dispatch;
            Check(!calls.errors && calls.retried==slot+1 && d.accepted==slot+1 &&
                  d.reselected==2*(slot+1) && d.declined==d.reselected && !d.last_resort,
                  "Inu failed to accept a third topic after the history wrap");
        }
    }
}

void Verify(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,
            gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,const List& roster,Revisit* revisit=nullptr,
            bool first_pass=false) {
    History history{roster,Entries(dir,actor,roster.CandidateCount())};
    history.CheckState(talk.fallback_list());
    if(!revisit && !first_pass) {
        for(auto source:{WordSource::standard,WordSource::taught,WordSource::player})
            ThirdAttempt(talk,body,font,actor,history,source);
    }
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+actor,1,"Ordinary history");
    unsigned conversations=0,answers=0,editors=0,retries=0,messages=0;
    const auto count=roster.CandidateCount();
    const unsigned backup=actor==0 ? 0x2626 : actor==1 ? 0x2627 : 0x263c;
    unsigned after_limit=0,delayed=0,post_delay=0;
    SeenBeforeQuestion flags;
    const bool check_flags=revisit && revisit->returning==Profile::alternate;
    bool need_inu_wrap=actor==3 && !revisit && !first_pass;
    try {
        while (history.draws<(first_pass ? count : count*2)) {
            const auto start=history.draws;
            if(need_inu_wrap && start==599) {
                InuAtWrap(font,history,talk,body);
                need_inu_wrap=false;
            }
            if(revisit) revisit->Probe(font,actor,history,talk,body,rng);
            Check(actor>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
                  "Cannot open the next ordinary contact");
            unsigned last=0,previous=0,delay=0,reply=0;
            for (unsigned tick=0;!talk.finished();++tick) {
                if (!talk.error().empty()) throw std::runtime_error(talk.error());
                if (auto stop=talk.ordinary_frontier())
                    throw std::runtime_error("Unhandled conversation procedure "+std::to_string(*stop));
                Check(tick<20000,"Repeated conversation stopped advancing");
                if (auto bound=talk.random_requested()) {
                    if (talk_sweep::Observe(talk).kind==talk_sweep::Kind::roster) {
                        if(check_flags && history.draws%count==973) flags.Draw(talk);
                        history.Draw(talk,*bound);
                    } else {
                        Check(*bound>0,"Empty secondary draw");
                        talk.SupplyRandom(rng.NextC3234()%*bound);
                    }
                }
                if (talk.word_entry_requested()) {
                    Check(!talk.visitor_phone_requested(),"Unexpected visitor editor");
                    constexpr std::string_view words[]{"\x82\xc9","\x82\xcb","\x82\xcc","\x82\xcd",
                                                       "\x82\xd0","\x82\xd3","\x82\xd6","\x82\xd9"};
                    const auto word=revisit && revisit->Entering(history.draws,count) ?
                                    words[editors%std::size(words)] : std::string_view{};
                    talk.FinishWordEntry(word,word);
                    ++editors;
                }
                unsigned buttons=0;
                if (talk.answer_interactive() && !previous) {
                    const auto choices=talk.answer_options().size();
                    Check(choices>0,"No options on a visible question");
                    const auto target=revisit ? revisit->Answer(talk,start<count,unsigned(choices),history.draws,count) :
                                               (start<count ? 0u : unsigned(choices)-1);
                    buttons=talk.answer_cursor()==target ? 0x2000u : 0x40u;
                    if (buttons==0x2000) {
                        if(check_flags) flags.Answer(talk);
                        ++answers;
                    }
                }
                if (const auto action=talk.actor_command()) Check(body.Request(*action),"Invalid history action");
                if (!body.Advance()) throw std::runtime_error(body.error());
                talk.SetActorField50(int(body.source_field50()));
                talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
                if (history.draws-start==3) {
                    const auto pause=talk_sweep::Observe(talk);
                    if (pause.resume==backup+51) {
                        Check(pause.block==backup && pause.caller==backup+119,"Wrong retry question owner");
                        ++delay;
                    }
                    if (delay==60 && pause.caller==backup+55 && talk.message_pc()!=last && talk.message_pc()) ++reply;
                }
                previous=buttons;
                if (last!=talk.message_pc()) {
                    last=talk.message_pc();
                    if (last) ++messages;
                }
            }
            Check(talk.ordinary_source_return() && !talk.ordinary_active() && !talk.ordinary_rejected() &&
                  !talk.TakeContactRecovery() && history.draws>start,"Expected a normal dispatcher return");
            if(check_flags) flags.Returned(talk);
            history.CheckState(talk.fallback_list());
            Check(history.draws-start<=3,"More than three source attempts");
            if (delay) {
                Check(delay==60 && reply==1,"Unexpected wait or reply count after three refusals");
                ++after_limit;
                delayed+=delay;
                post_delay+=reply;
            }
            ++conversations;
            retries+=history.draws-start-1;
        }
    } catch (const std::exception& e) {
        const auto p=talk_sweep::Observe(talk);
        std::cerr<<"history_failure actor="<<actor<<" draws="<<history.draws<<" returns="<<conversations
                 <<" resume="<<std::hex<<p.resume<<" owner="<<p.topic<<" message="<<talk.message_pc()
                 <<std::dec<<" reason="<<e.what()<<std::endl;
        throw;
    }
    Check(!need_inu_wrap,"Missing Inu history wrap between contacts");
    if(check_flags) flags.Finish();
    if(revisit) revisit->Finish(actor);
    Check(history.draws==conversations+retries && history.expired+100==history.draws &&
          answers && messages && history.restores,"Insufficient ordinary history evidence");
    if(first_pass) {
        Check(actor==2 && !revisit && count==490 && conversations==count && !retries && !after_limit,
              "Usagi must complete all 490 first choices without an earlier replacement");
        return;
    }
    std::cout<<"room_history actor="<<actor<<" entries="<<count<<" draws="<<history.draws
             <<" returns="<<conversations<<" retries="<<retries<<" messages="<<messages
             <<" answers="<<answers<<" editors="<<editors<<" expired="<<history.expired
             <<" restores="<<history.restores<<" cursor="<<history.draws%100
             <<" limit="<<after_limit<<" delayed="<<delayed<<" replies="<<post_delay<<std::endl;
}
} // namespace roster_history
