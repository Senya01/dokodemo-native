// ROBO 35023 reads GAME36 after the second question. KAERU 5822B
// reads GAME23 between questions three and four. Exercise the normal
// contact and calendar owners and observe the resulting KSC/ASC stream.
namespace vm_situations {
using Strings=std::vector<std::string>;

struct Source {
    std::map<unsigned,std::string> code,pool;
    std::string suffix;

    Source(const std::filesystem::path& dir,unsigned species) {
        vm_branches::Reader file(dir/(species==1?"robo-introduction.bin":"kaeru-introduction.bin"));
        Check(file.Bytes(4)==(species==1?"RRI9":"RAI8"),"Unexpected situation source layout");
        const auto blocks=file.Number(2);
        const auto strings=file.Number(2);
        file.Number(2);
        const auto size=file.Number(2);
        const auto first=file.Number(2);
        const auto second=file.Number(2);
        suffix=file.Bytes(size);
        file.Bytes(first+second);
        for(unsigned i=0;i<blocks;++i) {
            const auto pc=file.Number();
            auto body=file.Bytes(file.Number());
            if(species==1 ? pc==0x35023 || pc==0x3a142 : pc==0xa773 || (pc>=0x570fd && pc<=0x5822b))
                code.emplace(pc,std::move(body));
        }
        for(unsigned i=0;i<strings;++i) {
            const auto offset=file.Number();
            pool.emplace(offset,file.Bytes(file.Number()));
        }
        const unsigned service[]{0x80,species==1?36u:23u,0x84,0x8b,0xf0,2};
        const auto& root=code.at(species==1?0x35023:0x5822b);
        const unsigned start=species==1 ? 0x350f0-0x35023 : 0x583d9-0x5822b;
        for(unsigned i=0;i<std::size(service);++i)
            Check(static_cast<unsigned char>(root.at(start+i))==service[i],"Changed GAME selector or argument");
    }

    // Expand the selected original instructions independently. The four
    // extra global suffixes are KAERU G18..G1B, in script order.
    std::string Text(unsigned pc,const Strings& locals={},unsigned opcode=0x48) const {
        auto body=code.upper_bound(pc);
        Check(body!=code.begin(),"Missing situation procedure");
        --body;
        auto next=pc-body->first;
        const auto read=[&]{ return unsigned(static_cast<unsigned char>(body->second.at(next++))); };
        Check(read()==opcode,"Unexpected situation text opcode");
        std::string text;
        for(unsigned c=read();c;c=read()) {
            if(c==0x14 || c==0x17) {
                unsigned id=read();
                id|=read()<<8;
                if(c==0x14) text+=locals.at(id);
                else if(id==0x17) text+=suffix;
                else {
                    constexpr unsigned extra[]{5,10,5,15};
                    Check(id>=0x18 && id<=0x1b,"Unexpected situation global");
                    text+=pool.at(extra[id-0x18]);
                }
            } else text+=static_cast<char>(c);
        }
        Check(!text.empty(),"Missing situation text");
        return text;
    }
};

struct Trace {
    struct Line {
        unsigned action,topic;
        std::string text;
        std::vector<gameplay::RoomMessageWord> words;
    };
    std::map<unsigned,Line> messages;
    Answers draws,commands,questions;
    std::vector<Strings> labels;

