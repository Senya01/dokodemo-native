// Included by post_profile_tests.cpp after room_meeting_test.inc.
namespace shiritori_cue_checks {
using namespace dokodemo::gameplay;
using Packet=std::vector<std::uint8_t>;
using State=ShiritoriState;

struct Link {
    Link* peer=nullptr;
    MeetingConnection connection=MeetingConnection::connected;
    bool first=true, writable=true, pending=false;
    unsigned polls=0;
    std::optional<Packet> incoming;
    std::vector<Packet> attempts, sent;
};

class Channel final : public RoomMeetingChannel {
public:
    explicit Channel(Link& link) : link_(link) {}
    MeetingConnection Poll() override { ++link_.polls; return link_.connection; }
    bool FirstParticipant() const override { return link_.first; }
    bool HasPendingOutput() const override { return link_.pending; }
    std::optional<Packet> Receive() override { return std::exchange(link_.incoming,std::nullopt); }
    bool Send(const Packet& packet) override {
        link_.attempts.push_back(packet);
        if (!link_.writable) return false;
        if (link_.peer) {
            Require(!link_.peer->incoming,"Undelivered Shiritori packet was overwritten");
            link_.peer->incoming=packet;
        }
        link_.sent.push_back(packet);
        return true;
    }
private:
    Link& link_;
};

Packet Play(std::string_view word) {
    Packet packet{1,std::uint8_t(word.size())};
    packet.insert(packet.end(),word.begin(),word.end());
    packet.insert(packet.end(),word.begin(),word.end());
    return packet;
}

Packet Greeting(unsigned seat) { return {0x53,1,std::uint8_t(seat)}; }

Packet Identity(const MeetingPlayer& player) {
    Packet packet{0x54,std::uint8_t(player.actor),std::uint8_t(player.player.size()),
                  std::uint8_t(player.nickname.size())};
    packet.insert(packet.end(),player.player.begin(),player.player.end());
    packet.insert(packet.end(),player.nickname.begin(),player.nickname.end());
    return packet;
}

MeetingPlayer SavedPlayer(const RetailUtilityContents& saved) {
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto& row=owners.dictionary.children.at(0).children.at(600).children.at(0).children;
    return {row.at(22).word&0x0fffffffu,row.at(1).text,row.at(21).text};
}

// Each connected peer first sends its version, then its three display
// fields. With this single-message link both finish on the third update.
void Introduce(std::array<std::unique_ptr<ResumeDayRoom>,2>& rooms,const std::array<Link,2>& links,
               const RetailUtilityContents& left,const RetailUtilityContents& right) {
    for (unsigned i=0;i<3;++i) for (auto& room:rooms) {
        room->Step();
        for (const auto& event:room->room.departure_events())
            Require(std::string_view(event.name)!="meeting-shiritori-word" &&
                    std::string_view(event.name)!="meeting-closed","Unexpected event while introducing players");
        for (const auto& sound:room->room.requested_effects())
            Require(sound.scaled || !((sound.bank==5 && (sound.group==1 || (!sound.group && sound.sequence==6))) ||
                    sound.group==4),"A Shiritori cue preceded the players");
    }
    for (unsigned side=0;side<2;++side) {
        const auto& link=links[side];
        const std::vector<Packet> expected{Greeting(side),Identity(SavedPlayer(side ? right : left))};
        Require(link.polls==4 && !link.incoming && link.sent==expected && link.attempts==expected,
                "Shiritori did not exchange exactly the two display messages before the first move");
    }
}

void Learn(RoomVocabulary& words,const std::string& text) {
    const auto row=unsigned(words.ReserveWord());
    words.InitializeReserved(row,text,text);
    Require(words.AcceptReserved(row) && (words.FieldInt(row,0)&0x4000),"Missing eligible Shiritori word");
}

constexpr unsigned change_seat=6, eliminate=10;

std::vector<RoomSound> CheckEffects(const std::vector<RoomSound>& effects,const std::vector<unsigned>& expected,
                                    TitleEffects* player=nullptr,unsigned actor=0,bool in_match=true) {
    std::vector<RoomSound> observed;
    unsigned index=0;
    for (const auto& cue : effects) {
        const bool seat=in_match && cue.bank==5 && cue.group==0 && cue.sequence==change_seat;
        const bool out=cue.group==4 && cue.sequence==eliminate && !cue.scaled;
        // The menu also uses 5/0/6 before GAME49. Scaled DAK events are
        // independent. Keep checking every SYS group 1 event as before.
        if (player && !(cue.bank==5 && cue.group==1) && !seat && !out) continue;
        Require(index<expected.size(),"Unexpected extra Shiritori cue");
        const auto key=expected[index];
        Require(cue.bank==(key==eliminate ? actor : 5u) &&
                cue.group==(key==eliminate ? 4u : key==change_seat ? 0u : 1u) &&
                cue.sequence==key && !cue.scaled && cue.volume==128,
                "Wrong, repeated or out-of-order Shiritori cue");
        if (player) {
            Require(player->Play(cue) && player->Error().empty() && !player->CharacterVoicePlaying(),
                    "Shiritori cue failed or stole the character voice");
            observed.push_back(cue);
        }
        ++index;
    }
    Require(index==expected.size(),"Missing Shiritori cue at its expected update");
    return observed;
}

struct Session {
    Link link;
    RoomShiritori match;
    unsigned actor;
    Session(const RoomVocabulary& words,bool first,unsigned bank=0)
        : match(std::make_unique<Channel>(link),words,bank), actor(bank) {
        link.first=first;
    }
    void Tick(const std::vector<unsigned>& expected={},State result=State::playing) {
        std::vector<RoomSound> effects;
        Require(match.Poll(effects)==result && match.state()==result,"Wrong Shiritori state at cue boundary");
        CheckEffects(effects,expected,nullptr,actor);
    }
    void Quiet(unsigned count) { while (count--) Tick(); }
    void Finished(State result) {
        const auto polls=link.polls;
        for (unsigned i=0;i<32;++i) Tick({},result);
        Require(link.polls==polls,"Terminal Shiritori polled the peer again");
    }
};

void CheckSeatGuards(const std::filesystem::path& install) {
    // Isolate BOOT's CComCap conditions. A repeated GAME76 still has
    // the outer 46660 call. A transport retry must never reach GAME76.
    for (unsigned actor=0;actor<5;++actor) {
        std::vector<RoomSound> cues;
        ShiritoriSeatCues seats(2);
        seats.Select(0,cues);
        seats.Select(2,cues);
        CheckEffects(cues,{});
        seats.Select(1,cues);
        seats.Select(1,cues);
        CheckEffects(cues,{change_seat});
        cues.clear();
        seats.Eliminate(actor,cues);
        seats.Select(0,cues);
        CheckEffects(cues,{eliminate,eliminate},nullptr,actor);
        RoomAudioFrameTests::Shiritori(install/"assets/audio",cues,actor);
        cues.clear();
        seats.Eliminate(actor,cues);
        CheckEffects(cues,{eliminate},nullptr,actor);
        cues.clear();
        ShiritoriSeatCues last(1);
        last.Select(0,cues);
        last.Eliminate(actor,cues);
        CheckEffects(cues,{eliminate},nullptr,actor);
    }
}

void CheckPass() {
    const RoomVocabulary empty;
    Session local(empty,true);
    auto& a=local.link;
    a.connection=MeetingConnection::looking;
    local.Tick({},State::waiting);
    a.connection=MeetingConnection::connected;
    local.Quiet(35);
    a.writable=false;
    local.Tick();
    a.writable=true;
    local.Tick({1,eliminate,eliminate});
    local.Quiet(3);
    a.incoming=Packet{3};
    local.Tick({},State::lost);
    local.Finished(State::lost);
    Require(!local.match.turns() && a.attempts==std::vector<Packet>{{2},{2}} && a.sent==std::vector<Packet>{{2}},
            "A failed send counted as a pass or local pass repeated");

    Session peer(empty,false,2);
    auto& b=peer.link;
    b.incoming=Packet{2};
    b.writable=false;
    peer.Tick({1,eliminate,eliminate});
    b.writable=true;
    b.pending=true;
    peer.Quiet(3);
    b.pending=false;
    peer.Tick({},State::won);
    peer.Finished(State::won);
    Require(!peer.match.turns() && b.attempts==std::vector<Packet>{{3},{3}} && b.sent==std::vector<Packet>{{3}},
            "Peer pass was counted or acknowledged twice");

    Session immediate(empty,false,4);
    immediate.link.incoming=Packet{2};
    immediate.Tick({1,eliminate,eliminate},State::won);
    immediate.Finished(State::won);
    Require(immediate.link.attempts==std::vector<Packet>{{3}},"Immediate peer pass replayed its acknowledgement");
}

const std::string first_word="\x82\xe0\x82\xe0"; // momo
const std::string reply_word="\x82\xe0\x82\xae\x82\xe7"; // mogura

void CheckRejected(const RoomVocabulary& words) {
    const auto sent=Play(first_word);
    const Packet invalid[]{Play("\x82\xa2\x82\xca"),sent,Play("\x82\xe0\x82\xf1"),{1,4,0},{3}};
    for (const auto& packet:invalid) {
        Session s(words,true);
        s.Quiet(35);
        s.link.writable=false;
        s.Tick();
        Require(!s.match.turns() && s.match.used_rows().empty(),"Rejected send consumed a word");
        s.link.writable=true;
        s.Tick({1});
        const bool early=packet==sent;
        if (!early) s.Tick({3});
        s.link.incoming=packet;
        if (early) s.Tick({3},State::failed); // Only the previous, valid word owns a count.
        else s.Tick({},State::failed);
        s.Finished(State::failed);
        Require(s.match.turns()==1 && s.match.used_rows().size()==1 &&
                s.link.attempts==std::vector<Packet>{sent,sent} && s.link.sent==std::vector<Packet>{sent},
                "Bad link, duplicate, terminal N, malformed play or stray ACK changed the match");
    }
    Session broken(words,true);
    broken.Quiet(35);
    broken.Tick({1});
    broken.link.incoming=Play(reply_word);
    broken.Tick({3,1});
    broken.link.connection=MeetingConnection::disconnected;
    broken.Tick({},State::failed);
    broken.Finished(State::failed);
    Require(broken.link.attempts==std::vector<Packet>{sent},"Disconnect caused another send");
}

#include "room_shiritori_long_test.inc"

// Exercise GAME49, the ordinary room notice and the production effects list.
// Only the transport is supplied by the test. No socket or disk slot is opened for output.
void EnterVenue(ResumeDayRoom& run,Link& link,unsigned& opens,int day) {
    run.room.BindMeetingOpener([&](MeetingPlace place) {
        Require(++opens==1 && place.mode==MeetingMode::shiritori && !place.venue,"Wrong Shiritori meeting");
        return std::make_unique<Channel>(link);
    });
    run.Start(day,day);
    run.OpenMenu();
    run.Key(0x40); run.Key(0x40); run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Shiritori did not reach Friends");
    run.Key(0x2000); run.Rest(30); run.Key(0x40); run.Key(0x40); run.Key(0x2000);
}

void CheckRoom(const std::filesystem::path& install,const RetailUtilityContents& saved,int day,bool cancel) {
    Link link;
    link.incoming=Greeting(1);
    ResumeDayRoom run(install,saved,saved.profile.SavedAt());
    TitleEffects player(install/"assets/audio");
    player.SetVolumeSetting(unsigned(run.room.options_snapshot().values[1]));
    unsigned opens=0;
    EnterVenue(run,link,opens,day);
    unsigned opened=0, played=0, finished=0;
    RoomAudioFrameTests::ShiritoriRun captured;
    for (unsigned i=0;i<1800 && !finished;++i) {
        const bool select=!opens && run.room.conversation_snapshot().option_count==5 && i%12==0;
        const bool leave=cancel && link.polls==2+37;
        run.Step(select ? 0x2000 : leave ? 0x4000 : 0);
        if (link.polls==1) link.incoming=Identity({1,"Yuki","Robin"});
        const auto tick=link.polls>2 ? link.polls-2 : 0u;
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="meeting-open") {
                Require(++opened==1 && link.polls==1,"Shiritori did not open on the first update");
            } else if (name=="meeting-shiritori-word") {
                const bool local=!played;
                const auto& text=local ? first_word : reply_word;
                Require(tick==36+played && ++played<=2 && event.values.at(0).second==int(played) &&
                        event.values.at(1).second==int(local) && event.text.size()==2 &&
                        event.text[0]==text && event.text[1]==text,"Displayed word and cue did not agree");
            } else if (name=="meeting-shiritori-finished") {
                Require(!cancel && ++finished==1 && tick==103 && event.values.at(0).second==-1 &&
                        event.values.at(1).second==2,"Pass changed the result or word count");
            } else if (name=="meeting-closed") {
                Require(leave && ++finished==1 && event.values.at(0).second==1,"Unexpected meeting close");
            }
        }
        std::vector<unsigned> expected;
        if (tick==36) {
            expected={1};
            link.incoming=Play(reply_word);
        } else if (tick==37 && !leave) expected={3,1};
        else if (tick==67 || tick==98) expected={change_seat};
        else if (tick==68) expected={3};
        else if (tick==102) {
            expected={1,eliminate,eliminate};
            link.incoming=Packet{3};
        }
        const auto batch=CheckEffects(run.room.requested_effects(),expected,&player,0,opened!=0);
        if (!cancel) for (const auto& cue:batch) captured.emplace_back(tick,cue);
        if (tick==67 || tick==98 || tick==102)
            RoomAudioFrameTests::Shiritori(install/"assets/audio",batch,0,"room");
    }
    for (unsigned i=0;i<32;++i) {
        run.Step();
        CheckEffects(run.room.requested_effects(),{},&player);
    }
    Require(opens==1 && opened==1,"Shiritori did not reach GAME49");
    if (!cancel) RoomAudioFrameTests::ShiritoriOverlap(install/"assets/audio",captured);
    std::vector<Packet> sent{Greeting(0),Identity(SavedPlayer(saved)),Play(first_word)};
    if (!cancel) sent.push_back({2});
    Require(opened==1 && played==2 && finished==1 && link.attempts==sent && link.sent==sent &&
            !link.incoming && link.polls==2+(cancel ? 37u : 103u),"Shiritori ended with unexpected peer traffic");
}

