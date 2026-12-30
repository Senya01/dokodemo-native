std::unique_ptr<ReturnedVisit> FirstDayRobo(const std::filesystem::path& dir,
                                            const recovered::PackageView& font,
                                            const gameplay::RoomTalkState& base,
                                            const gameplay::ColdRoomActor& base_actor,
                                            bool second,bool report) {
    constexpr unsigned actor=1;
    gameplay::RoomTopicTable table;
    std::string error;
    if(!table.Load(dir,gameplay::RoomTopicTable::Actor::robo,0,error))
        throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+actor,1,"Robo first day topics");
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,base_actor});
    std::set<unsigned> selected;
    Counts log;
    for(unsigned n=0;n<21;++n) {
        const auto next=table.Select(1,false,rng);
        if(!next.topic_pc) break;
        const auto pc=*next.topic_pc;
        Check(next.selected_row && selected.insert(pc).second,"Catalog callback repeated");
        Answers prefix;
        if(pc==0x1258d) prefix={unsigned(second)};
        if(pc==0x12630) prefix={second ? 0u : 2u};
        Paths paths{Draws::zero,false,true};
        RunPath(state->talk,state->body,font,actor,0,*next.selected_row,pc,paths,prefix,log,nullptr,state.get());
        if(report) std::cout<<"room_catalog actor=1 pair="<<unsigned(second)<<" row="<<*next.selected_row
                 <<" choices="<<log.runs<<" returned="<<log.direct
                 <<" refused="<<log.refused<<" flags="<<state->talk.vocabulary().FieldInt(600,9)<<std::endl;
        Check(log.direct+log.refused==log.runs,"Catalog callback did not return");
    }
    Check(selected.size()==20 && selected.count(0x1258d) && selected.count(0x12630) &&
          selected.count(0x6360e),"Missing first day callback");
    const auto flags=state->talk.vocabulary().FieldInt(600,9);
    Check((flags&0xf00000)==(second ? 0x600000 : 0x900000),"Wrong player row after catalog");
    return state;
}