    void Expect(const Source& source,unsigned pc,unsigned action,unsigned topic=0,const Strings& locals={}) const {
        const auto it=messages.find(pc);
        if(it==messages.end() || it->second.action!=action || it->second.topic!=topic ||
           it->second.text!=source.Text(pc,locals))
            throw std::runtime_error("Wrong situation reply or actor command at PC "+std::to_string(pc));
    }
    void Question(const Source& source,unsigned index,unsigned pc,unsigned first,unsigned second) const {
        Check(questions.at(index)==pc && labels.at(index)==Strings{source.pool.at(first),source.pool.at(second)},
              "Wrong situation question or answer labels");
    }
};

Trace Play(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,const recovered::PackageView& font,
           unsigned now,unsigned period,const Answers& answers,bool robo=false) {
    Trace trace;
    unsigned previous=0,action=0,message=talk.message_pc();
    for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
        if(auto bound=talk.random_requested()) {
            unsigned pick=0;
            if(robo && trace.draws.empty()) {
                Check(*bound==512,"ROBO did not start at the full contact roster");
                pick=273;
            } else if(robo && trace.draws.size()==1 && *bound==511) {
                pick=239; // After 3503E returns false, retry with 3A142.
            }
            Check(pick<*bound,"Out-of-range situation draw");
            talk.SupplyRandom(pick);
            trace.draws.push_back(*bound);
        }
        Check(!talk.word_entry_requested(),"Unexpected situation editor");
        unsigned buttons=0;
        if(talk.answer_interactive() && !previous) {
            const auto target=answers.at(trace.labels.size());
            Check(target && target<=talk.answer_options().size(),"Unavailable situation answer");
            buttons=talk.answer_cursor()+1==target ? 0x2000u : 0x40u;
            if(buttons==0x2000) {
                trace.questions.push_back(talk.message_pc());
                trace.labels.push_back(talk.answer_options());
            }
        }
        if(!body.Advance(now)) throw std::runtime_error(body.error());
        talk.SetCalendarMinute(now);
        talk.SetOutingEnvironment(false,body.light_on(),period,0);
        talk.SetOutingActorFlags(body.source_field5c(),body.source_flag25a());
        talk.SetActorField50(int(body.source_field50()));
        talk.Step(buttons,body.talk_ready(),body.command_ready(),&font);
        previous=buttons;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto frontier=talk.ordinary_frontier())
            throw std::runtime_error("Unsupported situation site "+std::to_string(*frontier));
        if(buttons==0x2000)
            Check(talk.last_answer()==int(answers.at(trace.labels.size()-1)),"BI 21 missed the selected answer");
        body.SetMood(talk.mood());
        if(auto command=talk.actor_command()) {
            action=*command;
            if(!body.Request(action)) throw std::runtime_error("Missing situation ASC "+std::to_string(action));
            trace.commands.push_back(action);
        }
        if(message!=talk.message_pc()) {
            message=talk.message_pc();
            trace.messages.emplace(message,Trace::Line{action,talk.message_indirect_topic(),
                                   std::string(talk.text()),talk.message_word_operands()});
        }
    }
    Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
          !talk.ordinary_rejected(),"Situation failed to return from its source");
    Check(trace.labels.size()==answers.size(),"Missing situation answer");
    return trace;
}

std::string PathKey(const Answers& choices) {
    std::string key;
    for(const auto choice:choices) key+=std::to_string(choice);
    return key.empty()?"0":key;
}

