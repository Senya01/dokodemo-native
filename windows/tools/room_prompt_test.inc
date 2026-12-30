// An existing answer can let the script ask for a different word. Start
// with real lessons, then enter through the ordinary rank selector. The
// addresses below identify the five resident versions of the same helper.
std::vector<unsigned> PromptReturns(const gameplay::RoomScriptVisits& trace,
                                    unsigned actor,unsigned known,bool missing=true) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    constexpr unsigned status[]{0x9408,0x9453,0x9450,0x93f2,0x937b};
    const auto& code=trace.program;
    std::vector<unsigned> sites;
    for(std::size_t n=1;n<code.size();++n) {
        if(code[n].site!=status[actor]) continue;
        const auto call=code[n-1];
        Check(call.opcode==0x20 && call.outcome==Outcome::target_frame && code[n].opcode==0x30,
              "Missing word-status procedure entry");
        // CALL (5 bytes), read the result, then branch if the word was found.
        const auto result=std::find_if(code.begin()+n,code.end(),[&](const auto& step) {
            return step.site==call.site+5;
        });
        Check(result!=code.end() && result->opcode==0x89 && result+1!=code.end(),
              "Word-status call did not resume");
        const auto& branch=*(result+1);
        Check(branch.site==call.site+6 && branch.opcode==0x11 &&
              branch.outcome==(sites.size()<known ? Outcome::jump : Outcome::fallthrough),
              "Wrong outcome for the known or missing word");
        sites.push_back(branch.site);
    }
    Check(sites.size()==known+unsigned(missing),"Wrong number of word-status calls");
    return sites;
}

void CheckUnfinishedWord(const ReturnedVisit& before,const recovered::PackageView& font,unsigned actor,
                         unsigned rank,unsigned known,ObservedProgram& seen,unsigned previous=0) {
    auto pool=before.talk.fallback_list();
    const auto count=pool.CandidateCount();
    const auto topic=pool.Consume(rank);
    const auto next=163+known;
    Check(before.talk.learned_word_serial()==known && !before.talk.vocabulary().HasField(next,0),
          "Unexpected dictionary before second question");
    for(bool decline:{false,true}) {
        auto talk=before.talk;
        const auto trace=talk_sweep::Track(talk,true);
        Counts totals;
        Paths path{Draws::zero,false,false};
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe visit;
        visit.expected_reservation=next;
        if(!decline) visit.entries={""};
        RunPath(std::move(talk),before.body,font,actor,count,rank,topic,path,{unsigned(decline)},
                totals,nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(totals.direct==1 && totals.accepted==1 && visit.observed_reservations==unsigned(!decline) &&
              !words.HasField(next,0) && !words.HasField(next,1) && !words.HasField(next,2) &&
              after->talk.learned_word_serial()==known && after->talk.TakeTopicEnqueues().empty(),
              "Decline or editor cancellation retained a new word or queued a topic");
        for(unsigned row=163;row<next;++row) {
            const auto& old=before.talk.vocabulary();
            Check(words.FieldText(row,1)==old.FieldText(row,1) && words.FieldText(row,2)==old.FieldText(row,2) &&
                  words.FieldInt(row,4)==old.FieldInt(row,4)+1,
                  "Known word changed or was not selected exactly once");
        }
        auto free=words;
        Check(free.ReserveWord()==int(next),"The next lesson would skip the cancelled row");
        const auto sites=PromptReturns(*trace,actor,known);
        RecordProgram(seen,*trace);
        std::cout<<"room_prompt "<<actor<<' '<<rank<<' '<<topic<<' '<<known<<' '<<decline<<' '<<previous;
        for(auto site:sites)std::cout<<' '<<site;
        std::cout<<'\n';
    }
}

// Rank 38 asks about two words. Keep the first lesson from the missing-word
// case and teach exactly one match for the second lookup. Both categories
// set field 7 to 8192, but only category 14 takes the subtype test at 52BEB.
void CheckRoboCountedWord(const ReturnedVisit& before,const recovered::PackageView& font,
                          ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(before.talk).pool;
    const std::vector<std::string> menu{pool.at(0xdbc6),pool.at(0xdbcf),pool.at(0x98d7)};
    for(unsigned category:{13u,14u}) {
        auto learned=std::make_unique<ReturnedVisit>(before);
        capacity_test::Lesson(learned->talk,learned->body,font,1,164,false,category);
        const auto& words=learned->talk.vocabulary();
        Check(words.MatchesPredicate(163,0xad17) && words.MatchesPredicate(164,0xad29) &&
              words.CountMatches(0xad29)==1 && words.FieldInt(164,7)==8192 &&
              words.FieldInt(164,8)==(category==13?2:8),"Wrong pair for Robo's counting question");
        const auto ask=[&](unsigned reply,unsigned roll) {
            auto talk=learned->talk;
            const auto trace=talk_sweep::Track(talk,true);
            const auto count=talk.fallback_list().CandidateCount();
            TopicProbe visit;
            visit.draws[0x53a75]={2,roll};
            Paths path{Draws::zero,false,false};
            Counts totals;
            auto next=std::make_unique<ReturnedVisit>();
            RunPath(std::move(talk),learned->body,font,1,count,38,0x5388b,path,{reply},
                    totals,nullptr,next.get(),&visit);
            Check(totals.direct==1 && totals.accepted==1 && next->talk.learned_word_serial()==2 &&
                  PromptReturns(*trace,1,2,false)==Answers{0x538e5,0x5394f} &&
                  visit.options.size()==1 && visit.options.front()==menu,
                  "Robo skipped a word or changed the three answers");
            visit.Expect(0x5398f,words.DisplayName(163));
            visit.Expect(0x539cd,words.DisplayName(164));
            const bool counted=reply!=2 && roll==0;
            const auto returned=[&](unsigned site) {
                return std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                    return step.site==site && step.opcode==0x31;
                });
            };
            Check(returned(reply==2?0x53a28:0x53af5) &&
                  returned(0x52c2b)==(counted && category==13) &&
                  returned(0x52bfb)==(counted && category==14) &&
                  visit.draws.at(0x53a75).used==unsigned(reply!=2) &&
                  visit.messages.count(0x53a2f)==(reply!=2) &&
                  visit.messages.count(0x53a91)==counted &&
                  visit.messages.count(0x53ac2)==(reply!=2 && roll==1),
                  "The final reply ignored the answer or the draw");
            if(counted) {
                visit.Expect(0x53a91,words.DisplayName(164));
                visit.Expect(0x53a91,pool.at(category==13?0xdaeb:0xdaf9));
            }
            RecordProgram(seen,*trace);
        };
        ask(0,0);
        if(category==14) {
            ask(0,1);
            ask(1,0);
            ask(2,0);
        }
    }
}