// The regular invitation sweep uses one residue for every draw. Reaching
// 666E0 requires an even bulletin draw, which hides both odd switch arms.
static void CheckRoboInvitationReplies(const std::filesystem::path& dir,const recovered::PackageView& font,
                                        const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                                        ObservedProgram& seen) {
    const auto noon=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    for(bool school:{false,true}) {
        auto state=FirstDayRobo(dir,font,base,actor,school,false);
        auto& talk=state->talk;
        auto& body=state->body;
        const auto& words=talk.vocabulary();
        Check((words.FieldInt(600,9)&0x100200)==(school?0x200:0x100000),"Missing Robo interview result");
        const auto trace=talk_sweep::Track(talk,true);
        const unsigned opening=school?3u:1u,reply=4u-opening;
        bool timer=false,offered=false,hidden=false,returned=false;
        unsigned answers=0;
        std::vector<unsigned> messages,motions;
        Check(talk.BeginScheduledRoomEvent(0,noon-720,{1,1,noon,{}}),"Missing Robo invitation");
        for(unsigned tick=0;tick<12000 && !returned;++tick) {
            if(auto bound=talk.random_requested()) {
                const auto pc=talk_sweep::Observe(talk).resume;
                const unsigned pick=pc==0x6672d?opening:pc==0x66831?reply:0u;
                Check(pick<*bound && (!pick || *bound==4),"Wrong Robo invitation draw");
                talk.SupplyRandom(pick);
            }
            if(auto due=talk.TakeScheduledActivityDeadline()) {
                Check(!timer && *due==noon+15,"Wrong Robo invitation timer");
                timer=true;
            }
            bool accept=false;
            if(auto nav=talk.TakeScheduledNavigation()) {
                Check(timer && !hidden && *nav!=offered,"Wrong Robo invitation order");
                if(*nav) offered=accept=true;
                else hidden=true;
            }
            const bool answer=talk.answer_interactive();
            if(answer) {
                Check(hidden && talk.answer_options().size()==2 && !talk.answer_cursor(),"Wrong Robo question");
                ++answers;
            }
            if(!body.Advance()) throw std::runtime_error(body.error());
            talk.Step((accept || answer)?0x2000u:0u,true,body.command_ready(),&font,false,accept);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            Check(!talk.ordinary_frontier() && !talk.word_entry_requested() &&
                  !talk.TakeScheduledActorCommand(1),"Unexpected Robo invitation boundary");
            if(answer) Check(talk.last_answer()==1,"Robo ignored the answer");
            if(auto cmd=talk.TakeScheduledActorCommand(0)) {
                Check(body.Request(*cmd),"Missing Robo invitation motion");
                motions.push_back(*cmd);
            }
            const auto pc=talk.message_pc();
            if(pc>=0x666e0 && pc<0x669a8 && talk.message_revealed() && !talk.text().empty() &&
               (messages.empty() || messages.back()!=pc)) {
                messages.push_back(pc);
                if(pc==0x6695d) {
                    const auto& uses=talk.message_word_operands();
                    Check(uses.size()==1 && uses[0].local==12 && uses[0].row>=0 &&
                          talk.text().find(words.FieldText(uses[0].row,uses[0].field))!=std::string::npos,
                          "The selected activity was absent from Robo's closing line");
                }
            }
            if(auto done=talk.TakeScheduledReturn()) {
                Check(*done && !talk.scheduled_room_event_active(),"Lost Robo invitation return");
                returned=true;
            }
        }
        const auto expected=school ? std::vector<unsigned>{0x66806,0x6686b,0x6695d,0x6697c} :
                                     std::vector<unsigned>{0x66799,0x667ad,0x668d3,0x6695d,0x6697c};
        const unsigned tail[]{school?29u:42u,52,35,74};
        Check(returned && hidden && answers==2 && messages==expected && motions.size()>=4 &&
              std::equal(std::begin(tail),std::end(tail),motions.end()-4),"Wrong Robo lines or cleanup motion");
        ObservedProgram run;
        RecordProgram(run,*trace);
        Check(run.switches.at(0x6672e)==(1u<<opening) && run.switches.at(0x66832)==(1u<<reply) &&
              (run.sites.at(0x6690b)>>9)==(school?2:1) && (run.sites.at(0x66929)>>9)==(school?1:0) &&
              run.sites.at(school?0x66930:0x66912) && !run.sites.at(0x66939) &&
              run.sites.at(0x669a4) && run.sites.at(0x669a7) && (run.sites.at(0x67878)>>9)==2,
              "Robo skipped the occupation branch or entered a farewell frame");
        RecordProgram(seen,*trace);
    }
}