gameplay::KscSaveValue PeerCard(const std::filesystem::path& dir,unsigned now) {
    gameplay::ProfileText nickname,player,phone;
    Check(nickname.Assign("KUMA") && player.Assign("MINA") && phone.Assign("789"),"Bad peer profile");
    const auto profile=gameplay::AdoptProfile(0,nickname,player,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    gameplay::RoomVocabulary peer;
    std::string error;
    if(!peer.Load(dir,profile,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner init;
    init.ApplyInitializerTimeT32(168,1,"ROBO situation peer");
    peer.SetCalendarMinute(now);
    peer.StartActorScript(0,&init);
    auto card=peer.OwnFriendCard();
    Check(card.children.size()==30 && card.children[0].word==0x20000002 &&
          card.children[1].text=="MINA" && card.children[25].text=="789","Unexpected source card");
    return card;
}

enum class Card { received, relation_only, no_phone, no_relation, linked };

void RoboTrial(const Source& source,const recovered::PackageView& font,
               const gameplay::KscSaveValue& card,int visitor_flags,Card state,
               gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
               unsigned now,unsigned period,const Answers& choices) {
    talk.SetCalendarMinute(now);
    talk.SetRoomDay(2);
    auto& words=talk.vocabulary();
    if(state==Card::no_phone) {
        Check(words.IntroduceVisitor(card.children.at(1).text,int(now))==601 &&
              !words.FriendCard(601).children.at(25).word,"Unexpected phone in a local visitor row");
    } else {
        Check(words.ReceiveFriendCard(card)==601 && !words.FieldInt(601,0) &&
              words.FriendCard(601).children.at(25).text==card.children.at(25).text,
              "Receiving a peer card changed its phone or flags");
    }
    // A received card currently loses flag 2 without gaining visitor flags.
    // Only the explicit fixtures below combine the source card with visitor
    // flags and/or a relationship. Keep the unmodified receive path separate.
    if(state==Card::linked || state==Card::no_relation) words.WriteNumber(601,0,visitor_flags);
    if(state==Card::linked || state==Card::no_phone || state==Card::relation_only) words.SetRelationship(601,2);
    words.BeginConversation();
    const bool linked=state==Card::linked;
    Check(words.PredicateGroup(0x7d08,0)==std::vector<int>{0,6,4,11,7,2,0,8,0x300,25,1,0,12,8,6} &&
          words.CountMatches(0x7d08)==unsigned(linked) && words.MatchesPredicate(601,0x7d08)==linked,
          "Unexpected CT7D08 eligibility");
    const auto uses=words.FieldInt(601,4),last=words.FieldInt(601,6);
    Check(talk.named_contact_entry()==0x5bdb8 && talk.BeginOrdinaryTopic(talk.named_contact_entry()),
          "Missing ROBO contact dispatcher");
    const auto trace=Play(talk,body,font,now,period,choices,true);
    const auto history=talk.fallback_list().SaveTable();
    const auto& entries=history.children.at(0).children;
    Check(entries.size()==100 && entries[0].word==0x70035023 &&
          entries[1].word==(linked?0u:0x7003a142u) &&
          std::all_of(entries.begin()+2,entries.end(),[](const auto& cell){return !cell.word;}),
          "Wrong ROBO attempt history");
    Check(words.FieldInt(601,4)==uses+int(linked) && words.FieldInt(601,6)==(linked?int(now):last) &&
          !(words.FieldInt(601,11)&2),"Wrong ROBO visitor usage or cleanup");
    Check(trace.draws.at(1)==(linked?1u:511u) && trace.draws.at(2)==(linked?9u:3u),
          "Wrong CT7D08, CT24E6 or retry draw");
    if(!linked) {
        const auto first=trace.messages.lower_bound(0x35023);
        Check(first==trace.messages.end() || first->first>0x3527b,"Rejected ROBO topic leaked a message");
        trace.Expect(source,0x3a21e,39,0x3a142,{source.pool.at(0xcf02)});
        return;
    }
    constexpr unsigned topic=0x35023;
    const Strings locals{"",words.DisplayName(601),"",card.children[25].text,source.pool.at(0x8e1d),"Nana"};
    trace.Expect(source,0x3507e,41,topic,locals);
    trace.Question(source,0,0x3507e,0x9813,0xc910);
    if(choices.at(0)==2) {
        Check(!trace.messages.count(0x350de),"ROBO disclosed a phone after a negative reply");
        trace.Expect(source,0x3524c,69,topic);
        return;
    }
    trace.Expect(source,0x350c0,40,topic);
    trace.Expect(source,0x350d5,40,topic);
    trace.Expect(source,0x350de,40,topic,locals);
    // 350DE is a 16-delimited L3 operand, in encoded bytes.
    Check(trace.messages.at(0x350de).words==std::vector<gameplay::RoomMessageWord>{{601,25,1,3,0x350e0,3}},
          "ROBO phone did not come from the selected card");
    trace.Question(source,1,0x350de,0xb431,0xcaf9);
    if(period==5) {
        trace.Expect(source,0x35105,51,topic);
        trace.Expect(source,0x3511c,39,topic);
        trace.Question(source,2,0x3511c,0xcb00,0xb08b);
    } else if(period==0) {
        trace.Expect(source,0x35160,51,topic);
        trace.Expect(source,0x35177,39,topic,locals);
        trace.Question(source,2,0x35177,0xb08b,0xcb0b);
    } else if(period==1) {
        trace.Expect(source,0x351bd,51,topic);
        trace.Expect(source,0x351dd,39,topic);
        trace.Question(source,2,0x351dd,0xcb0b,0xb08b);
    } else trace.Expect(source,0x3521e,58,topic);
}

template<class Initialize>
void Robo(const std::filesystem::path& dir,const Source& source,const recovered::PackageView& font,
          gameplay::RoomFallbackList roster,const Initialize& initialize) {
    Check(roster.Consume(273)==0x35023 && roster.Consume(239)==0x3a142,"ROBO F6 ranks changed");
    const auto minute=[](int hour) {
        return recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,20,hour,0}));
    };
    const auto card=PeerCard(dir,minute(0));
    constexpr int hours[]{4,8,12,17,20,1};
    unsigned direct=0,retries=0,answers=0;
    for(unsigned period=0;period<std::size(hours);++period) {
        const auto hour=hours[period];
        Check(gameplay::RoomPeriod(gameplay::RoomSolarSeason(11,20),hour,0)==period,"Wrong ROBO room period");
        const auto now=minute(hour);
        gameplay::RoomTalkState talk;
        gameplay::ColdRoomActor body;
        initialize(talk,body,period,hour);
        auto visitor=talk.vocabulary();
        Check(visitor.IntroduceVisitor(card.children[1].text,int(now))==601,"Wrong local visitor row");
        const auto flags=visitor.FieldInt(601,0);
        Check((flags&0x104)==0x104,"Missing local visitor flags");
        const auto run=[&](Card state,const char* name,const Answers& choices) {
            const bool linked=state==Card::linked;
            const auto key=[&](std::ostream& out) {
                out<<"VM situation actor 1 topic 35023 state "<<name<<" period "<<period
                   <<" answers "<<PathKey(choices);
            };
            try {
                RoboTrial(source,font,card,flags,state,talk,body,now,period,choices);
                key(std::cout);
                if(linked) {
                    const char* reply=choices.front()==2?"3524c":period==5?"35105":period==0?"35160":
                                      period==1?"351bd":"3521e";
                    std::cout<<" message "<<reply<<" attempts 1 outcome returned\n";
                    ++direct;
                } else {
                    std::cout<<" message 3a21e attempts 2 outcome retry\n";
                    ++retries;
                }
                answers+=unsigned(choices.size());
            } catch(const std::exception& e) {
                key(std::cerr);
                std::cerr<<" outcome failed "<<e.what()<<'\n';
                throw;
            }
        };
        if(period==2) {
            run(Card::received,"received",{});
            run(Card::relation_only,"fixture-relation-only",{});
            run(Card::no_phone,"fixture-no-phone",{});
            run(Card::no_relation,"fixture-no-relation",{});
        }
        run(Card::linked,"fixture-linked",{2});
        for(unsigned second:{1u,2u}) {
            if(period==5 || period<2) {
                for(unsigned third:{1u,2u}) run(Card::linked,"fixture-linked",{1,second,third});
            } else run(Card::linked,"fixture-linked",{1,second});
        }
    }
    Check(direct==24 && retries==4 && answers==54,"Incomplete ROBO situation coverage");
    std::cout<<"VM situations actor 1 trials "<<direct+retries<<" answers "<<answers<<" direct "<<direct
             <<" retries "<<retries<<" fixture 27 received 1 unsupported 0\n";
}

