#pragma once

namespace dokodemo::gameplay {
class RoomVocabulary;

// The five KSCs share the same controller and protected-handler offsets.
// Function identities and data cells belong to the current script.
struct FriendsRoute {
    unsigned dispatcher, cards, meeting, resume, contact;
    unsigned forget_request, close_link, count_cards;
    int labels, state, eligible, inventory, book, matches, card_filter, dictionary;

    constexpr unsigned Exchange(unsigned argument) const {
        return cards+(argument==8 ? 0x4e : argument==9 ? 0x25 : 0);
    }
    constexpr int Items() const { return labels+4; }
    constexpr int Waiting() const { return labels+12; }
    constexpr int Pending() const { return labels+13; }
    constexpr int Roster() const { return labels+15; }
};
inline constexpr FriendsRoute friends_routes[] {
    {0x8ddb5,0x8b0bd,0x8d028,0x8d932,0x899f9,0x8bff6,0x8bf9b,0xb009,
     0x9a26,0x98c3,0xe25e,0x4fad,0x3151,0x24df,0x2b01,0x3dd2},
    {0x6bc76,0x68f7e,0x6aeed,0x6b7f3,0x67910,0x69ebb,0x69e60,0xbaeb,
     0x958f,0x942c,0xcb43,0x4fb5,0x3151,0x2596,0x2bfd,0x3dd2},
    {0x67b59,0x64e63,0x66dce,0x676d6,0x63839,0x65d9c,0x65d41,0xaf3c,
     0x9824,0x96c1,0x9dcc,0x4fb6,0x3152,0x21e4,0x2897,0x3dd3},
    {0x6bd2e,0x69034,0x6afa5,0x6b8ab,0x67a49,0x69f73,0x69f18,0xbc35,
     0x98b1,0x974e,0x9662,0x4fc6,0x3152,0x20c2,0x2826,0x3dd3},
    {0x6bb41,0x68e47,0x6adb6,0x6b6be,0x67842,0x69d84,0x69d29,0xb911,
     0x9675,0x9512,0x9a84,0x4fb1,0x3155,0x2160,0x2a0c,0x3dd6}
};

// B009 filters the separate G3151 friend table into CT24DF with CT2B01.
unsigned CountIntroductionFriends(const RoomVocabulary& vocabulary);
}
