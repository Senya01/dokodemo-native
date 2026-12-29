// Discover real pauses, then replay each sibling from the untouched contact
// dispatcher. One witness per observed edge avoids a Cartesian product of
// unrelated word, phrase and quiz choices. Do not fork a live VM with shared cells.
namespace roster_sweep {
using talk_sweep::Kind;
using talk_sweep::Pause;
using Talk=gameplay::RoomTalkState;
using Actor=gameplay::ColdRoomActor;

struct Site {
    Pause p;
    unsigned bound;
    std::vector<std::string> labels;
    auto key() const { return std::tie(p.kind,p.resume,p.topic,p.caller,bound,labels); }
    bool operator<(const Site& other) const { return key()<other.key(); }

    unsigned size() const { return bound+unsigned(p.kind==Kind::ask); }
    unsigned choice(unsigned i,bool teach) const {
        if (p.kind==Kind::ask) return i==bound ? 0 : i+1; // Expire the SELECT clock last.
        if (p.kind==Kind::editor && !teach) return i;
        return bound-1-i;
    }
};

struct Branches {
    std::set<unsigned> attempted,finished;
};
using Sites=std::map<Site,Branches>;
struct Decision { Sites::value_type* site; unsigned value; };
using Path=std::vector<Decision>;

// The dispatcher asks for another subject only after the selected procedure
// has returned and the conditional branch following its call has been taken.
struct RosterPick { std::size_t draw; unsigned target; };
struct DispatchCheck {
    bool enabled=false;
    unsigned accepted{},reselected{},declined{},last_resort{};

    void Verify(unsigned actor,const gameplay::RoomScriptVisits& log,
                const std::vector<RosterPick>& picks,std::optional<unsigned> recovery) {
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const auto& path=log.program;
        constexpr unsigned dispatchers[]{0x2660,0x2661,0x2676,0x2676,0x2676};
        const auto base=dispatchers[actor];
        Check(!picks.empty() && picks.size()<=3,"Unexpected number of F6 selections");
        auto at=[&](std::size_t i,unsigned delta,unsigned op,Outcome outcome=Outcome::other) {
            Check(i<path.size() && path[i].site==base+delta && path[i].opcode==op &&
                  path[i].outcome==outcome,"Unexpected F6 continuation");
        };
        bool returned=false;
        for(std::size_t n=0;n<picks.size();++n) {
            const auto [i,entry]=picks[n];
            at(i,23,0xf6);
            at(i+1,27,0x51);
            at(i+2,28,0x98);
            at(i+3,31,0x23,Outcome::target_frame);
            Check(i+4<path.size() && path[i+4].site==entry && path[i+4].opcode==0x30,
                  "F6 did not enter the selected procedure");
            const auto stop=n+1<picks.size()?picks[n+1].draw:path.size();
            auto j=i+5;
            while(j<stop && path[j].site!=base+32) ++j;
            if(recovery) {
                // Both nil-word exits in Usagi bypass the subject return. A
                // subsequent contact must begin again from the room handler.
                Check(actor==2 && entry==0x3ea2a && picks.size()==1 && j==stop &&
                      (*recovery==0x3ebd6 || *recovery==0x3ec84) &&
                      path.back().site==*recovery-5 && path.back().opcode==0x20 &&
                      path.back().outcome==Outcome::no_target_frame,"Unexpected guarded contact exit");
                return;
            }
            Check(j<stop && path[j-1].opcode==0x31,"Missing F6 procedure return");
            at(j,32,0x89);
            if(j+1<stop && path[j+1].outcome==Outcome::fallthrough) {
                at(j+1,33,0x11,Outcome::fallthrough);
                at(j+2,37,0x99);
                at(j+3,40,0x84);
                at(j+4,41,0x51);
                at(j+5,42,0x87);
                at(j+6,43,0x70);
                at(j+7,44,0x31);
                Check(n+1==picks.size(),"A successful F6 subject was retried");
                returned=true;
                break;
            }
            at(j+1,33,0x11,Outcome::jump);
            // FD1 resets the vocabulary in the native handler and resumes inline.
            at(j+2,45,0x21,Outcome::no_target_frame);
            j+=3;
            at(j,49,0x91);
            at(j+1,52,0x53);
            at(j+2,53,0x10);
            at(j+3,7,0x90);
            at(j+4,10,0x80);
            at(j+5,12,0xc2);
            at(j+6,13,0x11,n==2?Outcome::jump:Outcome::fallthrough);
            if(n<2) {
                at(j+7,17,0x99);
                at(j+8,20,0x90);
                Check(n+1<picks.size() && j+9==stop,"Missing the next F6 draw");
                ++reselected;
            } else {
                at(j+7,57,0x21,Outcome::target_frame);
                // The backup starts at a separate local procedure, before the dispatcher.
                constexpr unsigned backup[]{0x2626,0x2627,0x263c,0x263c,0x263c};
                Check(j+8<stop && path[j+8].site==backup[actor] && path[j+8].opcode==0x30,
                      "Wrong fallback after three declines");
                j+=9;
                while(j<stop && path[j].site!=base+61) ++j;
                Check(j<stop && path[j-1].opcode==0x31,"Missing fallback return");
                at(j,61,0x99);
                at(j+1,64,0x84);
                at(j+2,65,0x51);
                at(j+3,66,0x87);
                at(j+4,67,0x70);
                at(j+5,68,0x31);
                ++last_resort;
            }
            ++declined;
        }
        Check(returned || picks.size()==3,"Missing the conversation after three declines");
        accepted+=returned;
    }
};

struct Counts {
    DispatchCheck dispatch;
    unsigned calendar_arrivals{};
    ObservedProgram* after_decline{};
    gameplay::RoomScriptVisits direct_visits;
    ObservedProgram commands_seen;
    std::set<std::pair<unsigned,unsigned>> direct_answers;
    unsigned trials{},direct{},retried{},refused{},retry_steps{},errors{},unreached{};
    unsigned planned{},unstarted{},recovered{};
    unsigned wide_sites{},wide_values{},max_bound{};
    std::set<unsigned> recovered_sites;
    unsigned from_nil{},from_preset{},from_editor{};
    unsigned menus{},labels{},timeouts{},submissions{},cancellations{},draws{},lookups{},sampled_out{};
    std::set<unsigned> targets,messages,commands;
    // Direct instructions in each original procedure are counted separately
    // from choices exposed by its helpers and by subsequent fallback attempts.
    std::array<std::set<unsigned>,4> sites;
    std::array<std::set<std::pair<unsigned,unsigned>>,4> choices;
};

struct Plan {
    unsigned root;
    bool teach{};
    Sites sites;
    // A numeric draw can expose 20,001 results. Keep one prefix per site,
    // producing its siblings in discovery order as the dispatcher needs them.
    struct Family { Path before; Sites::value_type* site; unsigned next; };
    std::vector<Family> queue;
    std::size_t next_family{};
    std::map<unsigned,Path> returned;

