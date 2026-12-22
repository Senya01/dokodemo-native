#pragma once

#include <utility>
#include <vector>

// The two arrival calls and the return greeting use distinct message sites
// in each companion's script. Three descriptors use a phrase instead of a
// fixed description. This expectation is independent of the packed flags.
struct ArrivalLines {
    unsigned home, title, description, phrase;
};
constexpr ArrivalLines arrival_sites[]{
    {0x11d64,0x11d7e,0x11da7,0x11dcd}, {0x1275b,0x12779,0x127a3,0x127c8},
    {0x12337,0x12356,0x12381,0x123a5}, {0x12d6e,0x12d89,0x12db4,0x12dd8},
    {0x128aa,0x128c6,0x128ef,0x12915}
};

inline bool UsesArrivalPhrase(unsigned destination) {
    return destination==2 || destination==20 || destination==51;
}

// Independent expectations for the invitation table. The component and
// the full room share this roster without consulting the game selector.
namespace invitation_cases {
    constexpr unsigned initial[]={12,19,3,16,11};
    constexpr unsigned places[][14]={
        {1,2,3,4,5,6,7,8,9,10,11,13,17,18},
        {1,2,3,4,6,7,8,9,10,11,12,14,15,16},
        {1,2,4,5,6,7,8,9,10,11,12,13,14,16},
        {1,2,3,4,5,6,7,8,9,10,11,12,14,17},
        {1,2,3,4,6,7,8,9,10,12,13,15,18,19}
    };
    constexpr unsigned first[]={0,1,7,13,20,26,32,38,44,51,57,63,69,75,82,88,94,100,106,112};
    constexpr unsigned open[]={63,15,55,55,63,15,63,48,63,63,15,63,63,15,15,15,63,63,7,63};

    inline std::vector<std::pair<unsigned,unsigned>> Pool(unsigned species,unsigned period) {
        std::vector<std::pair<unsigned,unsigned>> pool;
        for(auto kind:places[species]) if(open[kind]&(1u<<period)) {
            pool.emplace_back(first[kind],kind);
            pool.emplace_back(first[kind]+1,kind);
        }
        return pool;
    }

    // Count only non-default invitation entries. Kinds 4 and 13 have a
    // sixth entry, regardless of the following fallback or table boundary.
    inline std::vector<unsigned> Familiar(unsigned actor,unsigned period) {
        std::vector<unsigned> result;
        for(unsigned kind=1;kind<20;++kind) {
            if(!(open[kind]&(1u<<period))) continue;
            bool known=kind==initial[actor];
            for(unsigned place:places[actor]) if(place==kind) known=true;
            if(!known) continue;
            const unsigned count=(kind==4 || kind==13)?6:5;
            for(unsigned j=0;j<count;++j) result.push_back(first[kind]+j);
        }
        return result;
    }
}