void SetPosture(gameplay::ColdRoomActor& body,unsigned now,unsigned command,unsigned target) {
    // KAERU.ASC 144 and 147 issue 8030(0,value) in opposite orders.
    Check(body.RequestConversationControl(command),"Missing KAERU posture control");
    bool started=false,transition=false;
    for(unsigned tick=0;tick<2000;++tick) {
        if(!body.Advance(now)) throw std::runtime_error(body.error());
        started|=body.started_activity()==command;
        transition|=body.source_field50()==2;
        if(started && transition && body.command_ready() && body.source_field50()==target) return;
    }
    throw std::runtime_error("KAERU posture control did not reach its target");
}

void KaeruTrial(const Source& source,const recovered::PackageView& font,
                gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
                const gameplay::RoomEventSelection& selection,unsigned now,unsigned posture,const Answers& choices) {
    Check(body.source_field50()==posture,"Wrong initial KAERU posture");
    talk.vocabulary().BeginConversation();
    Check(talk.BeginOrdinaryTopic(selection),"KAERU calendar topic unavailable");
    const auto trace=Play(talk,body,font,now,2,choices);
    Check((talk.progress_flags()&0x400)!=0,"Missing extended calendar result");
    const unsigned first=posture==1?121u:37u,second=posture==1?122u:97u;
    const Answers commands{48,71,31,29,48,26,52,46,47,55,first,second,23,51,43,41,39,24,51,25,87};
    Check(trace.commands.size()>=commands.size() &&
          std::equal(commands.begin(),commands.end(),trace.commands.begin()),"Wrong GAME23 command sequence");
    // A773(1), with the first random string, the nickname path at A89D
    // and the first seven-way response A8CC. Both branches use this string.
    Check(trace.draws.at(0)==5,"Missing KAERU phrase selector");
    const auto phrase=source.Text(0xa8cc,{"",source.Text(0xa793,{},0x8e),"Pokepi"},0x8e);
    const Strings locals{phrase,"Nana"};
    trace.Expect(source,0x58247,48,0,locals);
    trace.Expect(source,0x58254,48);
    trace.Question(source,0,0x58254,0xb9be,0xb899);
    trace.Expect(source,0x582a4,71,0,locals);
    trace.Expect(source,0x58310,48);
    trace.Question(source,1,0x58310,0xde37,0xdb01);
    trace.Expect(source,0x58350,26);
    trace.Question(source,2,0x58350,0xde46,0xde5b);
    trace.Expect(source,0x583fb,first);
    trace.Expect(source,0x58422,second,0,locals);
    trace.Expect(source,0x58434,23);
    trace.Expect(source,0x58462,41,0,locals);
    trace.Question(source,3,0x58462,0xde6c,0xcbc3);
    trace.Expect(source,0x58549,87,0,locals);
}