    // A prompt reached after an expired earlier question can also be
    // reached after a word has been supplied. Keep one returning prefix
    // per question for a second pass over labels seen only on a retry
    // or a protected transfer. Never change the game's dictionary here.
    void Capture(const Path& played) {
        for(auto step=played.begin();step!=played.end();++step) {
            const auto& p=step->site->first.p;
            if(p.block==root && p.kind==Kind::ask && step->value && !returned.count(p.resume))
                returned.emplace(p.resume,Path(played.begin(),step+1));
        }
    }

    std::vector<Path> Missing(const Counts& counts) const {
        std::vector<Path> todo;
        for(const auto& [pc,path]:returned) {
            for(unsigned label=1;label<=path.back().site->first.bound;++label) {
                if(!counts.direct_answers.count({pc,label})) {
                    todo.push_back(path);
                    todo.back().back().value=label;
                }
            }
        }
        return todo;
    }

    bool Next(Path& out) {
        if (next_family==queue.size()) return false;
        auto& family=queue[next_family];
        const auto& site=family.site->first;
        out=family.before;
        out.push_back({family.site,site.choice(family.next++,teach)});
        if (family.next==site.size()) ++next_family;
        return true;
    }

    unsigned Choose(const Talk& talk,unsigned bound,Path& played,const Path& prefix) {
        const auto pause=talk_sweep::Observe(talk);
        const auto kind=pause.kind;
        Check(bound && kind!=Kind::running && kind!=Kind::roster,"Invalid observed conversation request");
        Site site{pause,bound,{}};
        if (kind==Kind::ask) site.labels=talk.answer_options();
        auto [it,fresh]=sites.try_emplace(std::move(site));
        Check(played.size()<192,"Conversation did not progress between repeated requests");
        auto* point=&*it;
        unsigned value;
        if (played.size()<prefix.size()) {
            const auto& expected=prefix[played.size()];
            Check(expected.site==point,"A replay changed its site, selector bound or answer labels");
            value=expected.value;
        } else {
            // Rotate repeated draws in retry loops. A timeout is always
            // scheduled explicitly and never used as the default response.
            const auto previous=std::count_if(played.begin(),played.end(),
                [&](const Decision& d){return d.site==point;});
            // The very same editor and permission question may be reused
            // for a second lesson in the middle of one conversation.
            const bool another=teach && (kind==Kind::editor || kind==Kind::ask) && previous<4;
            value=point->first.choice(another ? 0u : unsigned(previous)%bound,teach);
        }
        if (fresh && point->first.size()>1) {
            Check(value==point->first.choice(0,teach),"Unexpected initial decision on a new branch");
            queue.push_back({played,point,1});
        }
        it->second.attempted.insert(value);
        played.push_back({point,value});
        return value;
    }

    void Record(const Path& played,Counts& counts) {
        for (const auto& decision:played) {
            auto& branch=*decision.site;
            const auto& p=branch.first.p;
            if (!branch.second.finished.insert(decision.value).second) continue;
            unsigned family=4;
            switch(p.kind) {
            case Kind::ask:
                if (!decision.value) { ++counts.timeouts; continue; }
                ++counts.labels; family=0; break;
            case Kind::draw: ++counts.draws; family=1; break;
            case Kind::phrase: ++counts.draws; family=2; break;
            case Kind::procedure: ++counts.draws; family=3; break;
            case Kind::lookup: ++counts.lookups; break;
            case Kind::editor: ++(decision.value ? counts.submissions : counts.cancellations); break;
            default: throw std::logic_error("Unexpected recorded decision");
            }
            if (p.block==root && family<4) {
                counts.sites[family].insert(p.resume);
                counts.choices[family].emplace(p.resume,decision.value);
            }
        }
    }