// The imported history tests deliberately build save fields. Keep their VM
// traces local. They do not establish how the original game set each bit.
namespace restored_contact {
using Outcome=gameplay::RoomScriptVisits::Outcome;
using Visit=gameplay::RoomScriptVisits;

void Import(gameplay::RoomTalkState& talk,unsigned bank,unsigned bit,bool marked) {
    auto tables=talk.ContactHistoryTables();
    auto& word=tables.at(bank).children.at(0).children.at(bit/28);
    const auto flag=1u<<(bit%28);
    Check((word.word==0 || word.word>>28==2) && !(word.word&flag),"History bit was already set");
    word.word|=0x20000000u|(marked?flag:0u);
    const auto pack=[](const auto& t) {
        return gameplay::EncodeKscSaveGraph({0x90000003u,{}, {t.begin(),t.end()}});
    };
    const auto saved=pack(tables);
    std::size_t used=0;
    const auto decoded=gameplay::DecodeKscSaveGraph(saved.data(),saved.size(),used);
    Check(used==saved.size() && decoded.children.size()==tables.size(),"Incomplete contact graph");
    std::copy(decoded.children.begin(),decoded.children.end(),tables.begin());
    talk.RestoreContactHistory(tables,talk.ProgressFlagWords());
    Check(pack(talk.ContactHistoryTables())==saved,"Different contact graph after load");
}

void Edge(const Visit& trace,unsigned pc,Outcome outcome) {
    unsigned count=0;
    for(const auto& step:trace.program) if(step.site==pc) {
        Check(step.opcode==0x11 && step.outcome==outcome,"Wrong restored condition");
        ++count;
    }
    Check(count==1,"Missing or repeated restored condition");
}

unsigned Hits(const Visit& trace,unsigned site) {
    return unsigned(std::count_if(trace.program.begin(),trace.program.end(),
        [=](const auto& step) {return step.site==site;}));
}

struct Guard { unsigned rank,entry,site; };
constexpr Guard guards[]{
    {253,0x33788,0x3379b}, {249,0x3402e,0x34042}, {374,0x22570,0x22584}, {371,0x22bff,0x22c13},
    {368,0x232ef,0x23303}, {367,0x23609,0x2361d}, {366,0x23a0b,0x23a1f}, {354,0x25b87,0x25b9b}
};

// Start with an actual first-day lesson and add just one saved flag. The
// third candidate follows the two natural refusals. Keep its VM trace local.
void InuThird(const gameplay::RoomTalkState& learned,const gameplay::ColdRoomActor& actor,
              const recovered::PackageView& font,int relation) {
    for(unsigned bit=0;bit<std::size(guards);++bit) for(unsigned mode=0;mode<3;++mode) {
        const auto [rank,entry,site]=guards[bit];
        auto talk=learned;
        const bool blocked=mode==1;
        Import(talk,mode==2?2:1,bit,mode!=0);
        const auto& roster=talk.fallback_list();
        auto order=roster;
        const unsigned third=rank-unsigned(rank>261);
        Check(order.Consume(479)==0x18073 && order.Consume(261)==0x3244e &&
              order.Consume(third)==entry,"Unexpected restored Inu draw order");
        roster_sweep::Counts calls;
        ObservedProgram route;
        calls.dispatch.enabled=true;
        calls.after_decline=&route;
        roster_sweep::Plan plan{0x18073};
        roster_sweep::Trial(font,3,479,talk,actor,roster,plan,{},calls,nullptr,0,{261,third});
        const auto seen=[&](unsigned pc) {
            return pc<route.sites.size() ? unsigned(route.sites[pc]) : 0u;
        };
        const auto& d=calls.dispatch;
        Check(calls.trials==1 && !calls.errors && !calls.direct && calls.retried==1 &&
              calls.retry_steps==2 && !calls.messages.empty() && d.reselected==2 &&
              d.accepted==unsigned(!blocked) && d.last_resort==unsigned(blocked) &&
              d.declined==2u+blocked,"Wrong restored Inu third result");
        Check(seen(0x18081)==0x32 && seen(0x3246c)==0x32 && seen(entry)==0x31 &&
              seen(site)==(0x12u|((blocked?1u:2u)<<9)) &&
              seen(site+6)==(blocked?0x32u:0u) && bool(seen(site+7))==!blocked &&
              seen(0x263c)==(blocked?0x31u:0u),"Wrong restored Inu body");
        std::cout<<"Restored Inu final partner "<<relation<<" bit "<<bit<<" mode "<<mode
                 <<" rank "<<rank<<" slot "<<third<<" declines "<<d.declined
                 <<" accepted "<<d.accepted<<" backup "<<d.last_resort<<" returned 1"<<std::endl;
    }
}

// The remaining three empty-lookup exits test two different things.
// First drain the stock group using real, repeat-marked dictionary draws.
// Then use the ordinary F6 selector, with and without the contact reset.
// These controlled inputs are never merged into the normal sweep.
void StockLookups(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                  const recovered::PackageView& font,unsigned species) {
    struct Filter { unsigned owner,rank,entry,primary,extra,count,site; };
    constexpr Filter filters[]{
        {0,914,0x254d0,0x529b,0,30,0x254f2},
        {0,938,0x22f6e,0x4fc2,0x4fc8,17,0x22f87},
        {1,186,0x41a4a,0x8bbf,0x8bc5,3,0x41a63}
    };
    for(const auto& [owner,rank,entry,primary,extra,count,site]:filters) {
        if(species!=owner) continue;
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        auto& words=state->talk.vocabulary();
        words.BeginConversation();
        std::set<unsigned> stock,used;
        for(unsigned row=0;row<words.row_count();++row) if(words.MatchesPredicate(row,primary)) {
            Check(row && row<=162 && (words.FieldInt(row,0)&0x10),"Expected protected starting word");
            stock.insert(row);
        }
        Check(stock.size()==count,"Wrong number of starting words");
        while(used.size()<stock.size()) {
            const unsigned options=words.Candidates(primary,extra,true);
            Check(options && options<=stock.size()-used.size(),"Bad stock selection");
            const auto next=unsigned(words.FinishLookup(0));
            Check(stock.count(next) && used.insert(next).second && (words.FieldInt(next,11)&2),
                  "Missing stock word, repeated draw or lost mark");
        }
        Check(used==stock && !words.Candidates(primary,extra,true) && words.FinishLookup(0)==-1,
              "The lookup did not exhaust its starting words");
        for(unsigned reset:{0u,1u}) {
            if(reset) words.BeginConversation();
            Check(words.CountMatches(primary)==reset*count,"Wrong contact mark reset");
            const auto& roster=state->talk.fallback_list();
            auto order=roster;
            Check(order.Consume(rank)==entry,"Wrong stock question");
            roster_sweep::Counts calls;
            ObservedProgram route;
            calls.dispatch.enabled=true;
            calls.after_decline=&route;
            roster_sweep::Plan plan{entry};
            roster_sweep::Trial(font,owner,rank,state->talk,state->body,roster,plan,{},calls);
            const auto& d=calls.dispatch;
            const auto& seen=calls.direct?calls.commands_seen.sites:route.sites;
            Check(calls.trials==1 && !calls.errors && calls.direct==reset && calls.retried==1-reset &&
                  d.accepted==1 && !d.last_resort && d.declined==1-reset && d.reselected==1-reset &&
                  !calls.messages.empty(),
                  "Stock question did not return");
            Check(seen.size()>site+6 && (seen[site]&511)==0x12 && seen[entry]==0x31 &&
                  seen[site]==(0x12u|((reset+1u)<<9)) &&
                  seen[site+6]==(reset?0u:0x32u),"Wrong stock predicate result");
            std::cout<<"Starting lookup actor "<<owner<<" rank "<<rank<<" words "<<count
                     <<" reset "<<reset<<" direct "<<calls.direct<<" declines "<<d.declined
                     <<" accepted "<<d.accepted<<" returned 1"<<std::endl;
        }
    }
}

void Inu(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
         const recovered::PackageView& font) {
    for(unsigned bit=0;bit<8;++bit) for(unsigned mode=0;mode<3;++mode) {
        const auto [rank,entry,site]=guards[bit];
        auto talk=base;
        const bool blocked=mode==1;
        Import(talk,mode==2?2:1,bit,mode!=0);
        const auto trace=talk_sweep::Track(talk,true);
        const auto count=talk.fallback_list().CandidateCount();
        Paths paths{Draws::zero,false,false};
        Counts totals;
        // Follow the actual helper frame through its bounds check and
        // scalar return. Compare all six flag words after the full contact,
        // including the replacement when the first subject declined.
        const auto bank=[](const gameplay::RoomTalkState& state) {
            return gameplay::EncodeKscSaveGraph(state.ContactHistoryTables().at(1).children.at(0));
        };
        const auto before=bank(talk);
        auto after=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),actor,font,3,count,rank,entry,paths,{},totals,nullptr,after.get());
        Check(bank(after->talk)==before,"Inu wrote the history bank during a guarded contact");
        Check(std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==site-6 && step.opcode==0x20 && step.outcome==Outcome::target_frame;
              })==1 && Hits(*trace,0x187f)==1 && !Hits(*trace,0x189d) &&
              Hits(*trace,0x18b6)==unsigned(blocked) && Hits(*trace,0x18b9)==unsigned(!blocked),
              "Inu did not return through the expected history reader");
        Edge(*trace,0x1897,Outcome::jump);
        Edge(*trace,0x18b0,blocked?Outcome::fallthrough:Outcome::jump);
        Edge(*trace,site,blocked?Outcome::fallthrough:Outcome::jump);
        Check(Hits(*trace,entry)==1 && Hits(*trace,site+6)==unsigned(blocked) &&
              Hits(*trace,site+7)==unsigned(!blocked) && totals.retried==unsigned(blocked) &&
              totals.direct==unsigned(!blocked),"Inu did not respect saved contact flags");
        std::cout<<"Restored contact actor 3 bit "<<bit<<" mode "<<mode<<" rank "<<rank
                 <<" site "<<std::hex<<site<<std::dec<<" early "<<unsigned(blocked)
                 <<" direct "<<totals.direct<<" retry "<<totals.retried<<std::endl;
    }
}