void CheckSecondWord(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    // Zero-based menu answers and initial roster ranks. Each visit uses
    // a copy so a previous question cannot change the dictionary or rank.
    struct Lesson { unsigned model; Answers answers,ranks; };
    static const Lesson cases[]{
        {0,{0,0,6,0,0,0},{37,99,170,339,373,391,463,504,506,547,574,601,622,750,811,904}},
        {0,{1,0,2,0,0,0},{254}},
        {0,{1,0,2,1,0,0},{378}},
        {0,{1,0,5,0,0,0},{379}},
        {0,{10,1,3,0,0},{416}},
        {0,{11,3,0,0},{208}},
        {0,{12,0,0,0},{552}},
        {0,{13,0,0},{217,583,602}},
        {0,{2,0,0,1,0},{352,413,415,495,898}},
        {0,{2,0,0,1,3},{274,865}},
        {0,{5,0,0,4,0,0},{886}},
        {0,{5,1,0,2,0,0},{161}},
        {0,{5,1,1,0,0,0},{85}},
        {0,{6,0,0,0},{396,397}},
        {0,{6,1,1,0,0},{360}},
        {0,{6,2,0,0,0},{912,926,962}},
        {0,{6,5,0,0},{402,417,517,518,545,693,913}},
        {0,{7,0,2,0,0},{927,936}},
        {0,{7,1,0,0},{164}},
        {0,{8,2,0,3},{954}},
        {1,{0,0,0,0,0,1,0},{410,412,414}},
        {1,{0,0,6,0,0,3},{386}},
        {1,{1,0,2,0,2,0},{283}},
        {1,{10,1,3,0,0},{356}},
        {1,{2,0,0,1,0},{306}},
        {1,{2,0,0,1,3},{314}},
        {1,{4,0,1,0},{29}},
        {1,{6,1,1,0,0},{38,45,46}},
        {1,{6,5,0,0},{61}},
        {2,{0,0,0,0,0,1,0},{340}},
        {2,{0,0,1,0,0,0,0},{124}},
        {2,{0,0,6,0,0,0},{135,137,138,333}},
        {2,{1,0,2,0,0,0},{121}},
        {2,{1,0,5,0,0,0},{21}},
        {2,{10,1,3,0,0},{25}},
        {2,{11,1,0,0},{389}},
        {2,{16,0,0},{453}},
        {2,{2,0,0,1,0},{416}},
        {2,{4,0,1,0},{400}},
        {2,{5,1,0,2,0,0},{20}},
        {2,{6,0,0,0},{132,415,417}},
        {2,{6,2,0,0,0},{463}},
        {2,{6,3,0,0},{324}},
        {2,{6,5,0,0},{409}},
        {2,{7,0,2,0,0},{377}},
        {2,{7,1,0,0},{482}},
        {4,{15,2,0,0},{230,234}},
    };
    constexpr unsigned expected[]{52,13,22,0,2};
    std::set<unsigned> selected;
    for(const auto& item:cases) if(item.model==species) {
        auto learned=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto& path=item.answers;
        capacity_test::Lesson(learned->talk,learned->body,font,0,163,false,path.front()+1,&path);
        for(unsigned rank:item.ranks) {
            Check(selected.insert(rank).second,"Repeated second word case");
            try {
                CheckUnfinishedWord(*learned,font,species,rank,1,seen);
                if(species==1 && rank==38) CheckRoboCountedWord(*learned,font,seen);
            } catch(const std::exception& e) {
                throw std::runtime_error("Word question at rank "+std::to_string(rank)+": "+e.what());
            }
        }
    }
    Check(selected.size()==expected[species],"Missing second word cases");
}

// The first stock word names the species. Only that stock entry carries
// bit 8. Its spelling must resolve to row 1 in the actual contact.
std::string FamiliarInput(const gameplay::RoomVocabulary& words,unsigned row) {
    const std::string spelling(words.FieldText(row,1));
    Check(!spelling.empty() && words.FindWritten(spelling)==int(row) &&
          bool(words.FieldInt(row,0)&8)==(row==1),"Wrong source for a familiar word");
    return spelling;
}

void CheckStockWord(const gameplay::RoomVocabulary& words,unsigned species) {
    for(unsigned row=1;row<=162;++row)
        Check(bool(words.FieldInt(row,0)&8)==(row==1),"Unexpected stock word with the species flag");
    const auto value=FamiliarInput(words,1);
    // Compare the loaded spelling to the first record in this resident's DIC.
    const char digits[]="0123456789abcdef";
    std::string encoded;
    for(char letter:value) {
        const auto byte=static_cast<unsigned char>(letter);
        encoded+=digits[byte>>4];
        encoded+=digits[byte&15];
    }
    std::cout<<"Stock word actor "<<species<<" row 1 bytes "<<encoded<<std::endl;
}

// The prompt stores a procedure in field 11 before requesting a word.
// A match for the companion or player calls it with an existing dictionary
// row. Follow the return to the editor or the continuation in the story.
void CheckProfileNames(const std::filesystem::path& dir,
                       const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                       const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    struct Prompt {
        unsigned actor,rank,topic,assign,callback,branch;
        std::vector<unsigned> lines;
        unsigned nickname, nickname_farewell{}, species_line{};
    };
    static const Prompt prompts[]{
        {0,818,0x2e929,0x2e969,0x9cb4,0x9cc7,{0x9cd9,0x9d00,0x9d11},0x9cd9},
        {0,436,0x5090b,0x5094c,0x9cb4,0x9cc7,{0x9cd9,0x9d00,0x9d11},0x9cd9},
        {0,99,0x6e801,0x6e8aa,0x9cb4,0x9cc7,{0x9cd9,0x9d00,0x9d11},0x9cd9},
        {1,481,0x185b0,0x1866b,0xa5c8,0xa5d7,{0xa5e1,0xa601,0xa621},0xa601},
        {1,511,0x1433e,0x14389,0xa807,0xa80d,{0xa817,0xa83f,0xa874},0xa83f,0,0x1440a},
        {1,508,0x14a00,0x14ae6,0xa8a1,0xa8b0,{0xa8ba,0xa8de},0xa8de,0x5bec3,0x14b8a},
        {1,507,0x14c51,0x14ca2,0xa910,0xa91f,{0xa931,0xa976},0xa976,0,0x14d13},
        {1,506,0x14d8a,0x14dd9,0xa998,0xa9a7,{0xa9b1,0xa9dd,0xaa12},0xa9dd,0x5bec3,0x14e51},
        {1,499,0x15cf1,0x15db0,0xaa35,0xaa51,{0xaa6b,0xaa95,0xaaaf,0xaad0},0xaa6b,0x5bea5},
        {1,302,0x3119c,0x311da,0xaaec,0xaaff,{0xab09,0xab21,0x99af},0},
        {1,78,0x62494,0x624ee,0xa64c,0xa669,{0xa673,0xa69a,0xa6bb},0xa69a,0,0x6256d},
        {1,79,0x6260d,0x62655,0xa6d9,0xa6e8,{0xa6fa,0xa73d},0xa6fa,0,0x626ce},
        {1,80,0x62741,0x6278b,0xa773,0xa782,{0xa794,0xa7ce},0xa794,0,0x627e9},
    };
    if(species>1) return;
    for(const auto& item:prompts) if(item.actor==species) for(unsigned row:{0u,600u,1u}) {
        // Eight Robo handlers check row zero only. The other two also
        // recognize the bit on the species word.
        const bool familiar=!row || (row==1 && (!species || item.callback==0xaa35 || item.callback==0xaaec));
        auto first=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const bool extra=item.topic==0x6e801;
        if(extra) {
            // The first question must find a person before the second
            // question can install its callback for a prized possession.
            const Answers path{0,0,6,0,0,0};
            capacity_test::Lesson(first->talk,first->body,font,0,163,false,1,&path);
        }
        const unsigned free=extra?164:163;
        const auto trace=talk_sweep::Track(first->talk,true);
        const bool catalog=species==1 && item.rank<100;
        auto count=first->talk.fallback_list().CandidateCount();
        if(catalog) {
            gameplay::RoomTopicTable table;
            std::string error;
            if(!table.Load(dir,gameplay::RoomTopicTable::Actor::robo,0,error))
                throw std::runtime_error(error);
            const auto callbacks=table.Callbacks();
            count=unsigned(callbacks.size());
            Check(item.rank<count && callbacks[item.rank]==item.topic,"Wrong first-day profile prompt");
        }
        const bool use_species=row==1 && item.species_line;
        const bool continues=item.topic==0x5090b && row==600;
        const bool another=item.topic==0x3119c && familiar;
        Counts totals;
        Paths path{Draws::zero,false,catalog};
        TopicProbe lesson;
        lesson.expected_reservation=free;
        const auto typed=FamiliarInput(first->talk.vocabulary(),row);
        lesson.entries.push_back(typed);
        if(!continues && !use_species) lesson.entries.emplace_back(); // Cancel the next editor.
        auto after=std::make_unique<ReturnedVisit>();
        RunPath(std::move(first->talk),first->body,font,species,count,item.rank,item.topic,
                path,{},totals,nullptr,after.get(),&lesson);
        auto& room=after->talk;
        const auto& words=room.vocabulary();
        Check(totals.direct==1 && totals.accepted==1u+continues+another &&
              lesson.observed_reservations==lesson.entries.size() && room.ordinary_source_return(),
              "Incomplete word request for an existing profile name");
        Check(!words.HasField(free,0) && !words.HasField(free,1) && !words.HasField(free,2) &&
              room.learned_word_serial()==unsigned(extra) && words.FieldText(row,1)==typed &&
              room.TakeTopicEnqueues().empty(),"Existing name leaked a reservation or queued the lesson");
        auto copy=words;
        Check(copy.ReserveWord()==int(free),"Existing name left a gap in the dictionary");
        if(extra) Check(words.FieldInt(163,4)==1,"The earlier person was not used");

        const auto& program=trace->program;
        const auto call=species?0x89c8u:0x897du;
        const auto point=[&](unsigned site, unsigned opcode) {
            return std::find_if(program.begin(),program.end(),[&](const auto& step) {
                return step.site==site && step.opcode==opcode;
            });
        };
        const auto load=point(item.assign,0x8a),enter=point(call,0x22);
        const auto test=point(item.branch,0x11),resume=point(call+2,0x89);
        Check(load<enter && enter<test && test<resume && resume!=program.end() &&
              enter->outcome==Outcome::target_frame && (enter+1)->site==item.callback &&
              (enter+1)->opcode==0x30 && test->outcome==(familiar?Outcome::fallthrough:Outcome::jump) &&
              (resume-1)->opcode==0x31,"Wrong profile name callback or return");
        std::vector<unsigned> messages;
        for(auto cur=enter;cur<resume;++cur) if(cur->opcode==0x48) {
            Check(lesson.messages.count(cur->site),"Missing spoken name response");
            messages.push_back(cur->site);
        }
        Check(familiar?messages==item.lines:messages.empty(),"Unexpected profile name response");
        if(another) lesson.Expect(0x99af,std::string(words.FieldText(600,1)));
        if(continues) lesson.Expect(0x50a89,typed);
        else if(use_species) {
            Check(lesson.messages.count(0x3fce) && lesson.messages.count(0x3ff1),
                  "Missing recognition of the stock word");
            lesson.Expect(item.species_line,typed);
        } else if(!familiar) Check(lesson.messages.count(species?0x447c:0x443e),"Missing correction after the player's name");
        else if(item.nickname) lesson.Expect(item.nickname,std::string(words.FieldText(0,1)));
        // Robo selects a farewell with GAME22 after the lesson.
        const unsigned farewell=familiar && item.nickname_farewell ? item.nickname_farewell :
                                (species?0x5beec:0x7d5fa);
        Check(lesson.messages.count(farewell),"Profile name prompt missed the farewell");
        RecordProgram(seen,*trace);
        std::cout<<(row==1?"Species prompt actor ":"Name callback actor ")<<species
                 <<" rank "<<item.rank<<" topic "<<item.topic
                 <<" target "<<item.callback<<" row "<<row<<" lines "<<messages.size()
                 <<" editors "<<lesson.observed_reservations<<" answers "<<totals.accepted
                 <<" free "<<free<<" farewell "<<farewell;
        if(row==1) std::cout<<" reused "<<item.species_line;
        std::cout<<" return 1"<<std::endl;
    }
}

