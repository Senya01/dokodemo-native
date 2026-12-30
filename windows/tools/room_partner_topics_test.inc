// Include after room_mail_forms_test.inc in room_friends_tests.cpp.
// Reuse the two local card controllers. The only simulated inputs here are
// the peer transport, actor readiness, controller buttons and random ranks.
namespace partner_topics {
using namespace gameplay;
using mail_forms::Side;

struct Script {
    unsigned entry, count, first, last;
};
constexpr Script scripts[]{
    {0x89a8a,48,0x7ad15,0x77dd1},
    {0x679a1,40,0x5a3c8,0x57fd0},
    {0x638ca,33,0x5dc1f,0x5b8f6},
    {0x67ada,31,0x635fa,0x61147},
    {0x678d3,30,0x617d2,0x5f980}
};

void History(const RoomTalkState& talk,unsigned first=0,unsigned second=0) {
    const auto& lists=talk.fallback_list();
    const auto saved=lists.PartnerSaveTable();
    const unsigned cursor=second?2:first?1:0;
    Check(saved.word==0xb0000000u && saved.children.size()==1,"Missing field 24 reference");
    const auto& ring=saved.children[0];
    Check(ring.word==(0x90000014u|(cursor<<14)) && ring.children.size()==20,
          "Wrong partner history cursor");
    for(unsigned i=0;i<20;++i) {
        const auto pc=i==0?first:i==1?second:0;
        Check(ring.children[i].word==(pc?(0x70000000u|pc):0),"Wrong partner history entry");
    }
    const auto ordinary=lists.SaveTable();
    const auto& other=ordinary.children.at(0);
    Check(other.word==0x90000064u && other.children.size()==100,"Partner changed the ordinary history cursor");
    for(const auto& item:other.children) Check(!item.word,"Partner changed the ordinary history");
}

RoomEventSelection Select(RoomActivityEvent& events,RoomTalkState& talk,unsigned actor,unsigned minute,
                          recovered::RngNativeOwner& rng) {
    events.FinishIntroduction(minute);
    events.SetStayDay(1,14,0);
    events.BindPartnerTopic([&talk] {return talk.PartnerTopic();});
    Check(talk.PartnerTopic()==scripts[actor].entry,"No partner recorded after meeting");
    const auto begin=[&] {talk.vocabulary().BeginConversation();};
    RoomEventSelection choice;
    if(actor==0) {
        choice=events.SelectConversation(11,19,minute,rng,
            [&] {return talk.vocabulary().FirstContactSpecial();},begin);
    } else {
        // The other four selectors live in PostProfile. Exercise their shared
        // partner lookup and the remainder of the source procedure here.
        begin();
        choice=events.SelectPartnerTopic();
    }
    Check(choice.topic_pc==scripts[actor].entry && !choice.queued && !choice.greeting &&
          !choice.boundary_pc && talk.BeginOrdinaryTopic(choice),"Wrong partner entry");
    return choice;
}

void Complete(RoomActivityEvent& events,const RoomTalkState& talk,unsigned actor,unsigned minute,
              recovered::RngNativeOwner& rng) {
    Check(talk.finished() && talk.ordinary_source_return() && !talk.ordinary_rejected() &&
          !events.SelectPartnerTopic().topic_pc && !talk.PartnerTopic(),"Partner contact did not return or clear");
    Check(!(actor?events.FinishExternalContact(minute,true,&rng):events.FinishConversation(minute,true,&rng)),
          "Partner cleanup ended at a frontier");
}

// Walk only choices that appeared on the current partner's card.
// A later question can disappear or change length after a different answer.
struct PartnerAnswers {
    struct Choice { unsigned resume, count, pick; };
    std::vector<Choice> path;
    unsigned depth=0;

    unsigned Next(unsigned resume,unsigned count) {
        if(depth==path.size()) path.push_back({resume,count,0});
        const auto choice=path.at(depth++);
        Check(choice.resume==resume && choice.count==count && choice.pick<count,"Partner question changed on replay");
        return choice.pick;
    }

