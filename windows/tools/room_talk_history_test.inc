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

void Verify(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,
            gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,const List& roster) {
    History history{roster,Entries(dir,actor,roster.CandidateCount())};
    history.CheckState(talk.fallback_list());
    for (auto source : {WordSource::standard,WordSource::taught,WordSource::player})
        ThirdAttempt(talk,body,font,actor,history,source);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(20261221+actor,1,"Ordinary history");
    unsigned conversations=0,answers=0,editors=0,retries=0,messages=0;
    const auto count=roster.CandidateCount();
    const unsigned backup=actor==0 ? 0x2626 : actor==1 ? 0x2627 : 0x263c;
    unsigned after_limit=0,delayed=0,post_delay=0;
    try {
        while (history.draws<count*2) {
            const auto start=history.draws;
            Check(actor>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
                  "Cannot open the next ordinary contact");
            unsigned last=0,previous=0,delay=0,reply=0;
            for (unsigned tick=0;!talk.finished();++tick) {
                if (!talk.error().empty()) throw std::runtime_error(talk.error());
                if (auto stop=talk.ordinary_frontier())
                    throw std::runtime_error("Unhandled conversation procedure "+std::to_string(*stop));
                Check(tick<20000,"Repeated conversation stopped advancing");
                if (auto bound=talk.random_requested()) {
                    if (talk_sweep::Observe(talk).kind==talk_sweep::Kind::roster)
                        history.Draw(talk,*bound);
                    else {
                        Check(*bound>0,"Empty secondary draw");
                        talk.SupplyRandom(rng.NextC3234()%*bound);
                    }
                }
                if (talk.word_entry_requested()) {
                    Check(!talk.visitor_phone_requested(),"Unexpected visitor editor");
                    talk.FinishWordEntry({},{});
                    ++editors;
                }
                unsigned buttons=0;
                if (talk.answer_interactive() && !previous) {
                    const auto choices=talk.answer_options().size();
                    Check(choices>0,"No options on a visible question");
                    const auto target=start<count ? 0 : choices-1;
                    buttons=talk.answer_cursor()==target ? 0x2000u : 0x40u;
                    if (buttons==0x2000) ++answers;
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
    Check(history.draws==conversations+retries && history.expired+100==history.draws &&
          answers && messages && history.restores,"Insufficient ordinary history evidence");
    std::cout<<"room_history actor="<<actor<<" entries="<<count<<" draws="<<history.draws
             <<" returns="<<conversations<<" retries="<<retries<<" messages="<<messages
             <<" answers="<<answers<<" editors="<<editors<<" expired="<<history.expired
             <<" restores="<<history.restores<<" cursor="<<history.draws%100
             <<" limit="<<after_limit<<" delayed="<<delayed<<" replies="<<post_delay<<std::endl;
}
} // namespace roster_history