// Field 11 is installed by the question, not by the editor. Reach each
// writer in its own topic, even when several share a response procedure.
// A paired lesson stays in the same visit. A queued one must first hand
// control back to the room and re-enter through its pending topic.
void CheckLessonCallbacks(const std::filesystem::path& dir,
                          const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                          const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    if(species!=0 && species!=2 && species!=3) return;
    enum Route { plain,alternate,paired,queued,catalog };
    struct Prompt {
        unsigned actor,rank,assign,callback;
        Route route;
        unsigned lines,nickname_answers,player_answers;
        bool player_continues;
    };
    static const Prompt prompts[]{
        {0,261,0x60182,0xa00a,plain,3,1,1,1},
        {0,274,0x5f172,0xa00a,queued,3,6,6,0},
        {0,563,0x458c9,0xa00a,plain,3,1,1,0},
        {0,766,0x33590,0x9fa0,plain,2,1,1,0},
        {0,817,0x2ec6c,0x9fa0,plain,2,1,1,0},
        {0,828,0x2dc19,0x9d98,plain,3,1,1,0},
        {0,836,0x2d016,0x9d2c,plain,3,1,1,0},
        {0,866,0x2a292,0x9fa0,plain,2,1,1,0},
        {0,910,0x25ba7,0x9fa0,plain,2,1,1,0},
        {0,911,0x25a5a,0x9fa0,plain,2,1,1,0},
        {0,912,0x2580b,0x9fa0,queued,2,5,5,0},
        {0,913,0x2565e,0x9fa0,queued,2,5,5,0},
        {0,924,0x24537,0x9fa0,plain,2,1,1,0},
        {0,942,0x22927,0x9eb6,plain,3,1,1,0},
        {0,954,0x2167c,0xa00a,plain,3,1,1,0},
        {0,985,0x1c9d7,0x9fa0,paired,2,4,5,0},
        {0,987,0x1c46f,0xa00a,plain,3,1,1,0},
        {0,996,0x1b58b,0x9e14,plain,4,1,1,0},
        {0,1044,0x15b50,0x9f22,plain,3,1,1,0},
        {0,1045,0x15953,0x9f22,plain,3,1,1,0},
        {0,1046,0x157aa,0x9fa0,plain,2,1,2,0},
        {0,1047,0x153b0,0x9fa0,plain,2,2,3,1},
        {0,1047,0x155cd,0x9fa0,alternate,2,3,3,1},
        {0,1048,0x14f26,0x9f22,plain,3,2,2,0},
        {0,1048,0x14fb4,0x9f22,alternate,3,2,2,0},
        {0,1050,0x146a8,0x9f22,alternate,3,2,2,0},
        {0,1051,0x14433,0x9f22,plain,3,1,1,0},
        {0,1052,0x14322,0x9f22,plain,3,1,1,0},
        {0,1053,0x14100,0x9f22,plain,3,2,2,0},
        {0,1056,0x13943,0x9e14,plain,4,1,1,0},
        {2,1,0x4ed01,0x4eb8f,catalog,4,1,1,0},
        {2,4,0x4f529,0x4f401,catalog,3,1,1,0},
        {2,150,0x3f29c,0x3f18c,plain,6,1,1,0},
        {2,153,0x3eaa3,0x3e95e,plain,3,1,1,0},
        {2,159,0x3d889,0x3d7a9,plain,3,1,1,1},
        {2,160,0x3d6b8,0x3d5a1,plain,3,2,2,0},
        {2,161,0x3d4ba,0x3d3a5,plain,4,1,1,1},
        {2,163,0x3d023,0x3cf1e,plain,4,1,1,1},
        {2,170,0x3c2ec,0x3c1b7,plain,3,2,3,0},
        {2,172,0x3bd1c,0x3bc42,plain,3,1,1,0},
        {2,178,0x3b417,0x3b295,plain,6,2,2,0},
        {2,184,0x3aa92,0x3a965,plain,5,1,1,0},
        {2,185,0x3a891,0x3a7d2,plain,3,1,1,0},
        {2,186,0x3a6bd,0x3a5b9,plain,4,1,1,0},
        {2,187,0x3a3ae,0x3a20f,plain,5,1,1,0},
        {2,188,0x3a159,0x39f5a,paired,3,3,3,0},
        {2,189,0x39cc3,0x39bca,plain,6,1,1,0},
        {2,190,0x39b03,0x39a0e,plain,6,1,1,0},
        {2,192,0x3961c,0x393dc,plain,4,2,2,0},
        {2,192,0x397c4,0x394c4,alternate,6,2,2,0},
        {2,193,0x392fd,0x391a3,plain,5,1,1,0},
        {2,195,0x38fdf,0x38e4f,plain,6,1,1,0},
        {2,196,0x38b85,0x389d6,plain,4,3,2,0},
        {3,83,0x51b97,0x5196a,catalog,4,2,2,0},
    };
    gameplay::RoomTopicTable table;
    std::string error;
    if(!table.Load(dir,gameplay::RoomTopicTable::Actor(species),0,error))
        throw std::runtime_error(error);
    const auto callbacks=table.Callbacks();
    const auto call=species==0?0x897du:species==2?0x89c8u:0x8967u;
    const std::string prerequisite="\x82\xdd\x82\xb3";
    for(const auto& item:prompts) if(item.actor==species) for(unsigned row:{0u,600u,1u}) {
        const bool direct=item.route==catalog,prior=item.route==paired,later=item.route==queued;
        auto list=base.fallback_list();
        const unsigned count=direct?unsigned(callbacks.size()):list.CandidateCount();
        Check(item.rank<count,"Familiar name topic outside the source list");
        const auto topic=direct?callbacks[item.rank]:list.Consume(item.rank);
        auto first=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        Counts totals;
        Paths path{Draws::zero,false,direct};
        gameplay::RoomEventSelection request;
        if(later) {
            const auto trace=talk_sweep::Track(first->talk,true);
            TopicProbe entry;
            entry.expected_reservation=163;
            entry.entries={prerequisite};
            RunPath(std::move(first->talk),first->body,font,species,count,item.rank,topic,
                    path,{},totals,nullptr,first.get(),&entry);
            Check(totals.direct==1 && entry.observed_reservations==1 &&
                  first->talk.vocabulary().FindWritten(prerequisite)==163,
                  "Missing first lesson before the name question");
            request=TakeDeferred(first->talk,topic,item.rank);
            RecordProgram(seen,*trace);
            first->talk.vocabulary().BeginConversation();
        }
        const unsigned free=prior||later?164:163;
        const auto typed=FamiliarInput(first->talk.vocabulary(),row);
        const auto trace=talk_sweep::Track(first->talk,true);
        TopicProbe lesson;
        lesson.expected_reservation=later?164:163;
        if(prior) {
            lesson.entries.push_back(prerequisite);
            lesson.next_reservation=164;
        }
        lesson.entries.push_back(typed);
        if(row!=600 || !item.player_continues) lesson.entries.emplace_back();
        auto after=std::make_unique<ReturnedVisit>();
        Paths second{Draws::zero,false,direct||later};
        RunPath(std::move(first->talk),first->body,font,species,count,item.rank,topic,second,
                item.route==alternate?Answers{1}:Answers{},totals,later?&request:nullptr,after.get(),&lesson);
        auto& room=after->talk;
        auto words=room.vocabulary();
        Check(totals.direct==1u+later && totals.accepted==(row==600?item.player_answers:item.nickname_answers) &&
              lesson.observed_reservations==lesson.entries.size() && room.ordinary_source_return(),
              "Incomplete lesson after the name response");
        Check(!words.HasField(free,0) && !words.HasField(free,1) && !words.HasField(free,2) &&
              room.learned_word_serial()==unsigned(prior||later) && words.FieldText(row,1)==typed &&
              (!(prior||later) || words.FindWritten(prerequisite)==163) &&
              words.ReserveWord()==int(free),
              "Familiar name replaced a word or held the next dictionary row");

        const auto& program=trace->program;
        const auto point=[&](unsigned site,unsigned op) {
            return std::find_if(program.begin(),program.end(),[&](const auto& step) {
                return step.site==site && step.opcode==op;
            });
        };
        const auto start=point(topic,0x30),store=point(item.assign,0x8a);
        const auto enter=point(call,0x22),resume=point(call+2,0x89);
        Check(start<store && store<enter && enter<resume && resume!=program.end() &&
              enter->outcome==gameplay::RoomScriptVisits::Outcome::target_frame &&
              (enter+1)->site==item.callback && (enter+1)->opcode==0x30 && (resume-1)->opcode==0x31 &&
              std::none_of(enter+1,program.end(),[&](const auto& step) {return step.site==call;}),
              "Missing assignment, callback or return for a familiar name");
        unsigned lines=0;
        for(auto it=enter;it<resume;++it) if(it->opcode==0x48) {
            Check(lesson.messages.count(it->site),"Missing familiar name response");
            ++lines;
        }
        Check(lines==(row==600?0:item.lines),"Wrong response for this profile name");
        RecordProgram(seen,*trace);
        const bool repeat=topic==0x60146 && row==600;
        if(repeat) {
            // The player name schedules the topic again through 9408.
            // Consume that request, then decline any further teaching.
            const auto follow=TakeDeferred(room,topic,item.rank);
            // The native queue owns the call to 249F. No script frame is entered.
            const auto write=point(0x9446,0x21);
            Check(resume<write && write<point(0x944a,0x87) && point(0x944a,0x87)!=program.end() &&
                  write->outcome==gameplay::RoomScriptVisits::Outcome::no_target_frame,
                  "Missing queue write after the name response");
            room.vocabulary().BeginConversation();
            const auto history=talk_sweep::Track(room,true);
            auto end=std::make_unique<ReturnedVisit>();
            Paths replay{Draws::zero,false,true};
            TopicProbe again;
            again.expected_reservation=free;
            again.entries.emplace_back();
            Counts last;
            RunPath(std::move(room),after->body,font,species,0,0,topic,replay,{},last,&follow,end.get(),&again);
            auto final_words=end->talk.vocabulary();
            Check(last.direct==1 && last.accepted==1 && again.observed_reservations==1 &&
                  again.messages.size()==4 && end->talk.ordinary_source_return() &&
                  end->talk.TakeTopicEnqueues().empty() && !end->talk.learned_word_serial() &&
                  final_words.FieldText(row,1)==typed && final_words.ReserveWord()==int(free),
                  "Unfinished repeat after the player name");
            RecordProgram(seen,*history);
            std::cout<<"Lesson repeat "<<last.accepted<<" "<<again.observed_reservations
                     <<" "<<again.messages.size()<<std::endl;
        } else Check(room.TakeTopicEnqueues().empty(),"Unexpected repeated name question");
        std::cout<<(row==1?"Species writer actor ":"Lesson callback actor ")<<species
                 <<" rank "<<item.rank<<" topic "<<topic
                 <<" store "<<item.assign<<" target "<<(enter+1)->site<<" row "<<row
                 <<" lines "<<lines<<" editors "<<lesson.observed_reservations+later
                 <<" answers "<<totals.accepted<<" free "<<free<<" visits "<<totals.direct
                 <<" repeat "<<unsigned(repeat)<<" return 1"<<std::endl;
    }
}