    void Count(Counts& counts) const {
        for (const auto& [site,edges]:sites) {
            // An attempted step in a failed trial still needs a witness
            // returning from the dispatcher. Count each site/value only once.
            const auto choices=site.size();
            counts.planned+=choices;
            counts.unstarted+=choices-unsigned(edges.attempted.size());
            counts.unreached+=choices-unsigned(edges.finished.size());
            if (site.p.kind==Kind::ask) ++counts.menus;
            else {
                counts.sampled_out+=site.bound-unsigned(edges.attempted.size());
                counts.max_bound=std::max(counts.max_bound,site.bound);
                if(site.bound>16) {
                    ++counts.wide_sites;
                    counts.wide_values+=site.bound;
                }
            }
            Check(edges.attempted.empty() || *edges.attempted.rbegin()<choices,
                  "Out-of-range decision recorded in a conversation");
            if (!counts.errors)
                Check(edges.finished.size()==choices && *edges.finished.begin()==0 &&
                      *edges.finished.rbegin()==choices-1,"A reached decision has missing results");
        }
    }
};

void CheckHistory(const gameplay::RoomFallbackList& expected,const Talk& talk,unsigned selected,unsigned cursor) {
    const auto a=expected.SaveTable(),b=talk.fallback_list().SaveTable();
    const auto& left=a.children.at(0);
    const auto& right=b.children.at(0);
    Check(a.word==b.word && left.word==right.word && right.children.size()==100 &&
          right.children.at(cursor).word==(0x70000000u|selected),"Wrong first F6 choice or history cursor");
    for (unsigned i=0;i<100;++i)
        Check(left.children.at(i).word==right.children.at(i).word,"Unexpected F6 retry or history mutation");
}

// The last 100 entries are ineligible. Advance the selector alone
// to let the same procedure observe its new global on a later visit.
void RepeatSuffix(Talk& talk,Actor& body,const recovered::PackageView& font,
                  recovered::RngNativeOwner& rng,unsigned rank) {
    auto& history=talk.fallback_list();
    for (unsigned i=0;i<100;++i)
        Check(history.Consume(history.CandidateCount()-1)!=0x56c87,
              "Robo's suffix topic could repeat before leaving the history");
    auto reference=history;
    Check(reference.Consume(rank)==0x56c87 && talk.BeginOrdinaryTopic(talk.named_contact_entry()),
          "The suffix question never became eligible again");
    SuffixProbe probe(talk,1,0x56c87);
    Check(probe.changed,"Missing new speech suffix on return");
    bool chosen=false,confirmed=false;
    unsigned previous=0;
    for (unsigned tick=0;!talk.finished() && tick<12000;++tick) {
        if (!talk.error().empty()) throw std::runtime_error(talk.error());
        Check(!talk.ordinary_frontier() && !talk.word_entry_requested(),
              "The return to the default suffix unexpectedly needed an editor");
        if (auto bound=talk.random_requested()) {
            const bool roster=talk_sweep::Observe(talk).kind==Kind::roster;
            Check(!roster || (!chosen && *bound==history.CandidateCount()),"Unexpected second suffix draw");
            talk.SupplyRandom(roster ? rank : 0u);
            chosen|=roster;
        }
        unsigned buttons=0;
        if (talk.answer_interactive() && !previous) {
            Check(!confirmed && chosen && talk_sweep::Observe(talk).resume==0x56d6c,
                  "Changed suffix took the initial prompt");
            buttons=talk.answer_cursor()==1 ? 0x2000u : 0x40u;
            if (buttons==0x2000) {
                probe.Answer(talk,2);
                confirmed=true;
            }
        }
        if (auto command=talk.actor_command()) Check(body.Request(*command),"Missing suffix action");
        Check(body.Advance(),"Robo could not return to his default suffix");
        talk.SetActorField50(int(body.source_field50()));
        talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
        previous=buttons;
    }
    probe.Finish(talk);
    const auto speech=talk_sweep::ReadSpeech(talk);
    Check(confirmed && talk.finished() && talk.ordinary_source_return() &&
          !speech.nil && speech.suffix==speech.pool.at(0),"Robo did not restore the default speech suffix");
}

struct DelayedVisit {
    std::unique_ptr<Talk> talk;
    std::unique_ptr<Actor> actor;
    gameplay::RoomPendingTopics queue;
};

void Trial(const recovered::PackageView& font,unsigned actor,unsigned rank,Talk talk,Actor body,
           gameplay::RoomFallbackList reference,Plan& plan,const Path& prefix,Counts& counts,DelayedVisit* delayed=nullptr,
           unsigned depth=0,std::array<unsigned,2> retry_ranks={}) {
    ++counts.trials;
    const auto serial=talk.learned_word_serial();
    const auto cursor=(reference.SaveTable().children.at(0).word>>14)&0x3fff;
    const auto visits=talk_sweep::Track(talk,true);
    std::vector<RosterPick> picks;
    Path played;
    SuffixProbe suffix(talk,actor,plan.root);
    std::set<unsigned> targets,commands,messages;
    unsigned attempts=0,previous=0,ordinary_ticks=0,action=0,message=0,editor=0;
    bool skipped_word=false;
    unsigned expected_recovery=0;
    std::vector<std::uint8_t> dictionary;
    std::optional<unsigned> answer;
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+rank+5000*actor,1,"Ordinary branch sweep");
    try {
        if(depth) {
            Check(depth<=4 && delayed,"Invalid depth for a queued conversation");
            talk.vocabulary().BeginConversation();
            Check(talk.BeginOrdinaryTopic(plan.root,true),"Missing queued root");
            attempts=1;
        }
        else Check(actor>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
                   "Missing room conversation dispatcher");
        while (!talk.finished()) {
            if (!talk.error().empty()) throw std::runtime_error(talk.error());
            if (auto stop=talk.ordinary_frontier())
                throw std::runtime_error("Unsupported target "+std::to_string(*stop));
            if (auto bound=talk.random_requested()) {
                const auto p=talk_sweep::Observe(talk);
                if (p.kind==Kind::roster) {
                    Check(*bound==reference.CandidateCount(),"Wrong ordinary F6 range");
                    const unsigned pick=attempts ? retry_ranks.at(attempts-1) : rank;
                    const auto target=reference.Consume(pick);
                    Check(attempts || target==plan.root,"Wrong roster rank");
                    if(counts.dispatch.enabled) {
                        Check(!visits->program.empty(),"Missing F6 dispatch");
                        picks.push_back({visits->program.size()-1,target});
                    }
                    Check(++attempts<=100,"Fallback wrapped its entire history");
                    talk.SupplyRandom(pick);
                } else {
                    Check(attempts!=0,"A secondary draw preceded the roster selection");
                    const auto pick=plan.Choose(talk,*bound,played,prefix);
                    const bool dynamic=p.kind==Kind::procedure;
                    const unsigned target=dynamic ? talk_sweep::Procedure(talk,pick) : 0;
                    suffix.Draw(talk,pick);
                    talk.SupplyRandom(pick);
                    if (dynamic) {
                        Check(talk_sweep::Observe(talk).resume==target,"Wrong dynamic procedure entry");
                        targets.insert(target);
                    }
                }
            }
            if (talk.word_entry_requested()) {
                Check(!talk.visitor_phone_requested(),"Unexpected telephone field in a conversation");
                const auto submit=plan.Choose(talk,2,played,prefix);
                const std::string_view values[]{"\x82\xc9","\x82\xcb","\x82\xcc","\x82\xcd","\x82\xd0"};
                const auto index=plan.teach ? editor++%std::size(values) : depth;
                const std::string_view word=submit ? values[index] : "";
                suffix.Entry(word);
                talk.FinishWordEntry(word,word);
                Check(!talk.word_entry_requested(),"Unconsumed editor result");
            }
            unsigned buttons=0;
            if (talk.answer_interactive()) {
                if (!answer) {
                    Check(!talk.answer_ticks(),"Missed the first active answer update");
                    answer=plan.Choose(talk,unsigned(talk.answer_options().size()),played,prefix);
                    suffix.Answer(talk,*answer);
                    if (actor==2 && plan.root==0x3ea2a) {
                        auto resume=talk_sweep::Observe(talk).resume;
                        if (resume==0x3ea88) skipped_word=*answer==0;
                        if (resume==0x3ebbe && skipped_word && (*answer==1 || *answer==2)) {
                            expected_recovery=*answer==1 ? 0x3ebd6 : 0x3ec84;
                            dictionary=gameplay::EncodeKscSaveGraph(talk.vocabulary().DictionarySaveTable().children.at(0));
                        }
                    }
                }
                if (*answer && !previous) buttons=talk.answer_cursor()+1==*answer ? 0x2000u : 0x40u;
            }
            const bool timeout=answer && !*answer;
            const auto elapsed=talk.answer_ticks();
            const auto prior_answer=talk.last_answer();
            if (!timeout) Check(++ordinary_ticks<=20000,"Conversation did not finish in 20000 active updates");
            if (auto request=talk.actor_command()) {
                action=*request;
                Check(body.Request(action),"Missing actor command");
                commands.insert(action);
            }
            if (!body.Advance()) throw std::runtime_error("Actor update failed: "+body.error());
            talk.SetActorField50(int(body.source_field50()));
            talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
            previous=buttons;
            if (!talk.error().empty()) throw std::runtime_error(talk.error());
            if (message!=talk.message_pc()) {
                message=talk.message_pc();
                suffix.Message(talk,message);
                if (message) messages.insert(message);
            }
            if (timeout) {
                Check(elapsed<5400 && talk.answer_ticks()==elapsed+1 &&
                      talk.answer_closing()==(elapsed+1==5400) && talk.last_answer()==prior_answer,
                      "SELECT timeout changed the answer or closed at the wrong update");
                if (talk.answer_closing()) answer.reset();
            } else if (buttons==0x2000) {
                Check(answer && talk.answer_closing() && talk.last_answer()==int(*answer),
                      "SELECT did not consume the chosen label");
                answer.reset();
            }
        }
        Check(attempts && !answer && played.size()>=prefix.size(),"The requested branch was never reached");
        auto recovery=talk.TakeContactRecovery();
        Check(!talk.ordinary_active() && unsigned(talk.ordinary_source_return())+
              unsigned(talk.ordinary_rejected())+unsigned(recovery.has_value())==1 &&
              recovery.value_or(0)==expected_recovery,
              "The VM stopped without the expected return, refusal or protected transfer");
        if(depth) {
            Check(attempts==1 && gameplay::EncodeKscSaveGraph(reference.SaveTable().children.at(0))==
                  gameplay::EncodeKscSaveGraph(talk.fallback_list().SaveTable().children.at(0)),"Queue changed history");
        }
        else CheckHistory(reference,talk,plan.root,cursor);
        if(counts.dispatch.enabled) {
            Check(!depth && (talk.ordinary_source_return() || recovery) && attempts==picks.size(),
                  "Unexpected control exit");
            counts.dispatch.Verify(actor,*visits,picks,recovery);
        }
        suffix.Finish(talk);
        // Keep a separate trace for the whole conversation when a subject
        // declined. Never add its choices to the first-attempt counters.
        if (counts.after_decline && attempts>1) {
            Check(counts.dispatch.enabled && !depth && !recovery && talk.ordinary_source_return(),
                  "A replacement subject needs the full dispatch and return");
            RecordProgram(*counts.after_decline,*visits);
        }
        // Include only contacts that returned on their first attempt.
        // Leave out recovery, repeat speech probes and later contacts.
        if (attempts==1 && talk.ordinary_source_return()) {
            if(delayed && !delayed->talk && talk.learned_word_serial()>serial) {
                const auto pending=talk.TakeTopicEnqueues();
                if(pending==std::vector<std::optional<unsigned>>{plan.root}) {
                    Check(talk.learned_word_serial()==serial+1 && talk.finished(),"Unfinished queued lesson");
                    delayed->talk=std::make_unique<Talk>(talk);
                    delayed->actor=std::make_unique<Actor>(body);
                    delayed->queue.Enqueue(pending.front());
                }
            }
            plan.Capture(played);
            counts.direct_visits.opcodes|=visits->opcodes;
            counts.direct_visits.builtins|=visits->builtins;
            counts.direct_visits.services|=visits->services;
            RecordProgram(counts.commands_seen,*visits);
            for (const auto& decision:played) {
                const auto& p=decision.site->first.p;
                if(p.block==plan.root && p.kind==Kind::ask && decision.value)
                    counts.direct_answers.emplace(p.resume,decision.value);
            }
        }
        counts.messages.insert(messages.begin(),messages.end());
        counts.commands.insert(commands.begin(),commands.end());
        counts.targets.insert(targets.begin(),targets.end());
        counts.retry_steps+=attempts-1;
        if (suffix.robo && suffix.committed) {
            const auto speech=talk_sweep::ReadSpeech(talk);
            if (speech.nil || speech.suffix!=speech.pool.at(0)) {
                auto& slot=speech.nil ? counts.from_nil : suffix.choice==2 ? counts.from_editor : counts.from_preset;
                if (!slot) {
                    RepeatSuffix(talk,body,font,rng,rank);
                    ++slot;
                }
            }
        }
        if (recovery) {
            gameplay::RoomConversationFlow flow;
            Check(flow.BeginNamedContact(2,0),"Missing Usagi room conversation");
            flow.Play(plan.root);
            flow.UnwindContact();
            Check(!flow.snapshot().running && !flow.snapshot().completed &&
                  !flow.snapshot().boundary_pc && flow.BeginNamedContact(2,0) &&
                  flow.snapshot().serial==2,"The recovery was misreported or blocked another conversation");
            Check(!dictionary.empty() && talk.message_pc()==0x3eb93 &&
                  gameplay::EncodeKscSaveGraph(talk.vocabulary().DictionarySaveTable().children.at(0))==dictionary &&
                  !talk.TakeContactRecovery() && talk.BeginNamedContact(),
                  "Usagi's missing word wrote a field, played a farewell or blocked the next contact");
            talk.Step(0,true,true,&font,false,{},&rng);
            Check(talk.error().empty() && talk.random_requested()==reference.CandidateCount() &&
                  talk_sweep::Observe(talk).kind==Kind::roster,"The next contact did not reach the roster");
            ++counts.recovered;
            counts.recovered_sites.insert(*recovery);
        }
        else if (talk.ordinary_rejected()) ++counts.refused;
        else if (attempts>1) ++counts.retried;
        else ++counts.direct;
        plan.Record(played,counts);
    } catch (const std::exception& error) {
        if (++counts.errors>24) return;
        const auto at=talk_sweep::Observe(talk);
        std::cerr<<"roster_failure actor="<<actor<<" rank="<<rank<<" topic="<<std::hex<<plan.root
                 <<" resume="<<at.resume<<" owner="<<at.topic<<" message="<<talk.message_pc()
                 <<std::dec<<" command="<<action<<" attempts="<<attempts<<" path=";
        for (const auto& step:played) {
            const auto& site=step.site->first;
            std::cerr<<std::hex<<site.p.resume<<std::dec<<'.'<<step.value<<'/'<<site.bound<<',';
        }
        std::cerr<<" reason="<<error.what()<<'\n';
    }
}

