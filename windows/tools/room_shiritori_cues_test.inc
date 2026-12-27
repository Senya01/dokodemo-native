// Included by post_profile_tests.cpp after room_meeting_test.inc.
namespace shiritori_cue_checks {
using namespace dokodemo::gameplay;
using Packet=std::vector<std::uint8_t>;
using State=ShiritoriState;

struct Link {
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

void Learn(RoomVocabulary& words,const std::string& text) {
    const auto row=unsigned(words.ReserveWord());
    words.InitializeReserved(row,text,text);
    Require(words.AcceptReserved(row) && (words.FieldInt(row,0)&0x4000),"Missing eligible Shiritori word");
}

void CheckEffects(const std::vector<RoomSound>& effects,const std::vector<unsigned>& expected,
                  TitleEffects* player=nullptr) {
    unsigned index=0;
    for (const auto& cue : effects) {
        if (player && (cue.bank!=5 || cue.group!=1)) continue; // Other room actions have their own channels.
        Require(index<expected.size() && cue.bank==5 && cue.group==1 && cue.sequence==expected[index] &&
                !cue.scaled && cue.volume==128,"Wrong, repeated or out-of-order Shiritori cue");
        if (player)
            Require(player->Play(cue) && player->Error().empty() && !player->CharacterVoicePlaying(),
                    "Shiritori cue failed or stole the character voice");
        ++index;
    }
    Require(index==expected.size(),"Missing Shiritori cue at its expected update");
}

struct Session {
    Link link;
    RoomShiritori match;
    Session(const RoomVocabulary& words,bool first) : match(std::make_unique<Channel>(link),words) {
        link.first=first;
    }
    void Tick(const std::vector<unsigned>& expected={},State result=State::playing) {
        std::vector<RoomSound> effects;
        Require(match.Poll(effects)==result && match.state()==result,"Wrong Shiritori state at cue boundary");
        CheckEffects(effects,expected);
    }
    void Quiet(unsigned count) { while (count--) Tick(); }
    void Finished(State result) {
        const auto polls=link.polls;
        for (unsigned i=0;i<32;++i) Tick({},result);
        Require(link.polls==polls,"Terminal Shiritori polled the peer again");
    }
};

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
    local.Tick({1});
    local.Quiet(3);
    a.incoming=Packet{3};
    local.Tick({},State::lost);
    local.Finished(State::lost);
    Require(!local.match.turns() && a.attempts==std::vector<Packet>{{2},{2}} && a.sent==std::vector<Packet>{{2}},
            "A failed send counted as a pass or local pass repeated");

    Session peer(empty,false);
    auto& b=peer.link;
    b.incoming=Packet{2};
    b.writable=false;
    peer.Tick({1});
    b.writable=true;
    b.pending=true;
    peer.Quiet(3);
    b.pending=false;
    peer.Tick({},State::won);
    peer.Finished(State::won);
    Require(!peer.match.turns() && b.attempts==std::vector<Packet>{{3},{3}} && b.sent==std::vector<Packet>{{3}},
            "Peer pass was counted or acknowledged twice");

    Session immediate(empty,false);
    immediate.link.incoming=Packet{2};
    immediate.Tick({1},State::won);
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

// Generated kana exercise the 30-turn limit from each participant's side.
void CheckDraw(RoomVocabulary words) {
    std::array<Packet,30> plays;
    for (unsigned i=0;i<plays.size();++i) {
        const auto text=std::string("\x82\xe0\x82")+char(0xa0+i)+"\x82\xe0";
        Learn(words,text);
        plays[i]=Play(text);
    }
    for (const bool first:{false,true}) {
        Session s(words,first);
        std::vector<Packet> sent;
        for (unsigned i=0;i<plays.size();++i) {
            const bool local=(i%2==0)==first;
            const bool last=i+1==plays.size();
            if (local) {
                // Initial send on update 36. A received word already used
                // one tick of the interval, and its count used another.
                s.Quiet(i ? 33 : 35);
                s.link.pending=last;
                s.Tick({1});
                sent.push_back(plays[i]);
                if (last) {
                    s.Tick({3});
                    s.Quiet(2);
                    s.link.pending=false;
                    s.Tick({},State::draw);
                }
            } else {
                s.link.incoming=plays[i];
                if (i) s.Tick({3,1}); // Previous count precedes this slot, even in one update.
                else s.Tick({1});
                Require(s.match.can_cancel()!=last,"Final count exposed a committed draw to cancellation");
                const auto polls=s.link.polls;
                if (i) s.Quiet(30);
                s.Tick({3},last ? State::draw : State::playing);
                if (last) Require(s.link.polls==polls,"Waiting for the last count polled a closed peer");
            }
            Require(s.match.turns()==i+1 && s.match.last_word_local()==local &&
                    s.link.attempts==sent && s.link.sent==sent,"Wrong draw turn, sender or number of packets");
        }
        s.Finished(State::draw);
        Require(s.match.used_rows().size()==15 && s.link.attempts==sent,"A draw replayed a local word");
    }
}

// Exercise GAME49, the ordinary room notice and the production effects list.
// Only the transport is supplied by the test. No socket or disk slot is opened for output.
void CheckRoom(const std::filesystem::path& install,const RetailUtilityContents& saved,int day,bool cancel) {
    Link link;
    ResumeDayRoom run(install,saved,saved.profile.SavedAt());
    TitleEffects player(install/"assets/audio");
    player.SetVolumeSetting(unsigned(run.room.options_snapshot().values[1]));
    unsigned opens=0;
    run.room.BindMeetingOpener([&](MeetingPlace place) {
        Require(++opens==1 && place.mode==MeetingMode::shiritori && !place.venue,"Wrong Shiritori meeting");
        return std::make_unique<Channel>(link);
    });
    run.Start(day,day);
    run.OpenMenu();
    run.Key(0x40); run.Key(0x40); run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Shiritori did not reach Friends");
    run.Key(0x2000); run.Rest(30); run.Key(0x40); run.Key(0x40); run.Key(0x2000);
    unsigned opened=0, played=0, finished=0;
    for (unsigned i=0;i<1800 && !finished;++i) {
        const bool select=!opens && run.room.conversation_snapshot().option_count==5 && i%12==0;
        const bool leave=cancel && link.polls==37;
        run.Step(select ? 0x2000 : leave ? 0x4000 : 0);
        const auto tick=link.polls;
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="meeting-open") {
                Require(++opened==1 && tick==1,"Shiritori did not open on the first update");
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
        else if (tick==68) expected={3};
        else if (tick==102) {
            expected={1};
            link.incoming=Packet{3};
        }
        CheckEffects(run.room.requested_effects(),expected,&player);
    }
    for (unsigned i=0;i<32;++i) {
        run.Step();
        CheckEffects(run.room.requested_effects(),{},&player);
    }
    Require(opens==1 && opened==1,"Shiritori did not reach GAME49");
    std::vector<Packet> sent{Play(first_word)};
    if (!cancel) sent.push_back({2});
    Require(opened==1 && played==2 && finished==1 && link.attempts==sent && link.sent==sent &&
            !link.incoming && link.polls==(cancel ? 37u : 103u),"Shiritori ended with unexpected peer traffic");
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
    CheckPass();
    CheckDraw(words);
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
    Require(ReadRetailSlot(source)==input,"Shiritori cue checks changed the source slot");
    std::cout<<"Shiritori GAME49 loss slot/count 3/2, cancel 2/1, reply wait 30, "
                "two 30-word draws, five invalid replies, pass retries, disconnect, null SE\n";
}