// Connect two real room controllers with only the packet transport in memory.
// Start both at the venue before delivering the first connected poll.
void CheckPair(const std::filesystem::path& install,const RetailUtilityContents& left,
               const RetailUtilityContents& right,int day) {
    std::array<Link,2> links;
    std::array<unsigned,2> opens{}, played{}, finished{}, changes{}, losses{};
    std::array<std::unique_ptr<ResumeDayRoom>,2> rooms;
    std::array<std::unique_ptr<TitleEffects>,2> players;
    for (unsigned side=0;side<2;++side) {
        const auto& saved=side ? right : left;
        auto& link=links[side];
        link.first=!side;
        link.connection=MeetingConnection::looking;
        rooms[side]=std::make_unique<ResumeDayRoom>(install,saved,saved.profile.SavedAt());
        auto& run=*rooms[side];
        players[side]=std::make_unique<TitleEffects>(install/"assets/audio");
        players[side]->SetVolumeSetting(unsigned(run.room.options_snapshot().values[1]));
        EnterVenue(run,link,opens[side],day);
        for (unsigned i=0;i<1800 && !opens[side];++i) {
            const bool select=run.room.conversation_snapshot().option_count==5 && i%12==0;
            run.Step(select ? 0x2000 : 0);
            CheckEffects(run.room.requested_effects(),{},players[side].get(),0,opens[side]!=0);
        }
        Require(opens[side]==1 && link.polls==1 && link.sent.empty(),"Paired room did not await a partner");
        link.peer=&links[1-side];
        link.connection=MeetingConnection::connected;
    }

    Introduce(rooms,links,left,right);
    // Left sends first and right consumes it on tick 36. Right sends the
    // reply on 71. Left reads it on 72 and takes the extra 30-tick wait.
    for (unsigned tick=1;tick<=170;++tick) for (unsigned side=0;side<2;++side) {
        auto& run=*rooms[side];
        run.Step();
        const unsigned reply=side ? 71u : 72u, count=side ? 72u : 103u;
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="meeting-shiritori-word") {
                const auto n=played[side]++;
                Require(n<2 && tick==(n ? reply : 36u) && event.values.at(0).second==int(n+1) &&
                        event.values.at(1).second==int(n==side) && event.text.at(0)==(n ? reply_word : first_word),
                        "Paired Shiritori word did not match the sender and update");
            } else if (name=="meeting-shiritori-finished") {
                Require(++finished[side]==1 && tick==(side ? 137u : 138u) && event.values.at(1).second==2 &&
                        event.values.at(0).second==(side ? 1 : -1),"Wrong paired elimination result");
            } else Require(name!="meeting-closed","Paired Shiritori cancelled or disconnected");
        }
        std::vector<unsigned> expected;
        if (tick==36 || tick==reply) expected={1};
        if (tick==37 || tick==count) expected={3};
        if (tick==67 || tick==count+30) expected={change_seat};
        if (tick==137) expected={1,eliminate,eliminate};
        const auto batch=CheckEffects(run.room.requested_effects(),expected,players[side].get());
        if (tick==67 || tick==count+30 || tick==137) {
            RoomAudioFrameTests::Shiritori(install/"assets/audio",batch,0,side ? "right" : "left");
            for (const auto& cue:batch) {
                if (cue.group==0 && cue.sequence==change_seat) ++changes[side];
                if (cue.group==4 && cue.sequence==eliminate) ++losses[side];
            }
        }
    }
    for (unsigned side=0;side<2;++side) {
        const auto& link=links[side];
        const std::vector<Packet> sent{Greeting(side),Identity(SavedPlayer(side ? right : left)),
                                       Play(side ? reply_word : first_word),Packet{std::uint8_t(side ? 3 : 2)}};
        Require(played[side]==2 && finished[side]==1 && changes[side]==2 && losses[side]==2 &&
                !rooms[side]->saves && !link.incoming && link.attempts==sent && link.sent==sent &&
                link.polls==3+(side ? 138u : 139u),"Paired Shiritori changed packet, cue or update counts");
    }
    std::cout<<"Shiritori paired rooms GAME76 actor 4/10="<<losses[0]<<"+"<<losses[1]
             <<", GAME77 SYS 0/6="<<changes[0]<<"+"<<changes[1]
             <<", packets="<<links[0].sent.size()<<"+"<<links[1].sent.size()
             <<", 5 actor banks, 5 SE levels, null queues\n";
}
} // namespace shiritori_cue_checks