    bool Advance() {
        Check(depth==path.size(),"A partner question disappeared on replay");
        depth=0;
        while(!path.empty()) {
            auto& tail=path.back();
            if(++tail.pick<tail.count) return true;
            path.pop_back();
        }
        return false;
    }
};

// A controlled test draw applies only to the named request. Every other
// draw still advances and uses the same RNG as the partner rank sweep.
struct CardDraw {
    unsigned resume=0, bound=0, pick=0;
};

// The report records only the controlled profile case and the script sites.
// No card names, dates of birth or phone numbers are written to the log.
struct CardReply {
    std::map<unsigned,std::string> lines;
    std::map<unsigned,std::vector<RoomMessageWord>> words;
    unsigned body=0;
    CardDraw draw;
    bool consumed=false;
    unsigned Roll(unsigned site,unsigned bound,unsigned natural) {
        if(!draw.resume || site!=draw.resume) return natural;
        Check(!consumed && bound==draw.bound && draw.pick<bound,"Invalid guest random request");
        consumed=true;
        return draw.pick;
    }
    bool Has(unsigned pc) const { return lines.count(pc)!=0; }
    unsigned Spelling(unsigned pc) const {
        const auto& line=words.at(pc);
        Check(line.size()==1 && line[0].field==1 && line[0].row>0,"Expected a single spelling");
        return unsigned(line[0].row);
    }
    void Show(const RoomTalkState& talk) {
        const auto at=talk.message_pc();
        if(Has(at)) return;
        auto& text=lines[at];
        text=talk.text();
        words[at]=talk.message_word_operands();
        for(const auto& word:words.at(at)) {
            if(word.field!=1) continue;
            Check(word.length && text.substr(word.offset,word.length)==talk.vocabulary().FieldText(word.row,1),
                  "Partner descriptor differs from the selected word");
        }
    }
};

unsigned Draw(RoomTalkState& talk,const Side& who,RoomActivityEvent& events,recovered::RngNativeOwner& rng,
              unsigned rank,unsigned previous=0,bool refuse=false,PartnerAnswers* answers=nullptr,
              CardReply* card=nullptr) {
    const auto script=scripts[who.actor];
    const unsigned count=script.count-unsigned(previous!=0);
    Check(talk.fallback_list().PartnerCandidateCount()==count,"Wrong partner candidate count");
    auto expected=talk.fallback_list();
    const unsigned target=expected.ConsumePartner(rank);
    if(!rank) Check(target==script.first,"Wrong first procedure in partner list");
    if(rank+1==script.count) Check(target==script.last,"Wrong final procedure in partner list");
    // Keep an identical dispatcher without a pending partner. Rejection
    // should rejoin that route without another roll for the partner.
    std::optional<RoomActivityEvent> regular;
    if(refuse && !who.actor) regular.emplace(events);
    const auto selection=Select(events,talk,who.actor,who.minute,rng);
    bool drew=false,visible=false,named=false;
    unsigned reply=0;
    bool scrolling=false,held=false;
    for(unsigned i=0;i<16000 && !talk.finished();++i) {
        if(auto bound=talk.random_requested()) {
            Check(*bound>0 && (drew || *bound==count),"Partner procedure lost the first draw");
            auto pick=drew?rng.NextC3234()%*bound:rank;
            if(drew && card) pick=card->Roll(talk_sweep::Observe(talk).resume,*bound,pick);
            talk.SupplyRandom(pick);
            if(!drew) {
                History(talk,previous?previous:target,previous?target:0);
                Check(talk.PartnerTopic()==script.entry,"Partner cleared before the body returned");
                drew=true;
            }
        }
        unsigned buttons=0;
        if(talk.answer_interactive()) {
            const auto& options=talk.answer_options();
            if(!scrolling) {
                Check(talk.answer_cursor()==0 && !options.empty(),"Unexpected initial partner cursor");
                for(const auto& option:options) Check(!option.empty(),"Missing partner choice");
                reply=answers ? answers->Next(talk_sweep::Observe(talk).resume,unsigned(options.size())) : 0;
                scrolling=true;
            }
            Check(talk.answer_cursor()<=reply,"Skipped the selected partner reply");
            if(!held) buttons=talk.answer_cursor()==reply?0x2000:0x40;
        }
        held=buttons!=0;
        talk.Step(buttons,true,true,&who.font,false,{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing partner procedure "+std::to_string(*pc));
        Check(!talk.meeting_request() && !talk.gift_requested() && !talk.inventory_requested() &&
              !talk.word_entry_requested() && !talk.choosing_visitor(),"Unexpected modal in partner body");
        if(buttons==0x2000) {
            Check(talk.answer_closing() && talk.last_answer()==int(reply+1),"Wrong partner answer");
            scrolling=false;
        }
        if(talk.visible() && talk.message_indirect_topic()==target && !talk.text().empty()) {
            visible=true;
            if(card) card->Show(talk);
            for(const auto& word:talk.message_word_operands()) {
                if(word.row!=601 || word.field!=13) continue;
                Check(talk.text().substr(word.offset,word.length)==talk.vocabulary().FieldText(601,13),
                      "Partner name differs from the accepted card");
                named=true;
            }
        }
    }
    Check(!scrolling && drew && talk.finished() && talk.fallback_list().PartnerCandidateCount()+1==count,
          "Missing partner return or exclusion");
    History(talk,previous?previous:target,previous?target:0);
    if(refuse) {
        Check(!visible && !named && talk.ordinary_rejected() && !talk.ordinary_source_return() &&
              talk.PartnerTopic()==script.entry,"Unavailable topic consumed the partner");
        if(regular) {
            regular->FinishIntroduction(who.minute);
            regular->SetStayDay(1,14,0);
            const auto has_word=[&] {return talk.vocabulary().FirstContactSpecial();};
            auto control_rng=rng;
            const auto control=regular->SelectConversation(11,19,who.minute,control_rng,has_word);
            const auto next=events.ResumeAfterRejectedTopic(*selection.topic_pc,rng,has_word);
            Check(next.topic_pc && next.topic_pc!=script.entry && !next.greeting && !next.queued &&
                  !next.boundary_pc && next.topic_pc==control.topic_pc && next.selected_row==control.selected_row &&
                  next.eligible_rows==control.eligible_rows && rng.Snapshot().seed==control_rng.Snapshot().seed,
                  "Rejected partner changed subsequent ordinary selection");
        }
    } else {
        Check(visible && (rank || named),"Missing source body or first partner name");
        Complete(events,talk,who.actor,who.minute,rng);
    }
    return target;
}

// One local exchange per profile. Replay every question from the completed
// exchange state, with no writes to the recipient's card or dictionary.
template<class Verify>
void PlayCardReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                     const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor,
                     mail_forms::ProfileFields fields,unsigned rank,unsigned expected,unsigned paths,
                     const char* group,unsigned variant,Verify verify,CardDraw draw={}) {
    auto guest=std::make_unique<Side>(media,font,(actor+1)%5,false,fields);
    auto player=std::make_unique<Side>(media,font,actor,true);
    mail_forms::Exchange(*guest,*player,1,{},true,false);
    guest->Finish(1);
    player->Finish(1);
    const auto& v=player->talk.vocabulary();
    const auto digits=[](int n){return (n/10)*16+n%10;};
    Check(v.FieldInt(601,9)==(fields.gender==2?6:9) && v.HasField(601,23) && v.HasField(601,24) &&
          v.FieldInt(601,23)==0x900000+256*digits(fields.month)+digits(fields.day) &&
          v.FieldInt(601,24)==fields.blood,"Exchanged card has the wrong profile fields");
    PartnerAnswers answers;
    unsigned path=0;
    do {
        auto copy=std::make_unique<RoomTalkState>(player->talk);
        auto events=start;
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,actor+1,"Partner conversation");
        const auto trace=talk_sweep::Track(*copy,true);
        CardReply reply;
        reply.draw=draw;
        reply.body=Draw(*copy,*player,events,rng,rank,0,false,&answers,&reply);
        Check(reply.body==expected && path<paths,"Wrong card topic or path count");
        Check(reply.consumed==bool(draw.resume),"Missing guest random request");
        const auto result=verify(reply,answers,*trace);
        RecordProgram(seen,*trace);
        std::cout<<"Card reply "<<group<<" actor "<<actor<<" rank "<<rank<<" case "<<variant
                 <<" path "<<++path<<" body "<<reply.body<<" result "<<result<<std::endl;
    } while(answers.Advance());
    Check(path==paths,"Lost a card answer path");
}

// 245B returns one of four labels. A card marked unknown is present,
// but matches none of the four string comparisons in the caller.
void BloodReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                  const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    if(actor<2) return;
    struct Case { unsigned rank,body,prefix,lines[4]; };
    // A, B, AB, O in player form order.
    constexpr Case cases[]{
        {0,0x5dc1f,0x5dc84,{0x5dce0,0x5dd36,0x5dd5c,0x5dd0c}},
        {27,0x616db,0x61748,{0x61796,0x617f8,0x61828,0x617c6}},
        {27,0x5fd68,0x5fdcc,{0x5fe3a,0x5fef4,0x5ff35,0x5fe92}}};
    const auto& entry=cases[actor-2];
    constexpr std::string_view labels[]{"\x82\x60","\x82\x61","\x82\x60\x82\x61","\x82\x6e","\x83\x73\x81\x5b"};
    for(int type=0;type<5;++type) {
        PlayCardReplies(media,font,start,seen,actor,{1,1,1,type},entry.rank,entry.body,actor==3?1:2,
            "blood",type,[&](const CardReply& reply,const PartnerAnswers&,const RoomScriptVisits&) {
                const auto& line=reply.lines.at(entry.prefix);
                // The VM keeps the 16h controls around the label. The fifth
                // profile produces the missing-value marker before the suffix.
                const auto label="\x16"+std::string(labels[type])+"\x16\x8c\x5e";
                Check(line.find(label)==0,"Guest blood group was not substituted in the line");
                unsigned match=0;
                for(int n=0;n<4;++n) {
                    Check(reply.Has(entry.lines[n])==(n==type),"Wrong guest blood group reaction");
                    if(reply.Has(entry.lines[n])) match=entry.lines[n];
                }
                return match;
            });
    }
}

