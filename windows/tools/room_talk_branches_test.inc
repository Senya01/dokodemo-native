// One direct BI 11 switch per actor, plus the second switch in KAERU.
// These ranks select normal F6 entries. Only the room's random requests
// receive values. No instruction pointer or conversation state is injected.
namespace vm_branches {
struct Route {
    unsigned rank, topic, site, previous, choices, answers, trials;
};
constexpr Route routes[]{
    {743,0x359ed,0x35a42,0x35a25,5,2,10},
    {239,0x3a142,0x3a146,0,      3,0, 3},
    {108,0x428d0,0x4296a,0x4295c,3,0, 3},
    {177,0x3e856,0x3e8ee,0x3e8c4,3,0, 3},
    {330,0x2a604,0x2a660,0x2a637,4,3,48},
};

// Read the selected procedure and its literals independently from the
// packaged script. This also distinguishes choices that share a message PC.
struct Reader {
    std::ifstream input;
    explicit Reader(const std::filesystem::path& path) : input(path,std::ios::binary) {
        Check(bool(input),"Missing conversation source");
    }
    unsigned Number(unsigned n=4) {
        unsigned value=0;
        for(unsigned i=0;i<n;++i) {
            const auto c=input.get();
            Check(c!=std::char_traits<char>::eof(),"Truncated conversation index");
            value|=unsigned(c)<<(8*i);
        }
        return value;
    }
    std::string Bytes(unsigned n) {
        Check(n<=0x1000000,"Oversized conversation record");
        std::string bytes(n,'\0');
        Check(bool(input.read(bytes.data(),n)),"Truncated conversation record");
        return bytes;
    }
};

struct Source {
    unsigned entry;
    std::string code,suffix;
    std::map<unsigned,std::string> pool;
    Source(const std::filesystem::path& dir,unsigned species) : entry(routes[species].topic) {
        constexpr const char* names[]{"toro-topics.bin","robo-introduction.bin","usagi-introduction.bin",
                                      "inu-introduction.bin","kaeru-introduction.bin"};
        Reader file(dir/names[species]);
        const auto format=file.Bytes(4);
        unsigned blocks=0,strings=0;
        if(!species) {
            Check(format=="RTP5","Wrong Toro topic layout");
            blocks=file.Number();
            strings=file.Number();
            file.Bytes(16); // Four remaining section counts.
            Reader intro(dir/"toro-introduction.bin");
            Check(intro.Bytes(4)=="RTK3","Wrong Toro introduction layout");
            intro.Number(2);
            const auto size=intro.Number(2);
            intro.Bytes(6);
            suffix=intro.Bytes(size);
        } else {
            Check(format==(species==1?"RRI9":"RAI8"),"Wrong named actor topic layout");
            blocks=file.Number(2);
            strings=file.Number(2);
            file.Number(2);
            const auto size=file.Number(2);
            const auto first=file.Number(2);
            const auto second=file.Number(2);
            suffix=file.Bytes(size);
            file.Bytes(first+second);
        }
        for(unsigned i=0;i<blocks;++i) {
            const auto pc=file.Number();
            auto body=file.Bytes(file.Number());
            if(pc==entry) code=std::move(body);
        }
        Check(!code.empty(),"Missing branch procedure");
        for(unsigned i=0;i<strings;++i) {
            const auto offset=file.Number();
            pool.emplace(offset,file.Bytes(file.Number()));
        }
    }

    void Switch(unsigned pc,unsigned bound) const {
        const unsigned expected[]{0x80,bound,0x8b,0x11,1,0x89,0x13};
        for(unsigned i=0;i<std::size(expected);++i)
            Check(unsigned(static_cast<unsigned char>(code.at(pc-entry-2+i)))==expected[i],
                  "Changed BI 11 selector or switch");
    }

