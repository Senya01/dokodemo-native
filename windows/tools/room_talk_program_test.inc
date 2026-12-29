// Include inside the local test namespace after Check. Both runners use
// the same program order, profile numbers and conditional outcome bits.
struct ObservedProgram {
    std::vector<unsigned short> sites;
    std::map<unsigned,std::uint64_t> switches;
};

void RecordProgram(ObservedProgram& program,const gameplay::RoomScriptVisits& visits) {
    auto& sites=program.sites;
    for(const auto& item:visits.program) {
        const auto pc=item.site, value=unsigned(item.opcode)+1;
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const bool conditional=item.opcode==0x11 || item.opcode==0x12;
        const bool call=item.opcode>=0x20 && item.opcode<=0x23;
        Check(conditional==(item.outcome==Outcome::fallthrough || item.outcome==Outcome::jump),
              "Conditional edge missing or recorded on the wrong instruction");
        Check(call==(item.outcome==Outcome::target_frame || item.outcome==Outcome::no_target_frame),
              "Call result missing or recorded on the wrong instruction");
        const auto outcome=item.outcome==Outcome::other ? 0u :
            item.outcome==Outcome::fallthrough || item.outcome==Outcome::target_frame ? 1u : 2u;
        Check((item.opcode==0x13)==bool(item.arm) && item.arm<=64,
              "Missing or misplaced switch result");
        if(item.arm) program.switches[pc]|=std::uint64_t{1}<<(item.arm-1);
        if(sites.size()<=pc) sites.resize(pc+1);
        auto& slot=sites[pc];
        Check(!slot || (slot&511)==value,"Different bytecodes at the same program position");
        slot|=static_cast<unsigned short>(value|(outcome<<9));
    }
}

namespace roster_sweep {
enum class Profile { initial, categories, pairs, traits, ratings, rated_traits,
                     roles, after_roles, mixed, after_mixed, pending, fifth, after_fifth, evening, after_evening, card,
                     words, after_words, first_words, calendar, alternate, conditions, catalog_first, catalog_seeded, catalog_resident,
                     guests, earned, series, familiar, periods, invite, sleep, lessons, reading, capacity, places, rumors, partner, ending, opening, answers, outing_gifts,
                     meetings, questions, visitors, visitor_lessons, second_choice, third_choice, backup,
                     retry_initial, retry_categories, retry_pairs, retry_traits, retry_ratings, retry_rated_traits, retry_roles,
                     form_sender, form_recipient, deferred_sender, deferred_recipient, arrival_gift, letter_visit, catalog_untrained, catalog_inputs,
                     visitor_phone, visitor_phone_revise, gift_first, gift_second, attention, directed };

void WriteCommands(const ObservedProgram& program,unsigned actor,Profile profile) {
    const auto& sites=program.sites;
    // The test wrapper consumes these lines over a pipe. Keep raw positions
    // out of the CTest log and publish only counts joined to the script index.
    std::string packed;
    constexpr char hex[]="0123456789abcdef";
    for(unsigned pc=0;pc<sites.size();++pc) {
        if(!sites[pc]) continue;
        // The private trace uses 22 bits for the byte position, two for
        // conditional edges or call outcomes and eight for the opcode.
        Check(pc<(1u<<22) && sites[pc]<2048,"Invalid dispatch trace position");
        const auto edges=unsigned(sites[pc])>>9;
        const auto item=(edges<<30)|(pc<<8)|((sites[pc]&511)-1);
        for(int shift=28;shift>=0;shift-=4) packed+=hex[(item>>shift)&15];
        if((item&255)==0x13) {
            // A switch can have more than 32 choices. Its following mask
            // refers to case order, even when two cases share a destination.
            const auto arms=program.switches.at(pc);
            for(int shift=60;shift>=0;shift-=4) packed+=hex[(arms>>shift)&15];
        }
    }
    std::cout<<"room_trace "<<actor<<' '<<static_cast<unsigned>(profile)<<' '<<packed<<'\n';
}

} // namespace roster_sweep
