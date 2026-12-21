// Keep the clock and dictionary fixed. Drive each category once, then replay
// its real answer history to take every other choice at each new question.
// A repeated menu falls back to its first choice so redo paths terminate.
void CheckLessonChoices(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned species) {
    // Primary class, subtype and accepted answers for the first path of each
    // category. Redo restarts the editor and then takes the first category.
    struct Expected { int kind,detail; unsigned answers; };
    constexpr Expected expected[]{
        {1,18,7}, {4,6,6}, {8,4,5}, {8,26,6}, {2,2,4}, {32,18,6},
        {64,32,4}, {128,2,5}, {512,2,4}, {1024,4,4}, {2048,2,4}, {4096,10,4},
        {8192,2,4}, {8192,8,3}, {16384,0,3}, {32768,24,5}, {65536,0,3}, {131072,0,3},
        {1,18,8},
    };
    unsigned failures=0,passed=0,primaries=0,alternatives=0,total_answers=0;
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
                if (primary) {
                    const auto& want=expected[choice-1];
                    Check(played.size()==want.answers && editors==(choice==19?2u:1u) && selected==editors &&
                          words.FieldInt(*row,7)==want.kind && words.FieldInt(*row,8)==want.detail &&
                          (words.FieldInt(*row,12)&6),"Category, subtype or response differed");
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
    std::cout<<"Actor "<<species<<" completed lessons "<<primaries<<" alternatives "<<alternatives
             <<" paths "<<passed<<" answers "<<total_answers<<" errors "<<failures<<std::endl;
    Check(!failures && primaries==19 && alternatives==614 && passed==primaries+alternatives && total_answers==5496,
          "Incomplete teaching choices");
}