// Branch only at observed decisions. If requested, also replay any label
// that currently has a witness only on a retry or on a protected transfer.
void Exercise(const recovered::PackageView& font,unsigned actor,unsigned rank,
              const Talk& base,const Actor& body,const gameplay::RoomFallbackList& roster,
              unsigned target,Counts& counts,bool replay,DelayedVisit* delayed=nullptr,unsigned depth=0,
              bool teach=false) {
    Plan plan{target,teach};
    const auto run=[&](Path prefix) {
        do {
            Trial(font,actor,rank,base,body,roster,plan,prefix,counts,delayed,depth);
        } while(plan.Next(prefix));
    };
    run({});
    if(replay && !counts.errors) {
        for(auto extra:plan.Missing(counts)) {
            const auto pc=extra.back().site->first.p.resume;
            const auto label=extra.back().value;
            if(counts.direct_answers.count({pc,label})) continue;
            run(std::move(extra));
            std::cout<<"Answer replay actor "<<actor<<" rank "<<rank<<" resume "<<pc
                     <<" answer "<<label<<" direct "<<counts.direct_answers.count({pc,label})<<std::endl;
        }
    }
    plan.Count(counts);
}


// Report only completed labels of a question in the selected entry. A label
// followed by a retry can be observed without ever ending in a direct return.
void WriteQuestions(const Counts& counts,unsigned actor,Profile profile) {
    WriteCommands(counts.commands_seen,actor,profile);
    std::cout<<"room_questions actor="<<actor<<" profile="<<static_cast<unsigned>(profile);
    auto label=counts.choices[0].begin();
    unsigned direct=0;
    for(const auto resume:counts.sites[0]) {
        unsigned length=0,mask=0;
        while(label!=counts.choices[0].end() && label->first==resume) {
            Check(label->second==length+1 && length<31,"Unexpected question label sequence");
            if(counts.direct_answers.count(*label)) {
                mask|=1u<<length;
                ++direct;
            }
            ++length;
            ++label;
        }
        Check(length!=0,"Missing response to a question");
        std::cout<<' '<<resume<<','<<length<<','<<mask;
    }
    Check(label==counts.choices[0].end() && direct==counts.direct_answers.size(),"Orphaned question");
    std::cout<<std::endl;
}