void Robo(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
          const gameplay::ColdRoomActor& actor,const recovered::PackageView& font) {
    for(bool other:{false,true}) {
        // The first-day selection itself sets flag 15.
        auto day=FirstDayRobo(dir,font,base,actor,other,false);
        const auto first=day->talk.ContactHistoryTables().at(1).children.at(0).children.at(0).word;
        Check((first&0x8000)!=0,"Robo first day did not set contact 15");
        for(unsigned mode=0;mode<3;++mode) {
            auto talk=day->talk;
            const bool blocked=mode==1;
            Import(talk,mode==2?2:1,71,mode!=0);
            const auto trace=talk_sweep::Track(talk,true);
            const auto count=talk.fallback_list().CandidateCount();
            Paths paths{Draws::zero,false,false};
            Counts totals;
            TopicProbe prompt;
            RunPath(std::move(talk),day->body,font,1,count,252,0x37b63,paths,{},totals,nullptr,nullptr,&prompt);
            Edge(*trace,0x37b90,blocked?Outcome::fallthrough:Outcome::jump);
            Check(Hits(*trace,0x37b77)==1 && !Hits(*trace,0x37b7d) &&
                  Hits(*trace,0x37b96)==unsigned(blocked) && Hits(*trace,0x37b9e)==unsigned(!blocked) &&
                  prompt.messages.count(0x37bc2)==unsigned(!blocked) &&
                  totals.retried==unsigned(blocked) && totals.direct==unsigned(!blocked),
                  "Missing Robo conversation after loading contact flags");
            std::cout<<"Restored contact actor 1 bit 71 profile "<<unsigned(other)<<" mode "<<mode
                     <<" rank 252 site 37b90 early "<<unsigned(blocked)
                     <<" direct "<<totals.direct<<" retry "<<totals.retried<<std::endl;
        }
    }
}