// The recipient's game date is November 19. Test month and day separately
// and distinguish the robot's earlier, current and later branches.
void BirthdayReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                     const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    struct Topic { unsigned rank,body,today; };
    constexpr Topic topics[]{
        {39,0x78792,0x78883},{18,0x59132,0x59202},{1,0x5d9b3,0x5db6c},
        {29,0x612a1,0x61388},{28,0x5fb0d,0x5fcb6}};
    const auto& topic=topics[actor];
    constexpr mail_forms::ProfileFields profiles[]{
        {1,1,19,1},{1,11,18,1},{1,11,19,1},{1,11,20,1},{2,11,19,1},{2,11,20,1}};
    unsigned variant=0;
    for(const auto fields:profiles) {
        if(actor!=1 && fields.gender==2) break;
        PlayCardReplies(media,font,start,seen,actor,fields,topic.rank,topic.body,2,
            "birthday",variant++,[&](const CardReply& reply,const PartnerAnswers&,const RoomScriptVisits&) {
                const bool month=fields.month==11;
                const bool today=month && fields.day==19;
                Check(reply.Has(topic.today)==today,"Wrong birthday greeting");
                if(actor!=1) return today?topic.today:0u;
                const bool past=month && fields.day<19, future=month && fields.day>19;
                const bool remaining=today || future;
                Check(reply.Has(0x5922c)==future && reply.Has(0x591e8)==remaining &&
                      reply.Has(0x592f7)==past && reply.Has(0x5930c)==past && reply.Has(0x5933d)==past,
                      "Robot compared the card date incorrectly");
                const bool same=fields.gender==2;
                Check(reply.Has(0x59273)==(remaining && same) && reply.Has(0x592a9)==(remaining && !same),
                      "Robot used the wrong birthday follow-up");
                return past?0x5930cu:future?0x5922cu:today?topic.today:0u;
            });
    }
}

