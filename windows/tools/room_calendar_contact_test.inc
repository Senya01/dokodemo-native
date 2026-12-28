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

void MonthBoundary(const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& actor,
                   const recovered::PackageView& font,unsigned month,unsigned day,ObservedProgram& seen) {
    constexpr unsigned question[]{0x75369,0x753bb,0x75399};
    constexpr unsigned start[]{0x74c50,0x74d4e,0x74cd0};
    constexpr unsigned end[]{0x74c95,0x74dcb,0x74d14};
    const auto period=day<10 ? 0u : day>20 ? 2u : 1u;
    const auto monthText=std::to_string(month)+"\x8c\x8e";
    const auto dayText=std::to_string(day)+"\x93\xfa";
    for(unsigned rank:{29u,36u}) for(unsigned answer:{0u,1u}) {
        TopicProbe visit;
        CheckProfileTopic(talk,actor,font,0,rank,rank==29?0x7531c:0x74c0c,{answer},visit,{},seen);
        visit.Expect(0x74bc7,dayText);
        Check(visit.options.size()==1 && visit.options.front().size()==2 &&
              visit.options.front().at(1).find(monthText+dayText)==0,
              "Toro offered a date different from the one in the room");
        visit.Expect(rank==29?question[period]:start[period],monthText);
        for(unsigned i=0;i<3;++i) {
            Check(visit.messages.count(question[i])==(rank==29 && i==period) &&
                  visit.messages.count(start[i])==(rank==36 && i==period) &&
                  visit.messages.count(end[i])==(rank==36 && i==period),
                  "Wrong part of the month in Toro's reply");
        }
        Check(visit.messages.count(0x75435)==(rank==29),"Missing the season in the follow-up");
    }
}
} // namespace calendar_contact