Counts Verify(const recovered::PackageView& font,unsigned actor,const Talk& base,const Actor& body,
            const gameplay::RoomFallbackList& roster,std::string_view suffix,Profile profile=Profile::initial) {
    unsigned first=0,limit=roster.CandidateCount();
    if (!suffix.empty()) {
        Check(suffix.front()==':' && suffix.size()>1 && suffix.size()<=5 &&
              suffix.find_first_not_of("0123456789",1)==suffix.npos,"Expected :rank");
        first=unsigned(std::stoul(std::string(suffix.substr(1))));
        Check(first<limit,"Rank outside this actor's ordinary roster");
        limit=first+1;
    }
    Counts counts;
    counts.dispatch.enabled=true;
    ObservedProgram replacements;
    if(suffix.empty()) counts.after_decline=&replacements;
    std::string outcomes;
    std::set<unsigned> roots;
    for (unsigned rank=first;rank<limit;++rank) {
        auto source=roster;
        const auto target=source.Consume(rank);
        Check(roots.insert(target).second,"Duplicate fallback root");
        const auto direct=counts.direct, retry=counts.retried, recovery=counts.recovered;
        Exercise(font,actor,rank,base,body,roster,target,counts,
                 profile==Profile::rated_traits || profile==Profile::roles);
        // Keep all outcomes of each rank. An alternate answer can make the
        // same question return, decline or transfer to a recovery handler.
        const unsigned flags=unsigned(counts.direct!=direct) | (unsigned(counts.retried!=retry)<<1) |
                             (unsigned(counts.recovered!=recovery)<<2);
        outcomes.push_back(char('0'+flags));
    }
    // Per-script counts include sites that this profile may never expose.
    // The numerator counts only exercised, completed edges in the original root.
    constexpr unsigned original[][4][2]{
        {{1201,2426},{14,139},{120,592},{28,84}},
        {{532,1228},{219,820},{749,5970},{0,0}},
        {{512,1119},{167,565},{256,1428},{0,0}},
        {{377,808},{63,333},{8,52},{0,0}},
        {{466,978},{84,383},{131,782},{0,0}},
    };
    constexpr const char* names[]{"ask","random","phrase","call"};
    const auto label=profile==Profile::initial ? "roster" : profile==Profile::categories ? "taught" :
                     profile==Profile::pairs ? "subtype" : profile==Profile::traits ? "trait" :
                     profile==Profile::ratings ? "ratings" : profile==Profile::roles ? "roles" : "rated_traits";
    std::cout<<label<<"_sweep actor="<<actor<<" first="<<first<<" roots="<<roots.size()<<" paths="<<counts.trials
             <<" direct="<<counts.direct<<" retry="<<counts.retried<<" retry_steps="<<counts.retry_steps
             <<" refused="<<counts.refused<<" recovered="<<counts.recovered
             <<" handlers="<<counts.recovered_sites.size()
             <<" suffix_nil="<<counts.from_nil<<" suffix_preset="<<counts.from_preset
             <<" suffix_editor="<<counts.from_editor<<" menus="<<counts.menus<<" labels="<<counts.labels
             <<" timeout="<<counts.timeouts<<" submitted="<<counts.submissions<<" cancelled="<<counts.cancellations
             <<" draws="<<counts.draws<<" lookups="<<counts.lookups<<" sampled_out="<<counts.sampled_out
             <<" wide_sites="<<counts.wide_sites<<" wide_values="<<counts.wide_values<<" max_bound="<<counts.max_bound
             <<" targets="<<counts.targets.size()<<" messages="<<counts.messages.size()
             <<" commands="<<counts.commands.size()<<" planned="<<counts.planned<<" unstarted="<<counts.unstarted
             <<" unreached="<<counts.unreached<<" errors="<<counts.errors;
    for (unsigned k=0;k<4;++k) {
        std::cout<<' '<<names[k]<<"_sites="<<counts.sites[k].size()<<'/'<<original[actor][k][0]
                 <<' '<<names[k]<<"_edges="<<counts.choices[k].size()<<'/'<<original[actor][k][1];
    }
    std::cout<<std::endl;
    Check(counts.planned==counts.unreached+counts.labels+counts.timeouts+counts.submissions+
                          counts.cancellations+counts.draws+counts.lookups &&
          counts.unstarted<=counts.unreached,"Inconsistent observed branch accounting");
    Check(!counts.errors && !counts.unreached && !counts.sampled_out && counts.timeouts==counts.menus &&
          counts.trials==counts.direct+counts.retried+counts.refused+counts.recovered,
          "Unresolved ordinary conversation branches");
    for (unsigned k=0;k<4;++k)
        Check(counts.sites[k].size()<=original[actor][k][0] && counts.choices[k].size()<=original[actor][k][1],
              "Observed direct sites exceed the original procedure table");
    if (actor==1 && (suffix.empty() || first==14))
        Check(counts.from_nil && counts.from_preset && counts.from_editor,
              "Incomplete repeat coverage of Robo's speech options");
    if (actor==2 && (suffix.empty() || first==153))
        Check(counts.recovered_sites==std::set<unsigned>{0x3ebd6,0x3ec84},
              "Both first writes after the Usagi timeout must hit the protected transfer");
    if (suffix.empty()) Check(counts.menus && counts.labels && counts.draws && counts.messages.size() &&
                              counts.commands.size(),"Empty branch evidence");
    const auto& d=counts.dispatch;
    Check(d.accepted==counts.direct+counts.retried && d.last_resort==0 &&
          d.reselected==counts.retry_steps && d.declined==d.reselected &&
          counts.retry_steps==counts.retried && !counts.refused &&
          outcomes.find('0')==std::string::npos,"Unaccounted ordinary selection");
    if(suffix.empty()) {
        std::cout<<"topic_outcomes actor="<<actor<<" profile="<<unsigned(profile)
                 <<" accepted="<<d.accepted<<" declined="<<d.declined<<" resumed="<<d.reselected
                 <<" guarded="<<counts.recovered<<" ranks="<<outcomes<<std::endl;
    }
    if (suffix.empty() && profile==Profile::initial) {
        using talk_sweep::DispatchIds;
        const auto& v=counts.direct_visits;
        Check(counts.direct && v.opcodes[0x8b] && v.builtins.any(),"Missing direct dispatch visits");
        std::cout<<"room_dispatch actor="<<actor<<" direct="<<counts.direct
                 <<" opcodes="<<DispatchIds(v.opcodes)<<" builtins="<<DispatchIds(v.builtins)
                 <<" services="<<DispatchIds(v.services)<<std::endl;
    }

    counts.after_decline=nullptr;
    if(suffix.empty()) {
        WriteQuestions(counts,actor,profile);
        Check(bool(counts.retried)==!replacements.sites.empty(),"Unaccounted replacement conversations");
        if(counts.retried) {
            // Profile order follows the seven sets of ordinary topic outcomes.
            constexpr Profile retry[]{
                Profile::retry_initial,Profile::retry_categories,Profile::retry_pairs,Profile::retry_traits,
                Profile::retry_ratings,Profile::retry_rated_traits,Profile::retry_roles
            };
            Check(unsigned(profile)<std::size(retry),"Not an ordinary vocabulary profile");
            WriteCommands(replacements,actor,retry[unsigned(profile)]);
        }
    }
    return counts;
}