// Inu scores the pair by adding 20 to a draw with bound 80. The decimal
// value printed at 61595 and the following two lines must agree.
void ScoreReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                  const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    if(actor!=3) return;
    constexpr unsigned reactions[][2]{{0x615b7,0x615dd},{0x6160f,0x61631},{0x6165a,0x61676}};
    for(unsigned score:{20,29,30,59,60,99}) {
        PlayCardReplies(media,font,start,seen,actor,{1,1,1,1},28,0x6141b,1,
            "score",score,[&](const CardReply& reply,const PartnerAnswers&,const RoomScriptVisits&) {
                Check(reply.lines.at(0x61595).find("\x16"+std::to_string(score)+"\x16\x93\x5f")==0,
                      "Guest compatibility score changed in the message");
                const unsigned band=score<30?0:score<60?1:2;
                for(unsigned n=0;n<3;++n) for(auto site:reactions[n])
                    Check(reply.Has(site)==(n==band),"Wrong reaction to the compatibility score");
                return reactions[band][0];
            },{0x6154a,80,score-20});
    }
}

// Relative gender uses bit 2 of field 9. The low two bits separately
// control the 618BF branch and the text substituted by Kaeru.
void GenderReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                   const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    struct Topic { unsigned actor,rank,body,first,second; };
    constexpr Topic topics[]{
        {1,0,0x5a3c8,0x5a4e8,0x5a4c4},{1,1,0x5a273,0x5a397,0x5a364},
        {3,26,0x61852,0x618c3,0x618d6},
        {4,3,0x615a0,0x6161b,0},{4,9,0x60ed0,0x61006,0},{4,11,0x60d02,0x60da7,0},
        {4,15,0x609cd,0x60a44,0},{4,25,0x60010,0x600cb,0}};
    for(const auto& topic:topics) if(topic.actor==actor) {
        for(int gender:{1,2}) {
            PlayCardReplies(media,font,start,seen,actor,{gender,1,1,1},topic.rank,topic.body,actor==1?2:1,
                "gender",gender,[&](const CardReply& reply,const PartnerAnswers&,const RoomScriptVisits&) {
                    if(actor!=4) {
                        Check(reply.Has(topic.first)==(gender==1) && reply.Has(topic.second)==(gender==2),
                              "Guest card selected the wrong gender branch");
                        return gender==1?topic.first:topic.second;
                    }
                    const auto& text=reply.lines.at(topic.first);
                    // At 600CB the label follows another substitution and
                    // ends at a closing quotation mark, without a trailing 16h.
                    const auto label=std::string(gender==1?"\x16\x92\x6a":"\x16\x8f\x97")+
                                     (topic.rank==25?"\x81\x76":"\x16");
                    Check(text.find(label)!=std::string::npos,"Wrong guest gender label");
                    return topic.first;
                });
        }
    }
}

void GuestSwitch(const RoomScriptVisits& trace,unsigned pc,unsigned arm) {
    unsigned hits=0;
    for(const auto& item:trace.program) if(item.site==pc) {
        Check(item.opcode==0x13 && item.arm==arm,"Guest switch chose the wrong arm");
        ++hits;
    }
    Check(hits==1,"Missing or repeated guest switch");
}