void Toro(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
          const gameplay::ColdRoomActor& actor,const recovered::PackageView& font) {
    const vm_branches::Source source(dir,0);
    for(unsigned mode=0;mode<3;++mode) for(unsigned reply=0;reply<2;++reply) {
        auto talk=base;
        const bool reversed=mode==1;
        Import(talk,mode==2?1:2,83,mode!=0);
        const auto trace=talk_sweep::Track(talk,true);
        const auto count=talk.fallback_list().CandidateCount();
        Paths paths{Draws::zero,false,false};
        Counts totals;
        TopicProbe visit;
        RunPath(std::move(talk),actor,font,0,count,973,0x1e581,paths,{reply},totals,nullptr,nullptr,&visit);
        // 138AA already sets the seen flag. The other bank controls word order.
        Edge(*trace,0x1e6c8,reversed?Outcome::fallthrough:Outcome::jump);
        Check(Hits(*trace,0x1e59d)==1 && !Hits(*trace,0x1e5e7) &&
              !visit.messages.count(0x1e5af) && visit.options.size()==1 &&
              visit.options.front().size()==2 && totals.direct==1 && totals.accepted==1,
              "Toro repeated the unavailable first question");
        const auto& first=source.pool.at(reversed?0x97b1:0x97b4);
        const auto& second=source.pool.at(reversed?0x97b4:0x97b1);
        const auto& prompt=visit.messages.at(0x1e728);
        Check(!first.empty() && !second.empty() && first!=second &&
              prompt.find(second)<prompt.find(first) && prompt.find(first)!=std::string::npos,
              "Wrong order for restored Toro question");
        visit.Expect(0x1e76b,first);
        visit.Expect(0x1e7a4,first);
        std::cout<<"Restored contact actor 0 bit 83 mode "<<mode<<" reply "<<reply
                 <<" rank 973 site 1e6c8 reversed "<<unsigned(reversed)
                 <<" direct 1 prior 0"<<std::endl;
    }
}
} // namespace restored_contact