// Extend just the site and (script resume PC, response) sets. Trial counts
// belong to each profile and never enter the union.
void Compare(Counts& prior,const Counts& taught,unsigned actor,Profile profile) {
    constexpr const char* names[]{"ask","random","phrase","call"};
    const auto report=[](const char* family,const char* unit,const auto& first,const auto& next) {
        const auto both=std::count_if(first.begin(),first.end(),[&](const auto& k){return next.count(k);});
        const auto shared=static_cast<std::size_t>(both);
        std::cout<<' '<<family<<'_'<<unit<<'='<<first.size()-shared<<'/'<<shared<<'/'<<next.size()-shared;
    };
    if(profile==Profile::categories)
        std::cout<<"room_overlap actor="<<actor<<" order=initial/both/learned";
    else if(profile==Profile::pairs)
        std::cout<<"subtype_overlap actor="<<actor<<" order=prior/both/pairs";
    else {
        const auto label=profile==Profile::traits ? "trait" : profile==Profile::ratings ? "ratings" : "rated_traits";
        std::cout<<label<<"_overlap actor="<<actor<<" order=prior/both/current";
    }
    for(unsigned k=0;k<4;++k) {
        report(names[k],"sites",prior.sites[k],taught.sites[k]);
        report(names[k],"edges",prior.choices[k],taught.choices[k]);
        prior.sites[k].insert(taught.sites[k].begin(),taught.sites[k].end());
        prior.choices[k].insert(taught.choices[k].begin(),taught.choices[k].end());
    }
    std::cout<<std::endl;
}
// Keep the initial vocabulary separate from the resident after lessons.
// Replay each new decision from its first observed prefix.
void CalendarReplay(const Talk& original,const Actor& actor,const recovered::PackageView& font,
                    unsigned species,unsigned index,Plan& plan,const Path& prefix,
                    Counts& stats,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& body=state->body;
    const auto trace=talk_sweep::Track(talk,true);
    Check(talk.BeginOrdinaryTopic(plan.root),"Missing resident calendar topic");
    Path played;
    std::optional<unsigned> answer;
    unsigned previous=0,steps=0,edits=0,requested=0,destination=0;
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+index+5000*species,1,"Calendar decision replay");
    while(!talk.finished()) {
        if(auto stop=talk.ordinary_frontier()) throw std::runtime_error("Calendar frontier "+std::to_string(*stop));
        if(const auto bound=talk.random_requested()) {
            const auto request=talk_sweep::Observe(talk);
            const auto pick=plan.Choose(talk,*bound,played,prefix);
            const auto target=request.kind==Kind::procedure ? talk_sweep::Procedure(talk,pick) : 0;
            talk.SupplyRandom(pick);
            if(request.kind==Kind::procedure)
                Check(talk_sweep::Observe(talk).resume==target,"Calendar entered a different procedure");
        }
        if(talk.word_entry_requested()) {
            Check(!talk.visitor_phone_requested(),"Unexpected visitor editor in the calendar");
            const auto submit=plan.Choose(talk,2,played,prefix);
            constexpr std::string_view words[]{"\x82\xc9","\x82\xcb","\x82\xcc","\x82\xcd","\x82\xd0"};
            const auto word=submit ? words[edits++%std::size(words)] : std::string_view{};
            talk.FinishWordEntry(word,word);
            Check(!talk.word_entry_requested(),"Calendar editor did not consume the input");
        }
        unsigned buttons=0;
        if(talk.answer_interactive()) {
            if(!answer) {
                Check(!talk.answer_ticks(),"Missed the first active calendar question");
                answer=plan.Choose(talk,unsigned(talk.answer_options().size()),played,prefix);
            }
            if(*answer && !previous) buttons=talk.answer_cursor()+1==*answer ? 0x2000u : 0x40u;
        }
        const bool wait=answer && !*answer;
        const auto elapsed=talk.answer_ticks();
        const auto prior=talk.last_answer();
        if(!wait && ++steps>20000) {
            const auto pause=talk_sweep::Observe(talk);
            throw std::runtime_error("Calendar replay waiting at "+std::to_string(pause.resume)+
                " after message "+std::to_string(talk.message_pc())+
                " request "+std::to_string(requested)+" destination "+std::to_string(destination));
        }
        if(const auto command=talk.actor_command())
            Check(body.Request(*command),"Missing actor action during calendar replay");
        if(!body.Advance()) throw std::runtime_error(body.error());
        talk.SetActorField50(int(body.source_field50()));
        talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
        previous=buttons;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto scene=talk.outing_scene_request()) {
            const auto& d=talk.outing_descriptor();
            Check(!requested && *scene && d && d->kind==*scene && d->destination && d->word &&
                  !d->written.empty() && talk.outing_labels()[0]==d->title,
                  "Incomplete calendar invitation transfer");
            requested=*scene;
            destination=d->destination;
            Check(!talk.FinishOutingScene(0) && talk.FinishOutingScene(requested) &&
                  !talk.FinishOutingScene(requested),"Calendar invitation resumed at the wrong scene");
        }
        if(wait) {
            Check(elapsed<5400 && talk.answer_ticks()==elapsed+1 &&
                  talk.answer_closing()==(elapsed+1==5400) && talk.last_answer()==prior,
                  "Calendar timeout changed its answer or closed at the wrong update");
            if(talk.answer_closing()) answer.reset();
        } else if(buttons==0x2000) {
            Check(answer && talk.last_answer()==int(*answer) && talk.answer_closing(),
                  "Wrong calendar response");
            answer.reset();
        }
    }
    Check(!answer && played.size()>=prefix.size() && !talk.ordinary_active() &&
          (talk.ordinary_source_return()!=talk.ordinary_rejected()) && !talk.TakeContactRecovery(),
          "Missing calendar outcome");
    Check(std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& entry) {
        return entry.site==plan.root && entry.opcode==0x30;
    }),"The calendar did not enter the requested callback");
    if(requested) {
        const auto place=talk.contact_location();
        Check(talk.ordinary_source_return() && place.scene==requested && place.kind==requested &&
              place.descriptor_id==destination && !talk.outing_scene_request() && talk.outing_return_deadline(),
              "Calendar invitation lost the destination after scene transfer");
        ++stats.calendar_arrivals;
    }
    plan.Record(played,stats);
    ++stats.trials;
    if(talk.ordinary_source_return()) {
        ++stats.direct;
        RecordProgram(seen,*trace);
    } else ++stats.refused;
}

