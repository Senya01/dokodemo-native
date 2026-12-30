// The lookup uses spelling. A different proposed reading must not replace
// the stored one. A new spelling with the same reading needs its own row.
enum class AnotherWord { agree,disagree,explain_yes,explain_no,homophone };
unsigned RepeatLesson(gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
                  const recovered::PackageView& font,unsigned actor,AnotherWord choice,
                  std::optional<unsigned> redraw={},ObservedProgram* revisit=nullptr,
                  ReturnedVisit* next=nullptr,bool retry_after_timeout=false) {
    constexpr unsigned question[]{0xabe9,0xb6cb,0xab1c,0xb815,0xb4f1};
    constexpr unsigned registered[]{0x466d,0x468e,0x9695,0x4597,0x4568};
    constexpr unsigned closing[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
    const std::string kana="\x82\xc8",kanji="\x96\xbc";
    const bool distinct=choice==AnotherWord::homophone;
    const bool explain=choice==AnotherWord::explain_yes || choice==AnotherWord::explain_no;
    const bool positive=choice==AnotherWord::agree || choice==AnotherWord::explain_yes;
    const auto& words=talk.vocabulary();
    const int kind=words.FieldInt(163,7),detail=words.FieldInt(163,8),relation=words.FieldInt(163,12);
    const auto known=words.FieldInt(163,15),properties=words.FieldInt(163,14);
    const bool disliked=(relation&0x18)!=0;
    const auto trace=revisit ? talk_sweep::Track(talk,true) : nullptr;
    constexpr unsigned redirect[2][6]{{0,1,2,0,1,2},{3,4,5,3,4,5}};
    const auto draw=redraw.value_or(0);
    Check(draw<22,"Repeated trait outside the script range");
    if(!redraw) Check(known==0 && properties==0 && !disliked,"First trait already answered");
    const auto trait=draw<6?redirect[disliked][draw]:draw;
    const bool reversed=disliked && trait>=6 && trait<=12;
    bool redrawn=false,expired=false;
    std::vector<std::string> first_options;
    std::vector<unsigned> reactions;
    Check(talk.BeginTeaching() && !talk.BeginTeaching(),"Repeat lesson owner");
    unsigned editors=0,previous=0,questions=0,last=0;
    constexpr unsigned classification[]{0x3fee,0x3ff1,0x402d,0x4038,0x3f1c};
    const int flags=words.FieldInt(163,0),role=words.FieldInt(163,9);
    std::string label;
    bool answered=false;
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Invalid repeated lesson draw");
            if(redraw && *bound==22) {
                Check(!redrawn && editors==1 && !questions,"Unexpected repeated question draw");
                redrawn=true;
                talk.SupplyRandom(draw);
            } else talk.SupplyRandom(0);
        }
        if(talk.word_entry_requested()) {
            Check(++editors==1,"Unexpected second editor for an existing word");
            talk.FinishWordEntry(distinct ? kanji : kana,choice==AnotherWord::disagree ? kana+kana : kana);
        }
        if(!talk.answer_visible()) answered=false;
        unsigned buttons=0;
        const bool wait=retry_after_timeout && !expired && talk.answer_interactive();
        if(wait) {
            if(!talk.answer_ticks()) first_options=talk.answer_options();
        } else if(talk.answer_interactive() && !answered && !previous) {
            if(retry_after_timeout)
                Check(expired && first_options.size()==3 && talk.answer_options()==first_options &&
                      words.FieldInt(163,14)==properties && words.FieldInt(163,15)==known,
                      "Timeout changed the repeated trait or committed an answer");
            unsigned option=1;
            if(distinct) {
                if(!questions) {
                    Check(talk.answer_options().size()==19,"No new category for a different spelling");
                    option=17;
                }
            } else {
                option=explain && !questions ? 3 : (positive!=reversed ? 1 : 2);
                Check(last==question[actor] && talk.answer_options().size()==(questions?2u:3u),
                      "Missing trait question or explanation");
            }
            if(talk.answer_cursor()+1!=option) buttons=0x40;
            else {
                buttons=0x2000;
                answered=true;
                ++questions;
            }
        }
        talk.Step(buttons,true,body.command_ready(),&font);
        previous=buttons;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Existing word frontier "+std::to_string(*pc));
        if(buttons==0x2000) Check(talk.last_answer()>0,"Lost repeated word input");
        if(wait && talk.answer_closing()) {
            Check(talk.answer_ticks()==5400 && redrawn && !questions,"Wrong repeated trait deadline");
            expired=true;
        }
        if(auto cmd=talk.actor_command()) {
            if(retry_after_timeout && redrawn && reactions.size()<3) reactions.push_back(*cmd);
            Check(body.Request(*cmd),"Unsupported existing word motion");
        }
        body.SetMood(talk.mood());
        last=talk.message_pc();
        if(revisit && last==classification[actor] && label.empty())
            label=talk.text();
    }
    Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() && editors==1 &&
          talk.counted_contact()==distinct && last==(distinct?registered[actor]:closing[actor]),"Second lesson did not return");
    Check(words.FindWritten(kana)==163 &&
          words.FieldText(163,1)==kana && words.FieldText(163,2)==kana && words.FieldInt(163,7)==kind &&
          words.FieldInt(163,8)==detail && words.FieldInt(163,12)==relation,
          "The existing word changed identity or classification");
    if(distinct) {
        Check(questions>=3 && talk.learned_word_serial()==2 && talk.learned_word_row()==164 &&
              words.FindWritten(kanji)==164 && words.FieldText(164,2)==kana &&
              words.FieldInt(164,7)==65536 && !words.FieldInt(163,15),"No separate homophone row");
    } else {
        Check(questions==(explain?2u:1u) && talk.learned_word_serial()==1 && !words.HasField(164,0) &&
              redrawn==redraw.has_value() && words.FieldInt(163,15)==(known|(1<<trait)) &&
              words.FieldInt(163,14)==(positive?properties|(1<<trait):properties&~(1<<trait)),
              "Wrong repeated word trait or response");
    }
    if(revisit) {
        // The helper at BFE asks for the classification of the existing
        // spelling before the prompt. Action names have a second dispatch.
        unsigned arms=0,actions=0,reply=0;
        for(const auto& item:trace->program) {
            if(item.site==0xc84) {
                Check(item.opcode==0x13 && item.arm>=1 && item.arm<=18 &&
                      kind==(1<<(item.arm-1)),"Wrong learned word class");
                ++arms;
            }
            if(item.site==0xcd7) ++actions;
            if(item.site>=0x688 && item.site<0x72e && item.opcode==0x31) {
                Check(actions==1 && !reply,"Unexpected action label return");
                reply=item.site;
            }
        }
        Check(arms==1 && actions==unsigned(kind==16),"Repeat lesson skipped the classification lookup");
        if(kind==16) {
            const unsigned expected=!detail ? 0x69d : detail&32 ? 0x6b4 : detail&64 ? 0x6cb :
                detail&16 ? 0x6e2 : detail&8 ? 0x6f9 : detail&2 ? 0x710 : detail&4 ? 0x727 : 0x72d;
            Check(reply==expected,"Action label did not match the stored subtype");
        }
        Check(!label.empty() && words.FieldInt(163,9)==role,"Missing repeat lesson label or changed word role");
        constexpr char hex[]="0123456789abcdef";
        std::string raw;
        for(unsigned char c:label) {
            raw+=hex[c>>4];
            raw+=hex[c&15];
        }
        std::cout<<"Learned label actor "<<actor<<" class "<<kind<<" detail "<<detail<<" role "<<role
                 <<" flags "<<flags<<" positive "<<int(positive)<<" message "<<classification[actor]<<" bytes "<<raw<<'\n';
        RecordProgram(*revisit,*trace);
    }
    if(retry_after_timeout)
        Check(expired && reactions==std::vector<unsigned>{60,41,69},"Wrong Robo retry or answer motion");
    if(next) {
        next->talk=std::move(talk);
        next->body=std::move(body);
    }
    return questions;
}

