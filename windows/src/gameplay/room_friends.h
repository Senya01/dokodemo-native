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
    constexpr unsigned CardTransfer() const { return meeting-0xa7c; }
    constexpr int IncomingCard() const { return state+0x5d; }
    constexpr int CardActions() const { return state+0x1a8; }
    constexpr int GiftLabels() const { return state+0x99; }
    constexpr int GiftResult() const { return state+0xa2; }
    constexpr int GiftSelection() const { return state+0x1b1; }
    constexpr int GiftSignal() const { return state+0x1b2; }
    constexpr unsigned EventHandler() const { return dispatcher-0x38d; }
    constexpr unsigned GiftViewer() const { return meeting-0x91b; }
    constexpr unsigned GiftParticipants() const { return close_link+0x19; }
    constexpr unsigned GiftOffer() const { return meeting-0x82f; }
    constexpr unsigned GiftReceipt() const { return meeting-0x5af; }
    constexpr unsigned GiftReport() const { return meeting-0x13a9; }
    constexpr unsigned GiftFind() const { return cards+0x12f; }
    constexpr unsigned GiftVisits() const { return GiftFind()+0x47; }
    constexpr int GiftRoster() const { return state+3; }
    constexpr int GiftKey() const { return eligible+4; }
    constexpr unsigned GiftWait() const { return meeting-0x875; }
    constexpr unsigned GiftShow() const { return meeting-0x65f; }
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

// The prepared question is a separate table of 20 rows in each actor's
// vocabulary. Keep script positions separate from mutable array indices.
struct IntroductionRoute {
    unsigned entry, active_rows, matching_rows, subject, editor, timer;
    int questions, active_filter, mode, presets, friend_count;
    int deadline;
    unsigned visit, notebook;
    constexpr unsigned FollowUp() const { return entry-0x15e; }
    constexpr unsigned PlayerAwardReturn() const { return entry-0x20; }
    constexpr int RecentVisitor() const { return mode+14; }
    constexpr unsigned Choose() const { return notebook+0x16; }
    constexpr int Selection() const { return questions+0x7e5; }
    constexpr int Lessons() const { return friend_count+1; }
    constexpr unsigned EnterName() const { return entry+0x111; }
    constexpr unsigned PhoneEditor() const { return entry-0x1d50; }
    constexpr unsigned PhoneQuestion() const { return PhoneEditor()+0x82; }
    constexpr unsigned BirthdayQuestion() const { return PhoneQuestion()-0x1fa; }
    constexpr bool BirthdayDays(unsigned site,unsigned count) const {
        const unsigned picker=BirthdayQuestion()-0x415;
        return (site==picker+0x179 && count==30) || (site==picker+0x241 && count==29) ||
               (site==picker+0x309 && count==31);
    }
    constexpr unsigned Idle() const { return entry+0x40d; }
    constexpr unsigned Finish() const { return entry-0x11; }
    constexpr unsigned ClearDrafts() const { return active_rows-0x198; }
    constexpr int MatchFilter() const { return active_filter+8; }
    constexpr int ComparisonFilter() const { return active_filter+0x28; }
    constexpr unsigned ComparisonRows() const { return active_rows+0xa4; }
    constexpr int GuestFilter() const { return active_filter-0x22; }
    constexpr int PreferenceFilter() const { return active_filter+0x4e; }
    constexpr unsigned PreferenceRows() const { return active_rows+0x101; }
    constexpr unsigned GuestRows() const { return active_rows-0xc0; }
    constexpr unsigned OutgoingRows() const { return GuestRows()+0x5b; }
    constexpr int OutgoingFilter() const { return GuestFilter()+0xe; }
    constexpr int SkipFarewell() const { return mode+10; }
    constexpr bool Local(int index) const {
        return index==mode || index==mode+14 || index==friend_count || index==Lessons() || index==deadline;
    }
};
inline constexpr IntroductionRoute introductions[]{
    {0x10c9b,0xa718,0xa769,0xcf71,0xd017,0x89787,0x58df,0x2a3c,0x2869,0x2b0c,0x2d54,0xe2a9,0x89f86,0xafa5},
    {0x117ed,0xb1f6,0xb247,0xdac3,0xdb69,0x6769e,0x58e7,0x2b38,0x291d,0x2c04,0x2e4c,0xcb8e,0x67e9d,0xba87},
    {0x10be3,0xa654,0xa6a5,0xceb9,0xcf5f,0x635c7,0x58e8,0x27d2,0x257d,0x289e,0x2ae6,0x9e17,0x63dc6,0xaed8},
    {0x11a60,0xb34f,0xb3a0,0xdd36,0xdddc,0x677d7,0x58f8,0x2761,0x2463,0x282d,0x2a75,0x96ad,0x67fd6,0xbbd1},
    {0x11651,0xb020,0xb071,0xd927,0xd9cd,0x675d0,0x58e3,0x2947,0x24f9,0x2a13,0x2c5b,0x9acf,0x67dcf,0xb8ad},
};

// B009 filters the separate G3151 friend table into CT24DF with CT2B01.
unsigned CountIntroductionFriends(const RoomVocabulary& vocabulary);
}