    std::string Text(unsigned pc,const std::vector<std::string>& locals={},unsigned opcode=0x48) const {
        std::size_t next=pc-entry;
        const auto read=[&] { return unsigned(static_cast<unsigned char>(code.at(next++))); };
        Check(read()==opcode,"Unexpected text instruction");
        std::string out;
        for(unsigned c=read();c;c=read()) {
            if(c==0x14 || c==0x17) {
                unsigned id=read();
                id|=read()<<8;
                if(c==0x14) out+=locals.at(id);
                else if(id==0x17) out+=suffix;
                else {
                    Check(entry==0x2a604 && id==0x1a,"Unknown response suffix");
                    out+=pool.at(5); // KAERU G1A.
                }
            } else out+=static_cast<char>(c);
        }
        Check(!out.empty(),"Missing source reply");
        return out;
    }
};

struct Message {
    unsigned pc,action;
    std::string text;
};
struct Expected {
    Message first,second,question,response;
    std::vector<std::string> options;
};

Expected Replies(const Source& source,gameplay::RoomVocabulary words,unsigned species,
                 unsigned choice,unsigned next,unsigned answer) {
    // All non-target draws select index zero. Mirror the 128C word requests
    // on a separate vocabulary so the live interpreter owns every real write.
    if(species>=2) words.BeginConversation();
    const auto word=[&](unsigned filter,unsigned fallback,unsigned exclusion=0) {
        words.Candidates(filter,0,true);
        return words.Word(words.FinishLookup(0),source.pool.at(fallback),exclusion,true);
    };
    Expected expected{};
    if(species==0) {
        const auto a=word(0x674d,0xe31,0x674f);
        const auto b=word(0x676b,0x186);
        constexpr unsigned strings[]{0x35a51,0x35a7c,0x35aa2,0x35acd,0x35afe};
        const auto branch=source.Text(strings[choice],{a,b},0x8e);
        expected.first={0x35b39,42,source.Text(0x35b39,{a,b,branch})};
        expected.question={0x35b63,51,source.Text(0x35b63)};
        expected.options={source.pool.at(0xcdbe),source.pool.at(0xbce6)};
        const auto pc=answer==1?0x35b8du:0x35c14u;
        expected.response={pc,answer==1?69u:51u,source.Text(pc)};
    } else if(species==1) {
        constexpr unsigned values[]{0xcf02,0xcf06,0xcf0a};
        expected.first={0x3a21e,39,source.Text(0x3a21e,{source.pool.at(values[choice])})};
    } else if(species==2) {
        constexpr unsigned messages[]{0x4297c,0x429a0,0x429c0},actions[]{40,42,52};
        const auto pc=messages[choice];
        expected.first={pc,actions[choice],source.Text(pc,{word(0x72ca,0xb923)})};
    } else if(species==3) {
        constexpr unsigned messages[]{0x3e8fa,0x3e918,0x3e934};
        const auto pc=messages[choice];
        expected.first={pc,38,source.Text(pc)};
    } else {
        constexpr unsigned first[]{0x2a66c,0x2a681,0x2a69e,0x2a6b3};
        constexpr unsigned second[]{0x2a6e0,0x2a6f3,0x2a708,0x2a71f};
        expected.first={first[choice],51,source.Text(first[choice])};
        expected.second={second[next],51,source.Text(second[next])};
        expected.question={0x2a760,66,source.Text(0x2a760,{"","Nana"})};
        expected.options={source.pool.at(0xc373),source.pool.at(0xbca4),source.pool.at(0xc380)};
        // The script joins answers two and three at the same reply.
        const auto pc=answer==1?0x2a7a3u:0x2a82du;
        expected.response={pc,answer==1?40u:51u,source.Text(pc,{"","Nana"})};
    }
    return expected;
}

void Play(gameplay::RoomTalkState talk,gameplay::ColdRoomActor actor,const recovered::PackageView& font,
          unsigned species,unsigned count,unsigned choice,unsigned next,unsigned answer,const Expected& expected) {
    const auto& route=routes[species];
    std::vector<const Message*> replies{&expected.first};
    if(expected.second.pc) replies.push_back(&expected.second);
    if(expected.question.pc) {
        replies.push_back(&expected.question);
        replies.push_back(&expected.response);
    }
    Check(expected.options.size()==route.answers && answer<=route.answers,"Wrong number of answer labels");
    Check(species>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
          "Missing ordinary contact dispatcher");
    unsigned previous=0,message=0,action=0,targets=0,checked=0;
    bool selected=false,answered=false;
    for(unsigned tick=0;tick<12000 && !talk.finished();++tick) {
        if(auto bound=talk.random_requested()) {
            unsigned value=0;
            if(!selected) {
                Check(*bound==count,"Wrong source roster size");
                selected=true;
                value=route.rank;
            } else if(!targets && message==route.previous) {
                Check(*bound==route.choices,"Wrong first BI 11 range");
                value=choice;
                ++targets;
            } else if(species==4 && message==0x2a6c3) {
                Check(*bound==4 && targets==1 && checked==1,"Unexpected second KAERU selector");
                value=next;
                ++targets;
            }
            Check(value<*bound,"Out-of-range room draw");
            talk.SupplyRandom(value);
        }
        Check(!talk.word_entry_requested(),"Unexpected word editor in a switch response");
        unsigned buttons=0;
        if(talk.answer_interactive() && !previous) {
            Check(answer && !answered && message==expected.question.pc && checked+1==replies.size() &&
                  talk.answer_options()==expected.options,"Wrong question, answer order or labels");
            buttons=talk.answer_cursor()+1==answer ? 0x2000u : 0x40u;
        }
        if(const auto command=talk.actor_command())
            if(!actor.Request(*command)) throw std::runtime_error("Missing actor command "+std::to_string(*command));
        if(!actor.Advance()) throw std::runtime_error(actor.error());
        talk.Step(buttons,true,actor.command_ready(),&font);
        previous=buttons;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto frontier=talk.ordinary_frontier())
            throw std::runtime_error("Unsupported conversation site "+std::to_string(*frontier));
        if(buttons==0x2000) {
            Check(talk.last_answer()==int(answer),"Answer not consumed by BI 21");
            answered=true;
        }
        if(auto command=talk.actor_command()) action=*command;
        if(message==talk.message_pc()) continue;
        message=talk.message_pc();
        if(checked==replies.size() || message!=replies[checked]->pc) continue;
        const auto& reply=*replies[checked];
        Check(targets && (!expected.second.pc || !checked || targets==2) &&
              (message!=expected.response.pc || answered),"Premature branch reply");
        Check(talk.message_indirect_topic()==route.topic,"Reply belongs to another procedure");
        Check(action==reply.action,"Unexpected branch actor command");
        Check(talk.text()==reply.text,"Reply differs from the selected script text");
        ++checked;
    }
    Check(talk.finished(),"Unfinished conversation branch");
    Check(!talk.ordinary_rejected(),"Scripted refusal in an accepted branch");
    Check(talk.ordinary_source_return() && !talk.ordinary_active(),"Missing ordinary source return");
    Check(selected && targets==(species==4?2u:1u) && checked==replies.size() && answered==(answer!=0),
          "Missing selector, reply or answer");
    const auto history=talk.fallback_list().SaveTable();
    const auto& entries=history.children.at(0).children;
    Check(entries.size()==100 && entries.front().word==(0x70000000u|route.topic) &&
          std::all_of(entries.begin()+1,entries.end(),[](const auto& cell){return !cell.word;}),
          "Wrong roster entry or a retry masked the selected branch");
}