void CalendarBranches(const Talk& original,const Actor& actor,const recovered::PackageView& font,
                      unsigned species,unsigned index,Plan& plan,Counts& stats,ObservedProgram& seen) {
    Path prefix;
    try {
        do {
            CalendarReplay(original,actor,font,species,index,plan,prefix,stats,seen);
        } while(plan.Next(prefix));
        plan.Count(stats);
        Check(stats.trials && stats.trials==stats.direct+stats.refused &&
              !stats.unstarted && !stats.unreached && !stats.sampled_out,
              "Incomplete calendar decisions");
    } catch(const std::exception& e) {
        throw std::runtime_error("Calendar actor "+std::to_string(species)+" index "+
            std::to_string(index)+" after "+std::to_string(stats.trials)+" trials: "+e.what());
    }
}

void CalendarDecisions(const Talk& original,const Actor& actor,const recovered::PackageView& font,
                       unsigned species,const std::vector<unsigned>& entries,ObservedProgram& seen,
                       std::vector<unsigned char>& results,bool trained) {
    Check(results.size()==entries.size(),"Missing calendar return slots");
    for(unsigned index=0;index<entries.size();++index) {
        Plan plan{entries[index]};
        Counts stats;
        CalendarBranches(original,actor,font,species,index,plan,stats,seen);
        const auto flags=static_cast<unsigned char>((stats.direct ? 1 : 0)|(stats.refused ? 2 : 0));
        if(trained) Check(results[index]==flags,"Inconsistent resident outcome");
        else results[index]=flags;
        std::cout<<(trained ? "Calendar decisions " : "Calendar initial ")<<species<<" index "<<index<<" entry "<<plan.root
                 <<" paths "<<stats.trials<<" direct "<<stats.direct<<" declines "<<stats.refused
                 <<" sites "<<plan.sites.size()<<" choices "<<stats.planned<<" labels "<<stats.labels
                 <<" expired "<<stats.timeouts<<" draws "<<stats.draws<<" lookups "<<stats.lookups
                 <<" submitted "<<stats.submissions<<" cancelled "<<stats.cancellations
                 <<" arrived "<<stats.calendar_arrivals<<'\n';
    }
}
} // namespace roster_sweep