// Follow group-one callbacks into the same resident's ordinary list.
// The two questions write different bits of the player row. A refusal
// in the catalog must not be interpreted as a selected ordinary root.
void AfterRoboCalendar(const std::filesystem::path& dir,const recovered::PackageView& font,
                       const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& base_actor,
                       const gameplay::RoomFallbackList& roster) {
    constexpr unsigned actor=1;
    roster_sweep::Counts calls;
    unsigned tested=0;
    for(bool second:{false,true}) {
        auto state=FirstDayRobo(dir,font,base,base_actor,second,true);
        for(unsigned index:{252u,452u,453u,498u}) {
            auto copy=roster;
            const auto root=copy.Consume(index);
            roster_sweep::Exercise(font,actor,index,state->talk,state->body,roster,root,calls,true,nullptr,0,true);
            ++tested;
        }
    }
    Check(tested==8 && calls.sites[0]==std::set<unsigned>{
          0x37c5e,0x1c489,0x1c508,0x1c0cc,0x15fc7,0x16020} && calls.direct_answers.size()==14 &&
          calls.direct==calls.trials,"Missing ordinary answers from the first two catalog choices");
    roster_history::CheckRun(actor,roster_sweep::Profile::calendar,tested,calls);
}

// The answers from the first two catalog topics take precedence
// over the age calculation. Without those answers try the day before
// the 21st birthday and the birthday itself.
template<class Initialize>
void CheckRoboClasses(const std::filesystem::path& dir,gameplay::AcceptedProfile& profile,
                      const Initialize& initialize,const recovered::PackageView& font,ObservedProgram& seen) {
    const auto prior=profile;
    const std::string taught="\x82\xc8\x82\xc2\x82\xdf";
    for(unsigned mode:{0u,1u,2u,3u}) {
        profile=gameplay::AdoptProfile(1,prior.nickname,prior.player,2,2005,11,mode==3?20:19,1,prior.phone,
                                       {0,0,0,12,19,11,2026});
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        if(mode<2) state=FirstDayRobo(dir,font,state->talk,state->body,mode!=0,false);
        const auto& words=state->talk.vocabulary();
        constexpr unsigned occupations[]{0x900000,0x600000,0,0};
        Check((words.FieldInt(600,9)&0xf00000)==occupations[mode],"Wrong work or study flags");
        const auto ask=[&](unsigned rank,unsigned pc,const Answers& replies,unsigned line,bool direct=true) {
            auto talk=state->talk;
            const auto trace=talk_sweep::Track(talk,true);
            auto pool=talk.fallback_list();
            const auto count=pool.CandidateCount();
            const auto root=pool.Consume(rank);
            Check(root==pc,"Different ordinary question at this rank");
            Counts totals;
            Paths path{Draws::zero,false,false};
            TopicProbe test;
            if(rank==457 || rank==501) test.entries={taught};
            RunPath(std::move(talk),state->body,font,1,count,rank,root,path,replies,totals,nullptr,nullptr,&test);
            Check(totals.direct==direct && totals.retried==!direct &&
                  test.messages.count(line)==unsigned(direct),"Wrong question after Robo's first-day answers");
            if(rank==457) Check(totals.accepted==7 && test.options.back().size()==2 &&
                                test.messages.count(0x1b518),"Missing response to Robo's age check");
            RecordProgram(seen,*trace);
        };
        ask(444,0x1db79,{0},mode==0?0x1dc2c:0x1dc65);
        ask(452,0x1c3c8,{},0x1c44d,mode<2);
        ask(453,0x1bfe0,{},0x1c06c,mode<2);
        ask(501,0x157fa,{},mode==0?0x15949:mode==1?0x15914:0x15978);
        constexpr unsigned reply[4][2]{
            {0x1b5d7,0x1b606},{0x1b55a,0x1b585},{0x1b645,0x1b670},{0x1b6af,0x1b6de}
        };
        for(unsigned answer:{0u,1u})
            ask(457,0x1b46b,{0,0,0,0,0,0,answer},reply[mode][answer]);
    }
    std::cout<<"Robo work study profiles 4 topics 5 direct 20 replacements 4 age replies 8\n";
}