void Verify(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned species,
            const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
            gameplay::RoomFallbackList roster) {
    const auto& route=routes[species];
    const auto count=roster.CandidateCount();
    Check(roster.Consume(route.rank)==route.topic,"Wrong source rank for conversation switch");
    const Source source(dir,species);
    source.Switch(route.site,route.choices);
    if(species==4) source.Switch(0x2a6d4,4);
    unsigned trials=0,answers=0;
    std::set<std::string> first_texts,second_texts;
    for(unsigned choice=0;choice<route.choices;++choice) {
        for(unsigned next=0;next<(species==4?4u:1u);++next) {
            for(unsigned answer=route.answers?1u:0u;answer<=route.answers;++answer) {
                const auto key=[&](std::ostream& out) {
                    out<<"VM branch actor "<<species<<" rank "<<route.rank<<" topic "<<std::hex<<route.topic
                       <<" site "<<route.site<<std::dec<<" draw "<<choice<<"/"<<route.choices
                       <<" second "<<next<<"/"<<(species==4?4:0)<<" answer "<<answer<<"/"<<route.answers;
                };
                try {
                    const auto expected=Replies(source,base.vocabulary(),species,choice,next,answer);
                    Play(base,actor,font,species,count,choice,next,answer,expected);
                    first_texts.insert(expected.first.text);
                    if(expected.second.pc) second_texts.insert(expected.second.text);
                    ++trials;
                    answers+=answer!=0;
                    key(std::cout);
                    std::cout<<" message "<<std::hex<<expected.first.pc<<" next "<<expected.second.pc
                             <<" response "<<expected.response.pc<<std::dec<<" action "<<expected.first.action
                             <<" reaction "<<expected.response.action<<" attempts 1 outcome returned\n";
                } catch(const std::exception& e) {
                    key(std::cerr);
                    std::cerr<<" outcome failed "<<e.what()<<'\n';
                    throw;
                }
            }
        }
    }
    Check(first_texts.size()==route.choices && second_texts.size()==(species==4?4u:0u) &&
          trials==route.trials && answers==(route.answers?trials:0u),"Incomplete branch coverage");
    std::cout<<"VM branches actor "<<species<<" trials "<<trials<<" answers "<<answers
             <<" first texts "<<first_texts.size()<<" second texts "<<second_texts.size()
             <<" direct "<<trials<<" retries 0 refusals 0 unsupported 0\n";
}
} // namespace vm_branches