// The first lookup in these six topics also requires an opinion about
// the taught word. Obtain every trait through the repeat lesson prompts.
void CheckWordAfterTraits(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                          const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    struct Topic { unsigned model,rank; Answers answers; TraitPolicy policy; };
    static const Topic cases[]{
        {0,172,{5,0,0,4,0,0},TraitPolicy::roles},
        {0,818,{4,0,1,0},TraitPolicy::roles},
        {1,18,{6,3,0,4},TraitPolicy::mixed},
        {1,19,{6,3,0,0},TraitPolicy::roles},
        {1,20,{6,3,0,0},TraitPolicy::roles},
        {1,24,{6,3,0,0},TraitPolicy::roles},
    };
    for(const auto& item:cases) if(item.model==species) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto& path=item.answers;
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,path.front()+1,&path);
        RepeatForTraits(state->talk,state->body,font,species,1,1,item.policy,"Prompt traits");
        CheckUnfinishedWord(*state,font,species,item.rank,1,seen);
    }
}

// With two usable words the third request becomes reachable. Draw the
// same topic on each copy. Both dictionary lookups must complete first.
void CheckThirdWord(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                    const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    struct Topic {
        unsigned model,rank;
        Answers first,second;
        std::optional<TraitPolicy> policy;
    };
    static const Topic cases[]{
        {0,172,{5,0,0,4,0,0},{0,0,6,0,0,0},TraitPolicy::roles},
        {0,898,{2,0,0,1,0},{1,0,2,0,0,0}},
        {1,18,{6,3,0,4},{6,1,1,0,0},TraitPolicy::mixed},
        {1,19,{6,3,0,0},{6,1,1,0,0},TraitPolicy::roles},
        {1,24,{6,3,0,0},{0,0,6,0,0,0},TraitPolicy::roles},
        {1,29,{4,0,1,0},{6,3,0,0},TraitPolicy::roles},
        {1,356,{10,1,3,0,0},{4,0,1,0}},
        {2,20,{5,1,0,2,0,0},{5,1,0,2,0,0},TraitPolicy::roles},
        {2,137,{0,0,6,0,0,0},{6,5,0,0}},
        {2,138,{0,0,6,0,0,0},{6,5,0,0}},
        {2,324,{6,3,0,0},{12,0,0,0}},
    };
    for(const auto& item:cases) if(item.model==species) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,item.first.front()+1,&item.first);
        capacity_test::Lesson(state->talk,state->body,font,1,164,false,item.second.front()+1,&item.second);
        if(item.policy) RepeatForTraits(state->talk,state->body,font,species,2,1,*item.policy,"Prompt traits");
        CheckUnfinishedWord(*state,font,species,item.rank,2,seen);
    }
}