void GuestDescriptions(const std::filesystem::path& media,const recovered::PackageView& font,
                       const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    if(actor) return;
    // The guest filter and the three descriptor filters are separate
    // calls to 128C. The second question selects the closing reaction.
    constexpr unsigned calls[]{0x78350,0x78397,0x783dc};
    constexpr unsigned messages[]{0x78357,0x7839e,0x783e3};
    constexpr unsigned words[]{64,152,91};
    for(int gender:{1,2}) for(unsigned draw=0;draw<3;++draw) {
        PlayCardReplies(media,font,start,seen,actor,{gender,1,1,1},43,0x7827a,4,
            "description",3*(gender-1)+draw,
            [&](const CardReply& reply,const PartnerAnswers& answers,const RoomScriptVisits& trace) {
                Check(answers.path.size()==2 && answers.path[0].resume==0x78313 &&
                      answers.path[1].resume==0x78437 && answers.path[0].count==2 && answers.path[1].count==2 &&
                      reply.Has(0x782d9) && reply.Has(0x78319) && reply.Has(0x78420),
                      "Missing guest description question");
                GuestSwitch(trace,0x78338,draw+1);
                const auto called=[&](unsigned pc) {
                    unsigned count=0;
                    for(const auto& item:trace.program) if(item.site==pc) {
                        Check(item.opcode==0x20 && item.outcome==RoomScriptVisits::Outcome::target_frame,
                              "Guest descriptor lookup was not entered");
                        ++count;
                    }
                    return count;
                };
                Check(called(0x782b3)==unsigned(gender==2) && called(0x782cc)==unsigned(gender==1),
                      "Guest description ignored the card");
                for(unsigned n=0;n<3;++n)
                    Check(called(calls[n])==unsigned(n==draw) && reply.Has(messages[n])==(n==draw),
                          "Mismatched guest description");
                const unsigned spelling=reply.Spelling(messages[draw]);
                const bool knew=answers.path.back().pick==0;
                Check(spelling==words[draw] && reply.Has(0x78449)==knew && reply.Has(0x78460)!=knew,
                      "Wrong word or closing line in guest description");
                return spelling;
            },{0x78337,3,draw});
    }
}

// An appraisal has a follow-up question. A plan for meeting again has
// no question. Check the actual line after the chosen local is expanded.
// Rank 23 compares the companion on the visitor's card with Robo.
// Keep the two player identities distinct even with the same companion.
void RoboPartnerKind(const std::filesystem::path& media,const recovered::PackageView& font,
                     const RoomActivityEvent& start,ObservedProgram& seen) {
    for(unsigned species:{2u,1u}) {
        auto guest=std::make_unique<Side>(media,font,species,false);
        auto host=std::make_unique<Side>(media,font,1,true);
        guest->id=0x08002001u; // Local transport ID, independent of companion.
        mail_forms::Exchange(*guest,*host,1,{},true,false);
        guest->Finish(1);
        host->Finish(1);
        auto& talk=host->talk;
        Check(guest->id!=host->id && talk.vocabulary().FieldInt(601,22)==int(species),
              "Missing guest companion on the received card");

        auto events=start;
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,2,"Partner conversation");
        PartnerAnswers answers;
        CardReply reply;
        const auto trace=talk_sweep::Track(talk,true);
        const auto body=Draw(talk,*host,events,rng,23,0,false,&answers,&reply);
        const bool same=species==1;
        Check(body==0x58cce && answers.path.empty() && reply.Has(0x58d22) &&
              reply.Has(0x58d6a)==same && reply.Has(0x58da3)==!same,
              "Robo used the wrong partner reply");
        GuestSwitch(*trace,0x28b4,species+1);
        using Outcome=RoomScriptVisits::Outcome;
        unsigned checks=0;
        for(std::size_t i=0;i<trace->program.size();++i) {
            const auto& op=trace->program[i];
            if(op.site!=0x58d60) continue;
            Check(op.opcode==0x11 && op.outcome==(same?Outcome::fallthrough:Outcome::jump) &&
                  i+1<trace->program.size() && trace->program[i+1].site==(same?0x58d64u:0x58d9du),
                  "Wrong Robo companion comparison");
            ++checks;
        }
        Check(checks==1,"Missing or repeated Robo companion comparison");
        RecordProgram(seen,*trace);
    }
}

void RobotReplies(const std::filesystem::path& media,const recovered::PackageView& font,
                  const RoomActivityEvent& start,ObservedProgram& seen,unsigned actor) {
    if(actor!=1) return;
    struct Topic { unsigned rank,body,pick,count,message; };
    constexpr Topic topics[]{
        {36,0x582e1,0x58342,3,0x583d7},{37,0x581f0,0x5823f,4,0x582bd}};
    constexpr std::string_view phrases[][4]{
        {"\x82\xa2\x82\xa2\x90\x6c","\x83\x5f\x83\x81","\x82\xc1\x82\xdb\x82\xa2",{}},
        {"\x89\xef\x82\xa6","\x97\x56\x82\xd1","\x89\xef\x82\xa2","\x88\xea\x8f\x8f"}};
    for(const auto& topic:topics) for(unsigned draw=0;draw<topic.count;++draw) {
        const bool plan=topic.rank==37;
        PlayCardReplies(media,font,start,seen,actor,{1,1,1,1},topic.rank,topic.body,plan?1:2,
            "robot",draw,[&](const CardReply& reply,const PartnerAnswers& answers,const RoomScriptVisits& trace) {
                GuestSwitch(trace,topic.pick+1,draw+1);
                const auto& line=reply.lines.at(topic.message);
                const auto& words=reply.words.at(topic.message);
                Check(!words.empty() && words[0].row==601 && words[0].field==13,
                      "Robot omitted the guest name");
                Check(answers.path.size()==unsigned(!plan) &&
                      (plan || (answers.path[0].resume==0x9750 && answers.path[0].count==2)),
                      "Unexpected question after the robot's remark");
                Check(!plan || (words.size()>=2 && words[1].row==601 && words[1].field==21),
                      "Robot omitted the other companion");
                Check(line.find(phrases[plan][draw])!=std::string::npos,"Wrong robot guest remark");
                return topic.message;
            },{topic.pick,topic.count,draw});
    }
}

