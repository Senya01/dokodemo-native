#pragma once

#include <array>

// Independent expectations for the five first-day outing scenes. The six
// markers are the first visible line of each alternating speaker block.
struct DeliveryCheck {
    unsigned scene, caller, entry, first_category, next_category, prompt;
    std::array<unsigned,6> panels;
    unsigned home;
    std::array<unsigned,2> first_eligible;
};
inline constexpr std::array<DeliveryCheck,5> deliveries{{
    {12,0x89b85,0x12c61,7,11,0x12038,{0x11f10,0x11f36,0x11f5c,0x11fe2,0x12055,0x1209e},0x11e85,{112,117}},
    {19,0x67dd2,0x136a7,3,5,0x12a3f,{0x1291f,0x12945,0x1296f,0x12a02,0x12a5b,0x12aa2},0x1287e,{160,157}},
    {3,0x63cfb,0x13281,1,2,0x12614,{0x124fd,0x12523,0x12546,0x125d4,0x12630,0x12678},0x12456,{50,49}},
    {16,0x67f0b,0x13ced,6,5,0x13068,{0x12f45,0x12f6b,0x12f91,0x13017,0x13086,0x130cd},0x12e9e,{133,132}},
    {11,0x67d04,0x137f4,7,11,0x12b7b,{0x12a66,0x12a8c,0x12ab4,0x12b39,0x12b9a,0x12be4},0x129d4,{109,108}}
}};

// The VM unit always requests the first eligible item. The room uses the
// live draw. A friend and a well-known person each qualify for several
// presents at the school. Check those groups independently of the VM.
inline bool EligibleDelivery(unsigned actor,unsigned answer,unsigned id) {
    if(actor!=2) return deliveries.at(actor).first_eligible.at(answer-1)==id;
    if(answer==1) return id==50 || id==52 || id==53 || id==57 || id==58 || id==60;
    return answer==2 && (id==49 || id==51 || id==54 || id==55 || id==59 || id==61);
}