// Toro's first visit only records a yes or no. The missing-person
// editor belongs to the later visit, after 100 other roster draws.
void CheckLaterPerson(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x1eeda;
    const auto flag=[](const gameplay::RoomTalkState& talk,unsigned bank) {
        return bool(talk.ContactHistoryTables().at(bank).children.at(0).children.at(86/28).word&(1u<<(86%28)));
    };
    Check(!flag(base,1) && PlaceRank(base,topic)==970,"Expected the first question about a person");
    for(unsigned reply:{0u,1u}) {
        auto state=std::make_unique<ReturnedVisit>();
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        Counts totals;
        Paths path{Draws::zero,false,false};
        RunPath(std::move(talk),actor,font,0,base.fallback_list().CandidateCount(),970,topic,
                path,{reply},totals,nullptr,state.get());
        Check(totals.direct==1 && totals.accepted==1 && flag(state->talk,1) &&
              flag(state->talk,2)==!reply && !state->talk.learned_word_serial(),
              "The first answer did not set the two independent flags");
        RecordProgram(seen,*trace);
        unsigned draws=0;
        const auto between=WaitForRepeat(state,font,0,topic,draws);
        Check(draws==100 && between.direct+between.retried==between.runs &&
              flag(state->talk,1) && flag(state->talk,2)==!reply,
              "The answer changed during the exclusion interval");
        CheckUnfinishedWord(*state,font,0,PlaceRank(state->talk,topic),0,seen,reply+1);
    }
}

// Record the actual first answer, cycle the fallback list, then try the
// same entry again through the normal selector. A seen flag can outlive
// the list's hundred-draw exclusion window.
struct HistoryTopic {unsigned who,rank,topic,gate,bit;};

bool TopicRead(const gameplay::RoomTalkState& talk,unsigned bit,unsigned bank=1) {
    const auto flags=talk.ContactHistoryTables();
    return bool(flags.at(bank).children.at(0).children.at(bit/28).word&(1u<<(bit%28)));
}

void CheckRepeatExit(const gameplay::RoomScriptVisits& trace,unsigned pc,bool seen) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    const auto& code=trace.program;
    auto gate=std::find_if(code.begin(),code.end(),[&](const auto& step) {
        return step.site==pc;
    });
    Check(gate!=code.end() && gate->opcode==0x11 &&
          gate->outcome==(seen?Outcome::fallthrough:Outcome::jump),
          "Wrong history branch on the selected topic");
    if(seen) {
        Check(code.end()-gate>3 && gate[1].opcode==0x86 && gate[1].site==pc+4 &&
              gate[2].opcode==0x70 && gate[2].site==pc+5 &&
              gate[3].opcode==0x31 && gate[3].site==pc+6,
              "The guarded conversation did not return its refusal");
    }
}

// The same name can be new, from an exchanged card or from a local
// introduction. The last two must keep their original card row.
void CheckKnownPartner(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
                       const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                       ObservedProgram& seen) {
    constexpr unsigned topic=0x14e59;
    enum Source {unknown,received,introduced};
    for(auto type:{unknown,received,introduced}) for(unsigned reply:{0u,1u}) {
        auto talk=type==received?ReceivedCardFrom(base,dir,1):base;
        const std::string name=type==received?"MINA":"\x82\xc8\x82\xc2\x82\xdf";
        if(type==introduced) Check(talk.vocabulary().IntroduceVisitor(name,14140079)==601,"Missing visitor");
        const auto& before=talk.vocabulary();
        Check(!before.HasField(163,0) && !before.MatchesPredicate(601,0x3f4b) &&
              !TopicRead(talk,7),"Already a partner before the question");
        const auto count=talk.fallback_list().CandidateCount();
        const auto rank=PlaceRank(talk,topic);
        const auto trace=talk_sweep::Track(talk,true);
        auto state=std::make_unique<ReturnedVisit>();
        Counts result;
        TopicProbe visit;
        visit.entries={name};
        Paths path{Draws::zero,false,false};
        RunPath(std::move(talk),actor,font,0,count,rank,topic,path,{reply},result,nullptr,state.get(),&visit);
        const auto& vocab=state->talk.vocabulary();
        const bool known=type!=unknown;
        const auto row=known?601u:163u;
        Check(result.direct==1 && result.accepted==(known?2u:reply?8u:6u) &&
              visit.messages.count(0x14ec1) && visit.messages.count(reply?0x14f81:0x14f06) &&
              TopicRead(state->talk,7) && TopicRead(state->talk,7,2)==!reply,
              "Partner story lost the initial choice");
        Check(vocab.FieldText(row,1)==name && vocab.HasField(163,0)==!known &&
              (vocab.FieldInt(row,0)&0x300)==(type==received?0x200:type==introduced?0x100:0) &&
              state->talk.learned_word_serial()==unsigned(!known) &&
              vocab.MatchesPredicate(row,0x3f4b)==!reply &&
              (!reply || (vocab.FieldInt(row,12)&4)),"Partner classification or card changed");
        Check(visit.messages.count(0x15043)==!known && visit.messages.count(0x150e1)==known &&
              visit.messages.count(0x1507a)==(known && !reply) &&
              visit.messages.count(0x1509a)==(known && reply),
              "Toro used the wrong response for a known partner");
        RecordProgram(seen,*trace);
    }
    std::cout<<"Toro partner new 2 received 2 introduced 2\n";
}