// Branch from the real phone prompt before the separate refusal run.
// The keypad owner returns an empty string on cancellation. No number
// may be substituted from either profile.
void EmptyPhone(Side& host,const KscSaveValue& peer,const std::string& question,
                const RoomVocabulary& recipient) {
    for(unsigned i=0;i<8000 && !host.talk.answer_interactive() && !host.talk.finished();++i) host.Tick();
    Check(host.talk.answer_interactive() && host.talk.answer_options().size()==3,"Missing phone prompt");
    auto copy=std::make_unique<RoomTalkState>(host.talk);
    // The cancelled keypad belongs to an independent continuation.
    talk_sweep::Track(*copy,false);
    auto rng=host.rng;
    bool opened=false;
    for(unsigned i=0;i<12000 && !copy->finished();++i) {
        if(auto bound=copy->random_requested()) {
            Check(*bound>0,"Empty deferred phone draw");
            copy->SupplyRandom(rng.NextC3234()%*bound);
        }
        Check(!i || !copy->answer_interactive(),"Extra question after blank phone entry");
        copy->Step(i?0:0x2000,true,true,&host.font,false,{},&rng);
        if(!copy->error().empty()) throw std::runtime_error(copy->error());
        Check(!copy->ordinary_frontier(),"Missing deferred phone procedure");
        if(copy->word_entry_requested()) {
            Check(!opened && copy->visitor_phone_requested() && copy->last_answer()==1,
                  "Wrong keyboard for a deferred phone question");
            opened=true;
            copy->FinishWordEntry({},{});
        }
    }
    Check(opened && copy->finished() && copy->ordinary_source_return() && !copy->PartnerTopic(),
          "Cancelled phone entry did not complete");
    History(*copy);
    const auto sent=copy->vocabulary().OfferCardQuestion(peer,rng);
    Check(sent.children.at(0).word==0x20200813u && sent.children.at(3).text==question &&
          sent.children.at(4).word==0x50000000u && sent.children.at(4).text.empty(),
          "Cancelled phone entry did not preserve the empty reply");

    // Exercise the same packed note as the native exchange. An in-memory
    // handoff alone leaves tag 5 intact and misses the receive conversion.
    const auto packet=EncodeKscSaveGraph(VisitingCardNote{sent,{}}.Record());
    std::size_t used=0;
    const auto note=VisitingCardNote::Read(DecodeKscSaveGraph(packet.data(),packet.size(),used));
    Check(used==packet.size() && note.question.children.at(4).word==0x60000000u &&
          note.question.children.at(4).text.empty(),"Packed reply lost its empty string");
    auto inbox=std::make_unique<RoomVocabulary>(recipient);
    inbox->SetCalendarMinute(14140093);
    const auto row=inbox->ReceiveFriendCard(copy->vocabulary().OfferFriendCard(false,host.id));
    inbox->ReceiveCardQuestion(row,note.question);
    Check(row==601 && !inbox->HasField(row,25) && inbox->QuestionField(0,0)==0x20200814u &&
          inbox->QuestionText(0,3)==question && inbox->QuestionField(0,4)==0x50000000u &&
          inbox->QuestionText(0,4).empty(),"Received phone refusal lost its live string type");
}