// Keep the clock and dictionary fixed. Drive each category once, then replay
// its real answer history to take every other choice at each new question.
// A repeated menu falls back to its first choice so redo paths terminate.
using TeachingPaths=std::map<std::pair<int,int>,Answers>;
using WordRoles=std::map<std::tuple<int,int,int>,Answers>;
void CheckLessonChoices(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned species,TeachingPaths* paths=nullptr,TeachingPaths* routes=nullptr,
                        WordRoles* roles=nullptr,ObservedProgram* revisit=nullptr) {
    // Primary class, subtype and accepted answers for the first path of each
    // category. Redo restarts the editor and then takes the first category.
    struct Expected { int kind,detail; unsigned answers; };
    constexpr Expected expected[]{
        {1,18,7}, {4,6,6}, {8,4,5}, {8,26,6}, {2,2,4}, {32,18,6},
        {64,32,4}, {128,2,5}, {512,2,4}, {1024,4,4}, {2048,2,4}, {4096,10,4},
        {8192,2,4}, {8192,8,3}, {16384,0,3}, {32768,24,5}, {65536,0,3}, {131072,0,3},
        {1,18,8},
    };
    std::set<std::pair<int,int>> revisited;
    std::set<std::tuple<int,int,int>> repeated_roles;
    unsigned failures=0,passed=0,primaries=0,alternatives=0,total_answers=0,repeated=0,homophones=0;
    for (unsigned choice=1;choice<=std::size(expected);++choice) {
        std::set<std::pair<unsigned,std::vector<std::string>>> visited;
        std::vector<Answers> pending{{choice-1}};
        while (!pending.empty()) {
            const auto prefix=pending.back();
            pending.pop_back();
            const bool primary=prefix.size()==1;
            auto talk=base;
            auto body=actor;
            const std::string kana="\x82\xc8";
            unsigned previous=0,editors=0,selected=0,last=0;
            Answers played;
            Answers prior;
            bool answered=false;
            try {
                Check(talk.BeginTeaching() && !talk.BeginTeaching(),"Free lesson did not own the room");
                for (unsigned t=0;t<20000 && !talk.finished();++t) {
                    if (!body.Advance()) throw std::runtime_error(body.error());
                    if (auto bound=talk.random_requested()) {
                        Check(*bound>0,"Invalid lesson draw");
                        talk.SupplyRandom(0);
                    }
                    if (talk.word_entry_requested()) {
                        Check(++editors<=6,"Repeated lesson editor");
                        talk.FinishWordEntry(kana,kana);
                    }
                    if (!talk.answer_visible()) answered=false;
                    unsigned buttons=0;
                    if (talk.answer_interactive() && !answered && !previous) {
                        const auto& labels=talk.answer_options();
                        if (played.empty()) Check(labels.size()==19,"Missing complete category list");
                        const auto index=played.size()<prefix.size()?prefix.at(played.size()):0u;
                        Check(index<labels.size(),"Unexpected lesson options");
                        if (talk.answer_cursor()==index) {
                            if (labels.size()==19) ++selected;
                            else if (played.size()>=prefix.size() && visited.emplace(last,labels).second) {
                                for (unsigned alt=1;alt<labels.size();++alt) {
                                    Answers path=played;
                                    path.push_back(alt);
                                    pending.push_back(std::move(path));
                                }
                            }
                            if((routes || roles) && labels.size()==5) prior=played;
                            played.push_back(index);
                            buttons=0x2000;
                            answered=true;
                        } else buttons=0x40;
                    }
                    talk.Step(buttons,true,body.command_ready(),&font);
                    previous=buttons;
                    if (!talk.error().empty()) throw std::runtime_error(talk.error());
                    if (auto at=talk.ordinary_frontier()) throw std::runtime_error("Unhandled lesson call "+std::to_string(*at));
                    if (buttons==0x2000) Check(talk.last_answer()==int(played.back()+1),"Lost lesson input");
                    if (auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported actor motion");
                    body.SetMood(talk.mood());
                    last=talk.message_pc();
                }
                const auto row=talk.learned_word_row();
                const auto& words=talk.vocabulary();
                Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
                      played.size()>=prefix.size() && row && *row==163 && words.FieldText(*row,1)==kana &&
                      words.FieldText(*row,2)==kana && (words.FieldInt(*row,0)&0x24)==0x24 &&
                      words.FieldInt(*row,7)>0,"Missing learned word or return");
                if(revisit && editors==1 && selected==1 && choice<=18 &&
                   repeated_roles.emplace(words.FieldInt(*row,7),words.FieldInt(*row,8),words.FieldInt(*row,9)).second) {
                    revisited.emplace(words.FieldInt(*row,7),words.FieldInt(*row,8));
                    // Start both questions from the actual newly taught row.
                    for(const auto response:{AnotherWord::agree,AnotherWord::disagree})
                        RepeatLesson(talk,body,font,species,response,{},revisit);
                }
                if (paths && editors==1 && selected==1 && choice<=18) {
                    const auto type=std::pair{words.FieldInt(*row,7),words.FieldInt(*row,8)};
                    if(routes && !prior.empty()) {
                        auto [found,fresh]=routes->try_emplace(type,prior);
                        if(!fresh && found->second.size()>prior.size()) found->second=prior;
                    }
                    if(roles && !prior.empty()) {
                        const auto role=std::tuple{type.first,type.second,words.FieldInt(*row,9)};
                        const auto [it,inserted]=roles->try_emplace(role,prior);
                        if(!inserted && it->second.size()>prior.size()) it->second=prior;
                    }
                    auto path=played;
                    while(path.size()>1 && !path.back()) path.pop_back();
                    auto [it,inserted]=paths->try_emplace(type,path);
                    if(!inserted && path.size()<it->second.size()) it->second=std::move(path);
                }
                if (primary) {
                    const auto& want=expected[choice-1];
                    Check(played.size()==want.answers && editors==(choice==19?2u:1u) && selected==editors &&
                          words.FieldInt(*row,7)==want.kind && words.FieldInt(*row,8)==want.detail &&
                          (words.FieldInt(*row,12)&6),"Category, subtype or response differed");
                    for(auto response:{AnotherWord::agree,AnotherWord::disagree,AnotherWord::explain_yes,
                                       AnotherWord::explain_no,AnotherWord::homophone}) {
                        RepeatLesson(talk,body,font,species,response);
                        if(response==AnotherWord::homophone) ++homophones; else ++repeated;
                    }
                    ++primaries;
                } else ++alternatives;
                ++passed;
                total_answers+=static_cast<unsigned>(played.size());
            } catch (const std::exception& e) {
                if (++failures<=20) {
                    std::cerr<<"Lesson "<<species<<" choice "<<choice<<" editors "<<editors<<" answers "<<played.size()
                             <<" last "<<std::hex<<last<<std::dec<<" picked";
                    for (auto v:played) std::cerr<<" "<<v+1;
                    std::cerr<<" error "<<e.what()<<std::endl;
                }
            }
        }
    }
    if(revisit) {
        std::cout<<"Learned labels actor "<<species<<" pairs "<<revisited.size()
                 <<" roles "<<repeated_roles.size()<<" responses "<<2*repeated_roles.size()<<std::endl;
        Check(revisited.size()==81 && repeated_roles.size()==101,"Missing repeated word category or role");
    }
    std::cout<<"Actor "<<species<<" completed lessons "<<primaries<<" alternatives "<<alternatives
             <<" paths "<<passed<<" answers "<<total_answers<<" errors "<<failures<<std::endl;
    std::cout<<"Actor "<<species<<" repeat lessons "<<repeated<<" homophones "<<homophones<<std::endl;
    Check(!failures && primaries==19 && alternatives==614 && passed==primaries+alternatives && total_answers==5496 &&
          repeated==76 && homophones==19,
          "Incomplete teaching choices");
}