// NEKO 14A3F. Declining to say who it was must not set the
// "already asked" latch. Only a finished exchange enables the callback.
void CheckHeartbreak(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x14a3f;
    const std::string person="\x82\xc8\x82\xc2\x82\xdf";
    const Answers action{5,0,1,0,0,0};
    auto before=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    capacity_test::Lesson(before->talk,before->body,font,0,163,false,6,&action);
    const auto& words=before->talk.vocabulary();
    Check(words.MatchesPredicate(163,0x3f15) && words.MatchesPredicate(163,0x3f1b) &&
          !TopicRead(before->talk,6) && !TopicRead(before->talk,6,2),"Missing action for the heartbreak story");
    for(unsigned choice:{0u,1u,2u}) {
        const bool cancel=choice==2, yes=choice!=1;
        auto talk=before->talk;
        const auto count=talk.fallback_list().CandidateCount();
        const auto rank=PlaceRank(talk,topic);
        const auto trace=talk_sweep::Track(talk,true);
        auto state=std::make_unique<ReturnedVisit>();
        Counts result;
        TopicProbe visit;
        if(yes) visit.entries={cancel?"":person};
        Paths path{Draws::zero,false,false};
        RunPath(std::move(talk),before->body,font,0,count,rank,topic,path,{unsigned(!yes)},
                result,nullptr,state.get(),&visit);
        const auto& learned=state->talk.vocabulary();
        Check(result.accepted==(cancel?2u:yes?9u:1u) &&
              state->talk.learned_word_serial()==(choice?1u:2u) &&
              (!choice ? learned.FindWritten(person)==164 && visit.messages.count(0x14b9f)
                       : !learned.HasField(164,0) && !visit.messages.count(0x14b9f)),
              "Wrong dictionary or reaction after the question about a name");
        Check(result.direct==1 && visit.messages.count(0x14ad4) && !visit.messages.count(0x14d06) &&
              !visit.messages.count(0x14d3c) && TopicRead(state->talk,6)==!cancel &&
              TopicRead(state->talk,6,2)==yes,"Heartbreak wrote the wrong first answer");
        RecordProgram(seen,*trace);
        unsigned draws=0;
        const auto between=WaitForRepeat(state,font,0,topic,draws);
        Check(draws==100 && between.direct+between.retried==between.runs &&
              TopicRead(state->talk,6)==!cancel && TopicRead(state->talk,6,2)==yes,
              "The answer changed during the exclusion interval");
        const auto& source=state->talk;
        const auto& saved=source.vocabulary();
        for(bool restored:{false,true}) {
            auto again=restored?base:source;
            if(restored) {
                again.RestoreContactHistory(source.ContactHistoryTables(),source.ProgressFlagWords());
                again.fallback_list().RestoreSaveTable(source.fallback_list().SaveTable());
                again.vocabulary().RestoreSaveTables(saved.DictionarySaveTable(),saved.QuestionSaveTable());
            }
            const auto options=again.fallback_list().CandidateCount();
            const auto second=PlaceRank(again,topic);
            const auto replay=talk_sweep::Track(again,true);
            auto after=std::make_unique<ReturnedVisit>();
            Counts second_result;
            Paths retry{Draws::zero,false,false};
            TopicProbe later;
            RunPath(std::move(again),state->body,font,0,options,second,topic,retry,
                    cancel?Answers{1}:Answers{1,1},second_result,nullptr,after.get(),&later);
            Check(second_result.direct==1 && second_result.accepted==(cancel?1u:2u) &&
                  later.messages.count(0x14ad4)==cancel && later.messages.count(0x14e34)==!cancel &&
                  later.messages.count(0x14d06)==(choice==0) && later.messages.count(0x14d3c)==(choice==1) &&
                  TopicRead(after->talk,6) && TopicRead(after->talk,6,2)==(choice==0),
                  "Wrong recollection of the heartbreak answer");
            RecordProgram(seen,*replay);
        }
    }
    std::cout<<"Toro heartbreak learned 1 no 1 cancelled 1 repeated 3 restored 3\n";
}

// Compare the current month and day separately with the interviewed
// visitor (Jan 1) and the player's profile (Jan 1 or Jan 2).
template<class Initialize>
void CheckRoboBirthdays(const std::filesystem::path& dir,gameplay::AcceptedProfile& profile,
                        const Initialize& initialize,const recovered::PackageView& font,
                        ObservedProgram& seen) {
    constexpr unsigned topic=0x37865;
    const auto prior=profile;
    for(int birthday:{1,2}) {
        profile=gameplay::AdoptProfile(1,prior.nickname,prior.player,2,1982,1,birthday,1,prior.phone,
                                       {0,0,0,12,31,12,2026});
        auto state=std::make_unique<ReturnedVisit>();
        initialize(state->talk,state->body,2,12);
        profile=prior;
        gameplay::RoomInventory inventory;
        PrepareDisclosedCard(dir,font,1,state->talk,state->body,inventory);
        const auto& contacts=state->talk.vocabulary();
        Check(contacts.CountMatches(0x8180)==1 && contacts.MatchesPredicate(601,0x8180) &&
              (contacts.FriendCard(601).children.at(23).word&0xffff)==0x101,
              "Robo needs the birthday disclosed on the card");
        for(int day:{1,2}) for(unsigned reply:{0u,1u}) {
            auto talk=state->talk;
            talk.SetRoomDay(day+1);
            talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2027,1,day,12,0})));
            const auto rank=PlaceRank(talk,topic);
            const auto count=talk.fallback_list().CandidateCount();
            const auto trace=talk_sweep::Track(talk,true);
            const bool visitor=day==1, player=birthday==day;
            const bool final=reply && !player;
            TopicProbe test;
            Paths path{Draws::zero,false,false};
            Counts totals;
            RunPath(std::move(talk),state->body,font,1,count,rank,topic,path,
                    final?Answers{reply,1}:Answers{reply},totals,nullptr,nullptr,&test);
            const auto& msg=test.messages;
            Check(totals.direct==1 && totals.accepted==1u+unsigned(final) && msg.count(0x378fd) &&
                  msg.count(0x37962)==!reply && msg.count(0x379a2)==(reply && visitor) &&
                  msg.count(0x37a84)==(reply && !visitor) && msg.count(0x37b42)==final &&
                  msg.count(0x37a0e)==(reply && player && visitor) &&
                  msg.count(0x37ae1)==(reply && player && !visitor),
                  "Robo confused the player's birthday with the visitor's");
            RecordProgram(seen,*trace);
        }
    }
    std::cout<<"Robo birthdays both 2 player 2 visitor 2 neither 2\n";
}

// The first question requests a word. Only the deferred story with a
// real answer sets bit 70 and enables the other three questions.
void CheckRoboSeries(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x35628, rank=269;
    const std::string taught="\x82\xc8\x82\xc2\x82\xdf";
    struct Followup {unsigned rank,topic,gate,message;};
    constexpr Followup items[]{
        {266,0x35da6,0x35dba,0x35e13},
        {267,0x35bdd,0x35bf1,0x35c55},
        {268,0x359cb,0x359df,0x35a35},
    };
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    auto visit=[&](const ReturnedVisit& before,bool active) {
        for(const auto& item:items) {
            auto talk=before.talk;
            const auto select=PlaceRank(talk,item.topic);
            Check(TopicRead(talk,70)==active && select==item.rank,"Wrong prerequisite history or rank");
            const auto count=talk.fallback_list().CandidateCount();
            const auto trace=talk_sweep::Track(talk,true);
            auto after=std::make_unique<ReturnedVisit>();
            Counts result;
            TopicProbe test;
            Paths path{Draws::zero,false,false};
            RunPath(std::move(talk),before.body,font,1,count,select,item.topic,path,{},result,nullptr,after.get(),&test);
            const auto& code=trace->program;
            const auto gate=std::find_if(code.begin(),code.end(),[&](const auto& step) {
                return step.site==item.gate;
            });
            Check(gate!=code.end() && gate->opcode==0x12 &&
                  gate->outcome==(active?Outcome::jump:Outcome::fallthrough) &&
                  test.messages.count(item.message)==unsigned(active) && result.direct==active &&
                  result.retried==!active && TopicRead(after->talk,70)==active,
                  "Wrong Robo follow-up before or after the deferred question");
            RecordProgram(seen,*trace);
        }
    };
    auto first=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    visit(*first,false);
    const auto trace=talk_sweep::Track(first->talk,true);
    Counts totals;
    Paths lesson{Draws::zero,false,false};
    TopicProbe entry;
    entry.entries={taught};
    RunPath(first->talk,actor,font,1,base.fallback_list().CandidateCount(),rank,topic,lesson,{0,1},
            totals,nullptr,first.get(),&entry);
    const auto& learned=first->talk.vocabulary();
    Check(totals.direct==1 && !TopicRead(first->talk,70) && !entry.messages.count(0x356dc),
          "Robo set the flag before returning to the queued question");
    Check(learned.FindWritten(taught)==163 && learned.FieldInt(163,7)==64 &&
          learned.FieldInt(163,8)==10 && learned.MatchesPredicate(163,0x7d96),
          "Missing non-food shop before the deferred story");
    const auto request=TakeDeferred(first->talk,topic,rank);
    RecordProgram(seen,*trace);
    for(unsigned reply:{0u,1u}) {
        auto talk=first->talk;
        talk.vocabulary().BeginConversation();
        const auto replay=talk_sweep::Track(talk,true);
        Counts result;
        TopicProbe test;
        Paths path{Draws::zero,false,true};
        auto accepted=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),first->body,font,1,0,0,topic,path,{reply},result,&request,accepted.get(),&test);
        Check(result.direct==1 && result.accepted==1 && TopicRead(accepted->talk,70) &&
              test.messages.count(0x356dc) && test.messages.count(0x35768)==unsigned(!reply) &&
              accepted->talk.TakeTopicEnqueues().empty(),"Missing Robo answer before later questions");
        RecordProgram(seen,*replay);
        visit(*accepted,true);
    }
    std::cout<<"Robo series cold 3 taught 1 replay 2 opened 6\n";
}