// The sender still knows us after we remove their card. Their next request
// consequently reaches the first-visit interview, which does not answer it.
// DF94 must take this row before mode 3 on the next ordinary contact.
void Deferred(const std::filesystem::path& media,const recovered::PackageView& font,unsigned actor,
              const RoomActivityEvent& start,const mail_forms::Form& form,
              ObservedProgram& requests,ObservedProgram& replies) {
    using namespace mail_forms;
    const auto peer=std::make_unique<Side>(media,font,(actor+1)%5,false);
    const auto host=std::make_unique<Side>(media,font,actor,true);
    Exchange(*peer,*host,1,{},false,false);
    peer->Finish(1);
    host->Finish(1);
    auto& talk=host->talk;
    Check(talk.PartnerTopic()==scripts[actor].entry && talk.ForgetFriend(1) &&
          !talk.PartnerTopic() && !talk.vocabulary().HasField(601,1),"Forgotten card still selected");
    host->returns=0; // Test counter for this card's visits, now starting again.
    const auto sent_trace=peer->talk.TraceProgram();
    const auto received_trace=host->talk.TraceProgram();
    RoomFriendNotebook book;
    std::string error;
    if(!book.Load(media.parent_path()/"notebook",error)) throw std::runtime_error(error);
    const auto question=peer->Prepare(book,form,14140086);
    const Note request{0x20200002u|form.Flag(),{},{},0};
    peer->Open(14140088);
    host->Open(14140089);
    const auto their_card=peer->talk.vocabulary().OfferFriendCard(false,peer->id);
    const auto our_card=talk.vocabulary().OfferFriendCard(false,host->id);
    const auto outgoing=peer->Offer(our_card,request);
    const auto empty=host->Offer(their_card,{});
    peer->Receive(our_card,empty,request.Sent(),2,false,false);
    host->Receive(their_card,outgoing,request.Received(),1,false,false);
    peer->Finish(2);
    host->Finish(1);
    peer->Queue();
    host->Queue(request.Received());

    auto events=start;
    host->messages.clear();
    Select(events,talk,actor,host->minute,host->rng);
    for(unsigned i=0;i<512 && !talk.random_requested() && !talk.finished();++i) host->Tick();
    Check(talk.random_requested()==1,"Partner did not search the pending row first");
    Note answer;
    if(form.menu==3) {
        // EFCD asks separately from phone disclosure on the card. Decline
        // without entering a number and check ECF8 returns a textual answer.
        host->Ask(2,1);
        EmptyPhone(*host,their_card,question,peer->talk.vocabulary());
        answer.flags=0x20200812u;
        answer.subject=question;
        answer.reply=host->Ask(3,2);
    } else answer=host->Answer(form,question);
    for(unsigned i=0;i<12000 && !talk.finished();++i) {
        Check(!talk.answer_interactive() && !talk.meeting_request(),"Extra deferred question");
        host->Tick();
    }
    Complete(events,talk,actor,host->minute,host->rng);
    History(talk);
    if(form.menu==3) host->Queue(answer);
    else host->CheckAnswer(form,question,answer);
    Check(!talk.vocabulary().HasField(601,25),"Deferred request changed the sender's phone");

    // Return the reply with the next card. The two visit counts remain
    // different. 8B9BD tests 0x800 before the general DB78 report.
    host->Open(14140092);
    peer->Open(14140093);
    const auto reply_card=talk.vocabulary().OfferFriendCard(false,host->id);
    const auto receiver=peer->talk.vocabulary().OfferFriendCard(false,peer->id);
    const auto sent=host->Offer(receiver,answer);
    const auto none=peer->Offer(reply_card,{});
    host->Receive(receiver,none,answer.Sent(),2,false,false);
    peer->Receive(reply_card,sent,answer.Received(),3,false,false);
    host->Finish(2);
    host->Queue();
    peer->Ask(2,1);
    peer->Finish(3);
    if(form.menu==3) {
        Note acknowledgment=answer;
        acknowledgment.flags=0x20600012u;
        peer->Queue(acknowledgment);
        peer->Open(14140096);
        host->Open(14140097);
        const auto ack_card=peer->talk.vocabulary().OfferFriendCard(false,peer->id);
        const auto destination=talk.vocabulary().OfferFriendCard(false,host->id);
        const auto ack=peer->Offer(destination,acknowledgment);
        const auto blank=host->Offer(ack_card,{});
        peer->Receive(destination,blank,acknowledgment.Sent(),4,false,false);
        host->Receive(ack_card,ack,acknowledgment.Received(),3,false,false);
        peer->Finish(4);
        host->Finish(3);
        peer->Queue();
        host->Queue();
        constexpr unsigned reports[]{0xb99b,0xc4d7,0xb8df,0xc62b,0xc2e9};
        Check(host->messages.at(reports[actor]).find(talk.vocabulary().DisplayName(601))!=std::string::npos,
              "Missing deferred phone acknowledgment");
    } else peer->CheckReport(form,answer);
    Check(!peer->talk.vocabulary().HasField(601,25),"Unshared phone appeared in the recipient's card");
    // Stop at the completed exchange. The separate birthday probe below
    // exercises the partner pool and can legitimately decline its topic.
    RecordProgram(requests,*sent_trace);
    RecordProgram(replies,*received_trace);
    if(form.menu==2 && form.choice==2) {
        // The report itself clears field 23. Only NEKO guards the date
        // before calling the month/day decoders on the next contact.
        constexpr unsigned birthday_rank[]{39,0,1,29,28};
        RoomActivityEvent next;
        if(!next.Load(media,0x0101,error,RoomTopicTable::Actor(peer->actor))) throw std::runtime_error(error);
        next.StartActorScript(14140080);
        Check(!peer->talk.vocabulary().HasField(601,23),"Declined birthday still present");
        Draw(peer->talk,*peer,next,peer->rng,birthday_rank[peer->actor],0,peer->actor==0);
    }
}

} // namespace partner_topics