// More than one role can share the same primary and secondary word classes.
// Derive the sequences from real lesson menus and replay them as new words.
void RevisitProfiles(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,
                     const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& base_actor,
                     const gameplay::RoomFallbackList& roster) {
    using namespace roster_history;
    if(actor==1) AfterRoboCalendar(dir,font,base,base_actor,roster);
    // These are list ordinals for follow-up checks, never alternate entry PCs.
    // The full roster pass below also visits every other available topic.
    const std::set<unsigned> selected[] = {
        {91,106,156,375,378,846,847,966,967,968,969,970,971,972,973,974,985,1048,1049,1050},
        {2,14,18,26,27,32,33,252,253,266,267,268,273,281,389,398,399,407,410,412,414,452,453,455,464,467,498},
        {71,145,165,171,296,317,399},
        {117,132,240},
        {51,123,138,522,523,526,527,528,529,532,533,534}
    };
    TeachingPaths types;
    WordRoles roles;
    CheckLessonChoices(base,base_actor,font,actor,&types,nullptr,&roles);
    Check(roles.size()==101 && types.size()==81,"Unexpected word roles");
    auto learned=base;
    auto student=base_actor;
    unsigned index=0,questions=0;
    for(unsigned rating:{0u,1u,3u,4u}) for(const auto& [role,steps]:roles) {
        auto path=steps;
        path.push_back(rating);
        const unsigned row=163+index;
        questions+=capacity_test::Lesson(learned,student,font,index,row,false,path.front()+1,&path);
        const auto& words=learned.vocabulary();
        constexpr int feeling[]{4,2,0,8,16};
        Check(std::tuple{words.FieldInt(row,7),words.FieldInt(row,8),words.FieldInt(row,9)}==role &&
              (words.FieldInt(row,12)&0x1e)==feeling[rating],"Learned word role or feeling changed");
        ++index;
    }
    Check(index==404 && questions==2102,"Missing answers during role lessons");
    std::cout<<"Learned roles actor "<<actor<<" recipes "<<roles.size()<<" lessons "<<index<<" answers "<<questions<<std::endl;
    {
        auto talk=learned;
        auto body=student;
        RepeatForTraits(talk,body,font,actor,101,4,TraitPolicy::roles);
        roster_sweep::Verify(font,actor,talk,body,roster,{},Profile::roles);
        Revisit run{selected[actor],Replies::standard,std::nullopt,Profile::after_roles,false};
        Verify(dir,font,actor,talk,body,roster,&run);
    }

    // Add paired occupations, relationships and actions that share several
    // traits. Check the game-provided fields before any repeat lesson.
    const auto& words=learned.vocabulary();
    for(unsigned person:{1u,3u}) for(unsigned relation:{2u,3u}) for(unsigned sex:{0u,1u})
        for(unsigned job=0;job<4;++job) {
            if(person==3 && relation==3) continue;
            const unsigned row=163+index;
            const Answers path{person,0u,person==3 ? 1u : relation,sex,job,job%2 ? 3u:0u};
            questions+=capacity_test::Lesson(learned,student,font,index,row,false,path.front()+1,&path);
            constexpr int occupation[]{256,32,64,128};
            Check(words.FieldInt(row,7)==(person==1 ? 4 : 8) &&
                  words.FieldInt(row,8)==(person==3 ? 42 : relation==2 ? 18 : 34) &&
                  words.FieldInt(row,9)==(occupation[job]|(sex ? 6 : 9)) &&
                  words.FieldInt(row,12)==(job%2 ? 264 : 132),"Incorrect person after a joint lesson");
            ++index;
        }
    for(unsigned type:{1u,2u,3u,4u}) {
        const unsigned row=163+index;
        const Answers path{5,0,2,type,0,0};
        questions+=capacity_test::Lesson(learned,student,font,index,row,false,path.front()+1,&path);
        constexpr int actions[]{52,56,112,49};
        Check(words.FieldInt(row,7)==32 && words.FieldInt(row,8)==actions[type-1],"Incorrect combined action");
        ++index;
    }
    Check(index==432 && learned.learned_word_serial()==index,"Missing combined lesson");
    std::cout<<"Combined roles actor "<<actor<<" lessons "<<index<<" answers "<<questions<<std::endl;
    {
        auto talk=learned;
        auto body=student;
        RepeatForTraits(talk,body,font,actor,108,4,TraitPolicy::mixed);
        Revisit run{selected[actor],Replies::last_first,Profile::mixed,Profile::after_mixed,true};
        Verify(dir,font,actor,talk,body,roster,&run);
    }
    {
        auto talk=learned;
        auto body=student;
        RepeatForTraits(talk,body,font,actor,108,4,TraitPolicy::later);
        talk.SetRoomDay(5);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,23,12,0})));
        Revisit run{selected[actor],Replies::second,Profile::fifth,Profile::after_fifth,false};
        Verify(dir,font,actor,talk,body,roster,&run);
    }
    // Robo has a separate evening question and a repeat prompt after an
    // accepted suffix change. Visit both through the ordinary list.
    if(actor==1) {
        auto talk=base;
        auto body=base_actor;
        talk.SetRoomDay(8);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,26,21,0})));
        Revisit run{{2,14},Replies::speech,Profile::evening,Profile::after_evening,false};
        Verify(dir,font,actor,talk,body,roster,&run);
    }
    // A real local interview discloses both fields. Explore independent
    // calls using each of the six calendar periods on the same saved card.
    if(actor==1) {
        gameplay::RoomInventory inventory;
        auto talk=base;
        auto body=base_actor;
        PrepareDisclosedCard(dir,font,actor,talk,body,inventory);
        auto& contacts=talk.vocabulary();
        contacts.BeginConversation();
        Check(contacts.CountMatches(0x8180)==1 && contacts.MatchesPredicate(601,0x8180) &&
              contacts.CountMatches(0x7d08)==1 && contacts.MatchesPredicate(601,0x7d08),
              "Missing birthday or telephone from the interviewed contact");
        constexpr int hours[]{4,8,12,17,20,1};
        roster_sweep::Counts card;
        for(unsigned period=0;period<std::size(hours);++period) {
            const auto hour=hours[period];
            const auto actual=gameplay::RoomPeriod(gameplay::RoomSolarSeason(11,20),hour,0);
            Check(actual==period,"Incorrect clock for the interviewed contact");
            talk.SetRoomDay(2);
            talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,20,hour,0})));
            talk.SetOutingEnvironment(false,body.light_on(),actual,0);
            auto original=talk.fallback_list();
            for(unsigned index:{253u,273u}) {
                auto copy=original;
                auto root=copy.Consume(index);
                Check(root==(index==253 ? 0x37865u : 0x35023u),"Missing card question");
                roster_sweep::Exercise(font,actor,index,talk,body,original,root,card,true);
            }
        }
        Check(card.direct==card.trials && card.sites[0]==std::set<unsigned>{
              0x3793a,0x37b3c,0x350b2,0x350f0,0x3514f,0x351ac,0x35210} && card.direct_answers.size()==14,
              "Incomplete birthday or telephone choices");
        CheckRun(actor,Profile::card,12,card);
    }
    // A word supplied inside a question can lead to another editor in the
    // same contact, or change the questions offered on the next visit.
    const std::set<unsigned> lessons[]={{966,985,1048,1050},{464},{165,171},{240},{}};
    if(!lessons[actor].empty()) {
        auto talk=base;
        auto body=base_actor;
        Revisit run{lessons[actor],actor ? Replies::teach : Replies::teach_other,
                    Profile::words,Profile::after_words,false};
        Verify(dir,font,actor,talk,body,roster,&run);
    }
    if(!actor) {
        auto talk=base;
        auto body=base_actor;
        Revisit run{lessons[actor],Replies::teach,std::nullopt,Profile::first_words,false};
        Verify(dir,font,actor,talk,body,roster,&run);
    }
}