void Kaeru(const std::filesystem::path& dir,const Source& source,const recovered::PackageView& font,
           gameplay::RoomTalkState talk,gameplay::ColdRoomActor body) {
    gameplay::RoomActivityEvent events;
    std::string error;
    if(!events.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    const auto now=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,11,12,0}));
    talk.SetCalendarMinute(now);
    talk.SetRoomDay(23);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(541,1,"KAERU situation calendar");
    events.SetStayDay(23,24,0);
    Check(!events.SelectPenultimateTopic(rng).topic_pc,"KAERU ignored the required prior visit");

    // Model the completed visit at the selector boundary. CT key 201 has
    // twelve direct entries, but BI 60 only exposes the first eight. Play
    // each selected callback before the next request can expose row 38.
    constexpr unsigned rows[]{29,30,27,32,38};
    constexpr unsigned topics[]{0x573eb,0x575ee,0x570fd,0x577ef,0x5822b};
    constexpr unsigned messages[]{0x5741d,0x575f6,0x57105,0x57821};
    constexpr unsigned actions[]{41,51,42,51};
    gameplay::RoomEventSelection selection;
    Answers eligible{27,28,29,30,31,32,33,34};
    for(unsigned i=0;i<std::size(rows);++i) {
        events.SetStayDay(23,24,0x10|talk.progress_flags());
        selection=events.SelectPenultimateTopic(rng);
        Check(selection.selected_row==rows[i] && selection.topic_pc==topics[i] &&
              selection.eligible_rows==eligible && selection.progress_on_success==0x400,
              "Wrong KAERU calendar draw or visible rows");
        if(i==std::size(messages)) break;
        talk.vocabulary().BeginConversation();
        Check(talk.BeginOrdinaryTopic(selection),"KAERU warmup callback unavailable");
        const auto trace=Play(talk,body,font,now,2,{});
        trace.Expect(source,messages[i],actions[i]);
        Check((talk.progress_flags()&0x400)!=0,"KAERU warmup did not record success");
        const auto row=std::find(eligible.begin(),eligible.end(),rows[i]);
        Check(row!=eligible.end(),"KAERU selected a hidden row");
        eligible.erase(row);
        eligible.push_back(35+i);
        std::cout<<"VM situation warmup actor 4 row "<<rows[i]<<" topic "<<std::hex<<topics[i]
                 <<" message "<<messages[i]<<std::dec<<" action "<<actions[i]<<" outcome returned\n";
    }
    Check(body.source_field50()==1,"Expected a standing KAERU after calendar callbacks");
    unsigned direct=0,answers=0;
    for(unsigned posture:{3u,1u}) {
        SetPosture(body,now,posture==3?144u:147u,posture);
        for(unsigned mask=0;mask<16;++mask) {
            Answers choices;
            for(unsigned bit=4;bit;--bit) choices.push_back(1+((mask>>(bit-1))&1));
            const auto key=[&](std::ostream& out) {
                out<<"VM situation actor 4 topic 5822b row 38 posture "<<posture<<" answers "<<PathKey(choices);
            };
            try {
                KaeruTrial(source,font,talk,body,selection,now,posture,choices);
                key(std::cout);
                std::cout<<" first "<<(posture==1?121:37)<<" second "<<(posture==1?122:97)
                         <<" attempts 1 outcome returned\n";
                ++direct;
                answers+=unsigned(choices.size());
            } catch(const std::exception& e) {
                key(std::cerr);
                std::cerr<<" outcome failed "<<e.what()<<'\n';
                throw;
            }
        }
    }
    Check(direct==32 && answers==128,"Incomplete KAERU situation coverage");
    std::cout<<"VM situations actor 4 trials "<<direct<<" answers "<<answers<<" direct "<<direct
             <<" retries 0 warmups 4 prior-visit-fixture 1 unsupported 0\n";
}

template<class Initialize>
void Verify(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned species,
            const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
            const gameplay::RoomFallbackList& roster,const Initialize& initialize) {
    Check(species==1 || species==4,"Situation tests require ROBO or KAERU");
    const Source source(dir,species);
    if(species==1) Robo(dir,source,font,roster,initialize);
    else Kaeru(dir,source,font,base,actor);
}
} // namespace vm_situations