void CheckPartnerTopics(const std::filesystem::path& media,const recovered::PackageView& font,unsigned actor) {
    using namespace partner_topics;
    Check(actor<5,"Unknown partner topic actor");
    const auto script=scripts[actor];
    RoomActivityEvent start;
    std::string error;
    if(!start.Load(media,0x0101,error,RoomTopicTable::Actor(actor))) throw std::runtime_error(error);
    start.StartActorScript(14140080);
    const auto peer=std::make_unique<Side>(media,font,(actor+1)%5,false);
    const auto host=std::make_unique<Side>(media,font,actor,true);
    Check(!host->talk.PartnerTopic(),"Partner selected before any meeting");
    History(host->talk);
    mail_forms::Exchange(*peer,*host,1,{},true,false);
    peer->Finish(1);
    host->Finish(1);
    Check(host->talk.vocabulary().HasField(601,25),"Missing disclosed test phone");
    std::map<unsigned,unsigned> visited;
    ObservedProgram seen;
    const auto run=[&](unsigned rank,bool refuse,PartnerAnswers* answers=nullptr) {
        try {
            // Each rank starts at the same actual post-interview state.
            auto copy=std::make_unique<RoomTalkState>(host->talk);
            auto events=start;
            recovered::RngNativeOwner rng;
            rng.ApplyInitializerTimeT32(168,actor+1,"Partner conversation");
            const auto trace=talk_sweep::Track(*copy,true);
            const bool first=answers && answers->path.empty();
            const auto body=Draw(*copy,*host,events,rng,rank,0,refuse,answers);
            if(!refuse) {
                const auto [it,inserted]=visited.emplace(body,rank);
                Check(it->second==rank && inserted==first,
                      "Partner selection changed on replay");
                RecordProgram(seen,*trace);
                std::cout<<"Partner path actor "<<actor<<" rank "<<rank<<" body "<<body<<" choices";
                for(const auto& choice:answers->path)
                    std::cout<<" "<<choice.resume<<"/"<<choice.count<<"/"<<choice.pick;
                std::cout<<" done"<<std::endl;
            } else {
                Check(visited.at(body)==rank,"A missing phone changed the draw order");
                const auto ring=copy->fallback_list().PartnerSaveTable();
                auto restored=host->talk.fallback_list();
                restored.RestorePartnerSaveTable(ring);
                Check(restored.PartnerCandidateCount()==script.count-1 && restored.ConsumePartner(0)==script.first,
                      "Field 24 failed to restore partner exclusions");
                auto again=start;
                Draw(*copy,*host,again,rng,0,body);
            }
        } catch(const std::exception& e) {
            throw std::runtime_error("Partner actor "+std::to_string(actor)+" rank "+std::to_string(rank)+
                                     " refusal "+std::to_string(refuse)+" "+e.what());
        }
    };
    unsigned paths=0,questions=0,alternate=0,max_depth=0;
    for(unsigned rank=0;rank<script.count;++rank) {
        PartnerAnswers answers;
        do {
            run(rank,false,&answers);
            ++paths;
            questions+=answers.depth;
            max_depth=std::max(max_depth,answers.depth);
            for(const auto choice:answers.path) alternate+=choice.pick!=0;
        } while(answers.Advance());
    }
    std::cout<<"Partner replies actor "<<actor<<" paths "<<paths<<" questions "<<questions
             <<" alternate "<<alternate<<" depth "<<max_depth<<std::endl;
    Check(visited.size()==script.count,"Incomplete partner coverage");
    mail_forms::Exchange(*peer,*host,2,{},false,false);
    peer->Finish(2);
    host->Finish(2);
    Check(!host->talk.vocabulary().HasField(601,25),"Previous disclosure persisted");
    unsigned rejected=0;
    for(unsigned rank=0;rank<script.count;++rank) {
        if((actor==0 && rank>=44) || (actor==2 && rank==2) ||
           (actor==3 && rank==30) || (actor==4 && rank==29)) {
            run(rank,true);
            ++rejected;
        }
    }
    History(host->talk);
    ObservedProgram requests,replies;
    constexpr mail_forms::Form forms[]{{2,1,false},{2,2,false},{3,2,false},{4,1,false}};
    for(const auto& form:forms) {
        try {
            Deferred(media,font,actor,start,form,requests,replies);
        } catch(const std::exception& e) {
            throw std::runtime_error("Deferred partner actor "+std::to_string(actor)+
                                     " form "+std::to_string(form.menu)+" reply "+std::to_string(form.choice)+" "+e.what());
        }
    }
    BloodReplies(media,font,start,seen,actor);
    BirthdayReplies(media,font,start,seen,actor);
    ScoreReplies(media,font,start,seen,actor);
    GenderReplies(media,font,start,seen,actor);
    GuestDescriptions(media,font,start,seen,actor);
    RobotReplies(media,font,start,seen,actor);
    if(actor==1) RoboPartnerKind(media,font,start,seen);
    roster_sweep::WriteCommands(seen,actor,roster_sweep::Profile::partner);
    roster_sweep::WriteCommands(requests,peer->actor,roster_sweep::Profile::deferred_sender);
    roster_sweep::WriteCommands(replies,host->actor,roster_sweep::Profile::deferred_recipient);
    std::cout<<"partner-topics actor="<<actor<<" accepted="<<visited.size()<<" rejected="<<rejected
             <<" retained="<<rejected<<" deferred=4 reports=4 forgotten=4 birthday-peer="<<(actor+1)%5<<"\n";
}