// Unlike the guards that ask for a new subject, Robo's 14312 helper
// changes the greeting and continues the same topic.
void CheckRoboRepeat(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    struct Greeting {unsigned rank,topic,bit,branch,opening,followup;};
    constexpr Greeting items[]{
        {508,0x14a00,29,0x14a1a,0x14a24,0x14aa5},
        {499,0x15cf1,43,0x15d02,0x15d14,0x15d7b},
        {491,0x16cc4,52,0x16cde,0x16ce8,0x16d6a},
        {486,0x17816,55,0x1783e,0x17848,0x178a7},
        {485,0x17a61,56,0x17a89,0x17a93,0x17af4},
        {484,0x17cd7,57,0x17cfd,0x17d07,0x17d5f},
        {483,0x17f80,58,0x17fc4,0x17fce,0x18058},
    };
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    for(const auto& [rank,topic,bit,branch,opening,followup]:items) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        for(bool repeat:{false,true}) {
            if(repeat) {
                unsigned draws=0;
                const auto gap=WaitForRepeat(state,font,1,topic,draws);
                Check(draws==100 && gap.runs==100 && gap.direct==100,
                      "Unexpected interval before Robo's second greeting");
            }
            Check(TopicRead(state->talk,bit)==repeat,"Wrong Robo history before an ordinary contact");
            const auto select=PlaceRank(state->talk,topic);
            Check(repeat || select==rank,"Wrong greeting source");
            const auto trace=talk_sweep::Track(state->talk,true);
            Counts totals;
            TopicProbe visit;
            Paths path{Draws::zero,false,false};
            RunPath(state->talk,state->body,font,1,state->talk.fallback_list().CandidateCount(),
                    select,topic,path,{},totals,nullptr,state.get(),&visit);
            const auto& code=trace->program;
            const auto gate=std::find_if(code.begin(),code.end(),[&](const auto& step) {
                return step.site==branch;
            });
            Check(totals.direct==1 && TopicRead(state->talk,bit) && gate!=code.end() &&
                  gate->opcode==0x12 && gate->outcome==(repeat?Outcome::jump:Outcome::fallthrough),
                  "The greeting branch did not match the saved answer");
            // Two first greetings jump over the returning player's line.
            const bool shared=rank!=486 && rank!=485;
            Check(visit.messages.count(opening)==!repeat && visit.messages.count(followup)==(shared||repeat) &&
                  std::any_of(code.begin(),gate,[](const auto& step) {
                      return step.site==0x9ff6 && step.opcode==0x30;
                  })==repeat,"Missing or repeated Robo introduction");
            RecordProgram(seen,*trace);
        }
    }
    std::cout<<"Robo greetings first 7 interval 700 repeat 7 returns 14\n";
}

void CheckSingleUse(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                    const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    constexpr HistoryTopic refs[]{
        {4,348,0x27eec,0x27f00,5},
        {4,347,0x281a3,0x281b7,6},
        {4,128,0x44d37,0x44d4a,0},
        {4,126,0x4516e,0x45182,1},
        {4,124,0x45526,0x4553a,2},
        {4,115,0x46a15,0x46a29,3},
        {4,101,0x485bf,0x485d3,4},
        {1,481,0x185b0,0x185c4,16},
        {1,480,0x187e6,0x187fa,17},
        {1,470,0x19a66,0x19a7a,27},
        {1,436,0x1f1bc,0x1f1d0,68},
        {1,206,0x3ecb8,0x3eccc,69},
        {0,1053,0x14036,0x1404a,3},
        {0,1052,0x142c2,0x142d6,4},
        {0,975,0x1df4f,0x1df63,81},
        {2,473,0x1673f,0x16752,0},
        {2,471,0x16bc6,0x16bda,1},
        {2,433,0x1b2bb,0x1b2cf,2},
        {2,363,0x253f3,0x25407,20},
        {2,247,0x32975,0x32989,3},
        {2,242,0x334cc,0x334e0,4},
        {2,237,0x33d92,0x33da6,5},
        {2,236,0x33f8d,0x33fa1,6},
        {2,235,0x34061,0x34075,7},
        {2,234,0x341ba,0x341ce,8},
        {2,228,0x34c28,0x34c3c,9},
        {2,225,0x35781,0x35795,10},
        {2,222,0x35c73,0x35c87,11},
        {2,221,0x35dd5,0x35de9,12},
        {2,219,0x36171,0x36185,13},
        {2,218,0x36276,0x3628a,14},
        {2,215,0x36775,0x36789,15},
        {2,214,0x36a4f,0x36a63,16},
        {2,169,0x3c39c,0x3c3b0,18},
        {2,144,0x3fa6f,0x3fa83,19},
        {2,19,0x4c279,0x4c28d,17},
    };
    unsigned total=0,runs=0,retries=0;
    for(const auto& [who,rank,topic,gate,bit]:refs) {
        if(who!=species) continue;
        Check(!TopicRead(base,bit),"Unexpected initial history mark");
        auto state=std::make_unique<ReturnedVisit>();
        {
            auto first=base;
            const auto one=talk_sweep::Track(first,true);
            Counts totals;
            Paths path{Draws::zero,false,false};
            TopicProbe lesson;
            if(species==4) lesson.entries={"\x82\xc8\x82\xc2\x82\xdf"};
            RunPath(std::move(first),actor,font,species,base.fallback_list().CandidateCount(),
                    rank,topic,path,{},totals,nullptr,state.get(),species==4?&lesson:nullptr);
            if(species==4) Check(state->talk.learned_word_serial()==1 &&
                    state->talk.vocabulary().FindWritten(lesson.entries.front())==163,
                    "Kaeru must learn the word before marking this visit");
            Check(totals.direct==1 && TopicRead(state->talk,bit),"Missing first visit mark");
            CheckRepeatExit(*one,gate,false);
            RecordProgram(seen,*one);
        }
        unsigned draws=0;
        const auto gap=WaitForRepeat(state,font,species,topic,draws);
        Check(draws==100 && gap.direct+gap.retried==gap.runs && TopicRead(state->talk,bit),
              "Lost conversation history before the topic became eligible");
        runs+=gap.runs;
        const unsigned again=PlaceRank(state->talk,topic);
        // Check the live owner and an independent restore of the three
        // contact tables, progress words and ordinary selection ring.
        for(bool restored:{false,true}) {
            auto talk=restored?base:state->talk;
            if(restored) {
                talk.RestoreContactHistory(state->talk.ContactHistoryTables(),state->talk.ProgressFlagWords());
                talk.fallback_list().RestoreSaveTable(state->talk.fallback_list().SaveTable());
            }
            Check(TopicRead(talk,bit) && PlaceRank(talk,topic)==again,"Wrong restored topic or history");
            const auto back=talk_sweep::Track(talk,true);
            auto after=std::make_unique<ReturnedVisit>();
            Counts second;
            Paths retry{Draws::zero,false,false};
            const auto count=talk.fallback_list().CandidateCount();
            RunPath(std::move(talk),state->body,font,species,count,again,topic,retry,{},second,nullptr,after.get());
            Check(second.retried==1 && TopicRead(after->talk,bit),"Expected a redraw after the first visit");
            CheckRepeatExit(*back,gate,true);
            RecordProgram(seen,*back);
            ++retries;
        }
        ++total;
    }
    if(total) std::cout<<"History actor "<<species<<" first "<<total<<" interval "<<runs
                       <<" redraws "<<retries<<" restored "<<total<<'\n';
}

