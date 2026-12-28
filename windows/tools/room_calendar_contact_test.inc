// The menu dates in these tests belong to separate room fixtures. The
// twelve month numbers map to the game's four season table entries.
namespace calendar_contact {
void Toro(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
          const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const unsigned season=(month%12)/3;
    constexpr unsigned weather[]{0xcb1d,0xcb03,0x0daa,0xcb0d};
    constexpr unsigned effect[]{0xcb24,0xcb03,0xcb08,0xcb18};
    for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,0,773,0x32bb3,{0,answer},visit,{},seen);
        visit.Expect(0x32c59,pool.at(0x9790+season*3));
        visit.Expect(0x32c7d,pool.at(weather[season]));
        visit.Expect(answer?0x32d43:0x32cf1,pool.at(effect[season]));
        Check(!visit.messages.count(answer?0x32cf1:0x32d43),"Both endings of Toro's question ran");
    }
}
} // namespace calendar_contact
