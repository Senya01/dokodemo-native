#pragma once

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