// Rank 527 can teach one place at a time. Only the fourth contact
// should reach the story about the three places.
void CheckKaeruThreePlaces(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                            const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x165e5,rank=527;
    constexpr unsigned filters[]{0x403a,0x404f,0x4064};
    constexpr int details[]{0x120,0x60,0xa0};
    const std::string labels[]{"\x82\xdd\x82\xb3","\x82\xca\x82\xcc","\x82\xc8\x82\xe7"};
    const Answers checks{0x16640,0x166c5,0x1674c};
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    auto list=base.fallback_list();
    Check(list.Consume(rank)==topic,"Wrong three-place question at Kaeru rank 527");
    for(unsigned known=0;known<=3;++known) {
        gameplay::RoomEventSelection request;
        if(known) request=TakeDeferred(state->talk,topic,rank);
        const auto run=[&](Answers replies,Answers choices,bool teach) {
            auto talk=state->talk;
            talk.vocabulary().BeginConversation();
            const auto trace=talk_sweep::Track(talk,true);
            Paths path{Draws::zero,false,known!=0};
            path.quiz_choices=std::move(choices);
            TopicProbe visit;
            visit.expected_reservation=163+known;
            if(teach) visit.entries={labels[known]};
            else if(known==2 && !replies.back()) visit.entries={""};
            Counts totals;
            auto next=std::make_unique<ReturnedVisit>();
            RunPath(std::move(talk),state->body,font,4,base.fallback_list().CandidateCount(),
                    rank,topic,path,replies,totals,known?&request:nullptr,next.get(),&visit);
            auto& words=next->talk.vocabulary();
            words.BeginConversation();
            const unsigned kept=known+unsigned(teach);
            const auto sites=PromptReturns(*trace,4,known,known<3);
            const unsigned last=known<3?checks[known]+6:0x1696d;
            Check(totals.direct==1 && std::equal(sites.begin(),sites.end(),checks.begin()) &&
                  std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                      return step.site==last && step.opcode==0x31;
                  }) &&
                  next->talk.learned_word_serial()==kept && visit.observed_reservations==visit.entries.size() &&
                  !words.HasField(163+kept,0) && visit.messages.count(0x16759)==unsigned(known==3),
                  "Kaeru skipped a place request or continued the story too early");
            for(unsigned i=0;i<3;++i) {
                Check(words.CountMatches(filters[i])==unsigned(i<kept),"Wrong number of eligible places");
                if(i<kept) Check(words.FindWritten(labels[i])==int(163+i) && words.FieldInt(163+i,7)==64 &&
                                 words.FieldInt(163+i,8)==details[i] && words.MatchesPredicate(163+i,filters[i]),
                                 "A later question changed an earlier place");
            }
            if(!teach) Check(next->talk.TakeTopicEnqueues().empty(),"Unexpected repeated place question");
            if(known==2) {
                Check(visit.messages.count(0x8ed0) && !visit.messages.count(0x1677a),
                      "Missing clarification before the country editor");
                if(!teach) {
                    auto free=words;
                    Check(visit.messages.count(0x3e5f) && !words.HasField(165,1) &&
                          !words.HasField(165,2) && free.ReserveWord()==165,
                          "Declining or cancelling left the country slot occupied");
                }
            }
            if(known==3) {
                const auto expect=[&](unsigned site,unsigned local,unsigned n) {
                    visit.Expect(site,labels[n]);
                    const auto& uses=visit.operands.at(site);
                    Check(std::count_if(uses.begin(),uses.end(),[&](const auto& word) {
                        return word.local==local && word.row==int(163+n) && word.field==1;
                    })==1,"Kaeru confused the three taught places");
                };
                expect(0x1677a,4,1);
                expect(0x167dc,6,2);
                expect(0x1684e,1,0);
                expect(replies.front()?0x16907:0x168a3,1,0);
                Check(!visit.messages.count(replies.front()?0x168a3:0x16907),"Both replies were displayed");
            }
            RecordProgram(seen,*trace);
            return next;
        };
        if(known<2) state=run({0,0,0},{3,2,5},true);
        else if(known==2) {
            // Fork at the same queued contact after asking for clarification.
            run({2,1},{3,2},false);
            run({2,0},{3,2},false);
            state=run({2,0,0,0},{3,2,2,5},true);
        } else {
            run({0},{2},false);
            run({1},{2},false);
        }
    }
}

// With only a city the city-only story is ready, but all three
// comparisons must still request a country. Classify the place by
// answering Kaeru, without applying a dictionary mask from the test.
void CheckCityOnly(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                   const recovered::PackageView& font,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,7);
    RepeatForTraits(state->talk,state->body,font,4,1,1,TraitPolicy::roles,"Prompt traits");
    Check(state->talk.vocabulary().FieldInt(163,8)==32,"The place was already classified");
    auto city=std::make_unique<ReturnedVisit>();
    {
        constexpr unsigned classify=0x1445c;
        const auto trace=talk_sweep::Track(state->talk,true);
        Counts result;
        Paths path{Draws::zero,false,false};
        TopicProbe visit;
        RunPath(state->talk,state->body,font,4,state->talk.fallback_list().CandidateCount(),
                PlaceRank(state->talk,classify),classify,path,{0},result,nullptr,city.get(),&visit);
        Check(result.direct==1 && result.accepted==1 && visit.messages.count(0x145b7) &&
              city->talk.vocabulary().FieldInt(163,8)==96,"The city answer was lost");
        RecordProgram(seen,*trace);
    }
    const auto& words=city->talk.vocabulary();
    Check(words.MatchesPredicate(163,0x40c4) && words.CountMatches(0x40c4)==1,
          "The city-only story needs one place");
    for(unsigned rank:{530u,531u,535u}) {
        auto pool=base.fallback_list();
        const auto selected=pool.Consume(rank);
        CheckUnfinishedWord(*city,font,4,PlaceRank(city->talk,selected),1,seen);
    }
    constexpr unsigned topic=0x16b9e;
    auto talk=city->talk;
    const auto trace=talk_sweep::Track(talk,true);
    auto after=std::make_unique<ReturnedVisit>();
    TopicProbe visit;
    Counts result;
    Paths path{Draws::zero,false,false};
    RunPath(std::move(talk),city->body,font,4,city->talk.fallback_list().CandidateCount(),
            PlaceRank(city->talk,topic),topic,path,{},result,nullptr,after.get(),&visit);
    Check(result.direct==1 && !result.accepted && visit.messages.count(0x16c18) &&
          visit.messages.count(0x16cb8) && after->talk.learned_word_serial()==1 &&
          after->talk.vocabulary().FieldInt(163,4)==words.FieldInt(163,4)+1,
          "The city-only story did not use the single classified place");
    Check(PromptReturns(*trace,4,1,false)==std::vector<unsigned>{0x16c0b},
          "Wrong city-only branch");
    RecordProgram(seen,*trace);
    std::cout<<"City story actor 4 learned 1 row 163 uses 1 returned 1\n";
}
