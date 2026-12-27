// Include inside the local test namespace after Check. Both runners use
// the same program order, profile numbers and conditional outcome bits.
void RecordProgram(std::vector<unsigned short>& sites,const gameplay::RoomScriptVisits& visits) {
    for(const auto& item:visits.program) {
        const auto pc=item.site, value=unsigned(item.opcode)+1;
        const auto outcome=static_cast<unsigned>(item.outcome);
        Check((item.opcode==0x11 || item.opcode==0x12)==bool(outcome) && outcome<=2,
              "Conditional edge missing or recorded on the wrong instruction");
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
                     guests, earned, series, familiar, periods, invite, sleep, lessons, reading, capacity, places, rumors, partner };

void WriteCommands(const std::vector<unsigned short>& sites,unsigned actor,Profile profile) {
    // The test wrapper consumes these lines over a pipe. Keep raw positions
    // out of the CTest log and publish only counts joined to the script index.
    std::string packed;
    constexpr char hex[]="0123456789abcdef";
    for(unsigned pc=0;pc<sites.size();++pc) {
        if(!sites[pc]) continue;
        // The private trace uses 22 bits for the byte position, two for
        // the observed conditional edges and eight for the opcode.
        Check(pc<(1u<<22) && sites[pc]<2048,"Invalid dispatch trace position");
        const auto edges=unsigned(sites[pc])>>9;
        const auto item=(edges<<30)|(pc<<8)|((sites[pc]&511)-1);
        for(int shift=28;shift>=0;shift-=4) packed+=hex[(item>>shift)&15];
    }
    std::cout<<"room_trace "<<actor<<' '<<static_cast<unsigned>(profile)<<' '<<packed<<'\n';
}

} // namespace roster_sweep