void CheckShiritoriCues(const std::filesystem::path& install,const std::filesystem::path& source) {
    using namespace dokodemo::gameplay;
    using namespace shiritori_cue_checks;
    Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Shiritori cue checks need null output");
    const auto input=ReadRetailSlot(source);
    auto saved=DecodeTestSlot(input);
    const auto profile=saved->profile.ReadProfile();
    Require(profile.actor==0,"Shiritori cue checks need a Toro slot");
    auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    RoomVocabulary words;
    std::string error;
    if (!words.Load(install/"assets/game/post-profile",profile,error)) throw std::runtime_error(error);
    words.RestoreSaveTables(owners.dictionary,owners.questions);
    words.SetCalendarMinute(1440u*30+660);
    for (unsigned i=0;i<words.row_count();++i) {
        const auto flags=words.FieldInt(i,0);
        if (flags&0x4000) words.WriteNumber(i,0,flags&~0x4000);
    }
    CheckSeatGuards(install);
    CheckPass();
    CheckLongChains(words,change_seat,eliminate);
    auto peer=words;
    Learn(peer,reply_word);
    Learn(words,first_word);
    CheckRejected(words);
    // The friends menu counts three eligible rows before it offers
    // venues. Neither extra reading continues the peer's final "ra".
    Learn(words,"\x82\xe8\x82\xb7"); // risu
    Learn(words,"\x82\xa2\x82\xca"); // inu
    owners.dictionary=words.DictionarySaveTable();
    saved->actor=owners.ToActorGraph();
    const auto day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    CheckRoom(install,*saved,day,false);
    CheckRoom(install,*saved,day,true);
    Learn(peer,"\x82\xe8\x82\xb7");
    Learn(peer,"\x82\xa2\x82\xca");
    auto other=DecodeTestSlot(input);
    owners.dictionary=peer.DictionarySaveTable();
    other->actor=owners.ToActorGraph();
    CheckPair(install,*saved,*other,day);
    Require(ReadRetailSlot(source)==input,"Shiritori cue checks changed the source slot");
    std::cout<<"Shiritori GAME49 loss slot/count 3/2, cancel 2/1, reply wait 30, "
                "paired 31/62 words scores 33+31/62+64, two late replays rejected, "
                "five invalid replies, pass retries, disconnect, null SE\n";
}
