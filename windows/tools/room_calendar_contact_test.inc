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

void Robo(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
          const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    const auto& pool=talk_sweep::ReadSpeech(talk).pool;
    const unsigned season=(month%12)/3;
    constexpr unsigned first[]{0xc87e,0xc84c,0xc862,0xc86e};
    constexpr unsigned second[]{0xc883,0xc851,0xc869,0xc879};
    for(unsigned path=0;path<5;++path) {
        TopicProbe visit;
        const bool stop=path==4;
        const unsigned ending=path%2;
        std::map<unsigned,unsigned> arms;
        if(!stop) {
            visit.draws[0x330c7]={2,ending};
            arms[0x330c8]=ending+1;
        }
        CheckProfileTopic(talk,actor,font,1,287,0x32f37,stop?Answers{1}:Answers{0,path/2},visit,arms,seen);
        visit.Expect(0x32fdd,pool.at(0x9336+3*season));
        Check(visit.messages.count(0x3302d)==stop,"Wrong early exit in Robo's seasonal answer");
        if(!stop) {
            visit.Expect(0x33062,pool.at(first[season]));
            visit.Expect(0x33098,pool.at(second[season]));
            Check(visit.messages.count(ending?0x33100:0x330d0),"Wrong ending in Robo's reply");
        }
    }
    for(unsigned path=0;path<3;++path) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,1,284,0x33567,path==2?Answers{1}:Answers{0,path},visit,{},seen);
        visit.Expect(0x335f3,pool.at(season==2?0xc8eb:0xc8f0));
        Check(visit.messages.count(path==2?0x33644:0x336ff),"Missing Robo answer after weather choice");
    }
}

void Usagi(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
           const recovered::PackageView& font,unsigned month,ObservedProgram& seen) {
    // Entry 282 prints two different lines per season with no answer prompt.
    constexpr unsigned lines[][2]{
        {0x2e2b4,0x2e2c3},{0x2e1dd,0x2e1fc},{0x2e228,0x2e233},{0x2e271,0x2e280}
    };
    const unsigned season=(month%12)/3;
    TopicProbe visit;
    CheckProfileTopic(talk,actor,font,2,282,0x2e115,{},visit,{},seen);
    visit.Expect(0x2e13b,talk_sweep::ReadSpeech(talk).pool.at(0x9696+season*3));
    for(unsigned group=0;group<4;++group)
        for(auto line:lines[group])
            Check(visit.messages.count(line)==(group==season),"Wrong pair of Usagi seasonal lines");
    Check(visit.messages.count(0x2e2fa),"Missing closing seasonal message");
    std::cout<<"Usagi month "<<month<<" season "<<season<<" lines 2 answers 0 returned 1\n";
}
} // namespace calendar_contact
