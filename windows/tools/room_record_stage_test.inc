namespace record_stage_checks {
using namespace dokodemo::gameplay;
using Frame=std::vector<std::uint8_t>;
using Frames=std::vector<Frame>;
using State=RecordExchangeState;

struct Wire {
    MeetingConnection connection=MeetingConnection::connected;
    Frames inbox,sent;
    std::size_t next=0;
    unsigned blocked=0;
    bool pending=false,hold=false,first=true;
};

// A successful Send consumes the single output slot until a subsequent
// Poll delivers the frame. A blocked send leaves the slot untouched.
class Channel final : public RoomMeetingChannel {
public:
    Channel(Wire& local,Wire* other) : local_(local),other_(other) {}
    MeetingConnection Poll() override {
        if(local_.connection==MeetingConnection::connected && local_.pending && !local_.hold) {
            if(other_) other_->inbox.push_back(local_.sent.back());
            local_.pending=false;
        }
        return local_.connection;
    }
    bool FirstParticipant() const override { return local_.first; }
    bool HasPendingOutput() const override { return local_.pending; }
    bool Send(const Frame& frame) override {
        if(local_.pending || frame.empty() || local_.blocked==frame.front()) return false;
        local_.sent.push_back(frame);
        local_.pending=true;
        return true;
    }
    std::optional<Frame> Receive() override {
        if(local_.next==local_.inbox.size()) return {};
        return local_.inbox[local_.next++];
    }
private:
    Wire& local_;
    Wire* other_;
};

KscSaveValue Card(unsigned id) {
    return {0x90000001u,{},{{0x20000000u|id,{},{}}}};
}
// Type byte, array header, three fields and the terminating NUL.
constexpr auto limit=RoomMeetingChannel::max_message-18;
KscSaveValue Note(unsigned author,const KscSaveValue& peer,std::size_t length) {
    return {0x90000003u,{},{{0x20000000u|author,{},{}},peer.children.at(0),
                            {0x50000000u,std::string(length,'x'),{}}}};
}
Frame FrameFor(std::uint8_t type,const KscSaveValue& value) {
    auto frame=EncodeKscSaveGraph(value);
    frame.insert(frame.begin(),type);
    return frame;
}

struct Owner {
    explicit Owner(unsigned id) : local(id),remote(3-id) {}
    const unsigned local,remote;
    Wire wire;
    std::optional<RoomRecordExchange> exchange;
    std::string calls;
    unsigned staged=0,live=0;
    std::size_t length=limit;

    void Open(bool extended,Wire* other=nullptr) {
        auto channel=std::make_unique<Channel>(wire,other);
        const auto prepare=[this](const KscSaveValue& peer) {
            calls+='P';
            return EncodeKscSaveGraph(peer)==EncodeKscSaveGraph(Card(remote));
        };
        const auto commit=[this,extended](const KscSaveValue& peer) {
            calls+='C';
            if(EncodeKscSaveGraph(peer)==EncodeKscSaveGraph(Card(remote))) live=extended?staged:remote;
            return extended?600+remote:0u; // Gift slot zero is a successful commit.
        };
        if(!extended) {
            exchange.emplace(std::move(channel),Card(local),prepare,commit);
            return;
        }
        RoomRecordExchange::Supplement stage{
            [this](const KscSaveValue& peer,bool first) {
                Require(first,"Missing test channel seat");
                calls+='O';
                return Note(local,peer,length);
            },
            [this](const KscSaveValue& peer,const KscSaveValue& note) {
                calls+='A';
                if(EncodeKscSaveGraph(peer)!=EncodeKscSaveGraph(Card(remote)) ||
                   EncodeKscSaveGraph(note)!=EncodeKscSaveGraph(Note(remote,Card(local),limit))) return false;
                staged=remote;
                return true;
            }};
        exchange.emplace(std::move(channel),Card(local),prepare,commit,std::move(stage));
    }
};

void Pair(bool extended) {
    Owner left(1),right(2);
    left.Open(extended,&right.wire);
    right.Open(extended,&left.wire);
    left.wire.connection=MeetingConnection::looking;
    Require(left.exchange->Poll()==State::waiting && left.wire.sent.empty(),"Discovery sent an offer");
    left.wire.connection=MeetingConnection::connected;
    const auto pump=[&] {
        for(unsigned tick=0;tick<12;++tick) {
            left.exchange->Poll();
            right.exchange->Poll();
        }
    };
    const auto stall=[&](unsigned type) {
        left.wire.blocked=type;
        pump();
        for(const auto* peer:{&left,&right})
            Require(peer->exchange->state()==State::exchanging && !peer->live && !peer->exchange->received_row(),
                    "Blocked record exchange published a live change");
    };
    stall(extended?4:1);
    Require(left.wire.sent.empty() && left.calls==(extended?"PO":"P") && right.calls.empty(),
            "Repeated preparation during primary send retries");
    if(extended) {
        stall(5);
        Require(left.calls=="POA" && right.calls=="PO" && left.wire.sent.size()==1 &&
                right.wire.sent.size()==2,"Supplement retries repeated a callback or bypassed validation");
    }
    const std::string staged=extended?"POA":"P";
    stall(2);
    Require(left.calls==staged && right.calls==staged && right.wire.sent.back()==Frame{2},
            "Remote receipt did not wait for both records");
    stall(3);
    Require(left.wire.sent.back()==Frame{2} && right.wire.sent.back()==Frame{3},"Ready crossed a blocked receipt");
    left.wire.hold=true;
    stall(0);
    Require(left.wire.pending && left.wire.sent.back()==Frame{3} && right.calls==staged,
            "Queued readiness was treated as flushed");
    left.wire.hold=false;
    pump();
    for(auto* peer:{&left,&right}) {
        Frames expected{FrameFor(extended?4:1,Card(peer->local))};
        if(extended) expected.push_back(FrameFor(5,Note(peer->local,Card(peer->remote),limit)));
        expected.push_back({2});
        expected.push_back({3});
        Require(peer->exchange->Poll()==State::complete && peer->calls==staged+"C" && peer->live==peer->remote &&
                peer->exchange->received_row()==(extended?600+peer->remote:0u) &&
                peer->wire.sent==expected && !peer->wire.pending,"Wrong record order, identity or commit count");
    }
}
void CheckSeats() {
    const auto member=[](unsigned actor,std::uint32_t id,const char* owner,const char* nickname) {
        KscSaveValue card{0x9000001eu,{},std::vector<KscSaveValue>(30)};
        auto& f=card.children;
        f[1]={0x50000000u,owner,{}};
        f[19].word=0x20000000u|id;
        f[21]={0x50000000u,nickname,{}};
        f[22].word=0x20000000u|actor;
        f[25]={0x50000000u,"007",{}};
        return card;
    };
    unsigned pairs=0,cleared=0,refused=0;
    for (unsigned actor=0;actor!=5;++actor) for (bool first:{false,true}) {
        const auto own=member(actor,0,"Owner","Pet");
        const auto other=member((actor+1)%5,0x0fffffffu,"Guest","Friend");
        RoomCardSeats table(own);
        RoomCardSeats::Cells row;
        table.Read(0,row);
        Require(!row[0].word && row[4].word==0x20000000u,"Participant present before pairing");
        table.Pair(other,first);
        Require(table.local()==unsigned(!first) && table.other()==unsigned(first) &&
                table.peer_id()==0x0fffffffu && table.matches(other) && !table.matches(own),
                "A signed ID or actor zero selected the wrong participant");
        const auto inspect=[&](unsigned pos,const KscSaveValue& expected) {
            table.Read(pos,row);
            const auto& f=expected.children;
            Require(row[0].word==0x50000000u && row[0].text==f[1].text &&
                    row[1].word==0x50000000u && row[1].text==f[21].text &&
                    row[2].word==f[22].word && row[3].word==f[19].word && row[4].word==0x20000001u,
                    "Wrong five-cell participant row");
        };
        inspect(table.local(),own);
        for (unsigned i=2;i<8;i++) {
            inspect(table.other(),other);
            auto copy=row;
            table.Read(i,row);
            for (unsigned k=0;k<5;k++) {
                Require(row[k].word==(k==4?0x20000000u:0u) && row[k].text.empty() && row[k].children.empty(),
                        "A missing participant retained an earlier field");
            }
            Require(copy[1].text=="Friend" && copy[3].word==0x2fffffffu,"Seat writes aliased");
            ++cleared;
        }
        auto changed=other;
        changed.children[25]={};
        Require(table.matches(changed),"Private phone choice became a matching field");
        changed.children[21].text="New";
        Require(!table.matches(changed),"A new nickname inherited the earlier identity");
        ++pairs;
    }
    const auto own=member(0,0x0fffffffu,"Owner","Pet");
    const auto other=member(4,0,"Guest","Friend");
    RoomCardSeats table(own);
    const auto reject=[&](auto check) {
        try { check(); } catch (const std::logic_error&) { ++refused; return; }
        throw std::runtime_error("Accepted invalid card seats");
    };
    reject([&] { (void)table.local(); });
    reject([&] { table.Pair(own,true); });
    for (auto k:{1u,19u,21u,22u}) {
        auto bad=other;
        bad.children[k]={};
        reject([&] { table.Pair(bad,false); });
    }
    auto bad=other;
    bad.children[22].word=0x20000005u;
    reject([&] { table.Pair(bad,false); });
    table.Pair(other,false);
    Require(table.peer_id()==0 && table.local()==1,"A valid peer ID zero was rejected");
    reject([&] { table.Pair(other,true); });
    reject([&] { RoomCardSeats::Cells row; table.Read(8,row); });
    Owner owner(1);
    owner.Open(true);
    Require(owner.exchange->Poll()==State::exchanging,"Did not enter the exchange");
    owner.wire.first=false;
    Require(owner.exchange->Poll()==State::failed && !owner.live && !owner.exchange->received_row(),
            "Seat reversal committed a record");
    std::cout<<"Meeting participants pairs "<<pairs<<" cleared "<<cleared<<" refused "<<refused
             <<" reversed 1\n";
}

// Queue the two ready messages on different updates. Back can meet a
// delivered reply even though the previous local poll was still waiting.
void CheckBackAtReady(bool extended) {
    enum class Cut { pending, waiting, disconnected, delivered };
    for(const auto cut:{Cut::pending,Cut::waiting,Cut::disconnected,Cut::delivered}) {
        Owner left(1),right(2);
        left.Open(extended,&right.wire);
        right.Open(extended,&left.wire);
        const bool pending=cut==Cut::pending, delivered=cut==Cut::delivered;
        auto& late=pending ? left : right;
        late.wire.blocked=3;
        for(unsigned tick=0;tick<12;++tick) {
            left.exchange->Poll();
            right.exchange->Poll();
        }
        const std::string staged=extended?"POA":"P";
        Require(left.calls==staged && right.calls==staged && !left.live && !right.live &&
                !late.wire.sent.empty() && late.wire.sent.back()==Frame{2},"Missing asymmetric readiness wait");
        if(pending || delivered) {
            late.wire.blocked=0;
            Require(late.exchange->Poll()==State::exchanging && late.wire.pending &&
                    late.wire.sent.back()==Frame{3},"Missing queued readiness");
        }
        if(delivered)
            Require(right.exchange->Poll()==State::complete && right.live==1 &&
                    left.wire.next+1==left.wire.inbox.size() && left.wire.inbox.back()==Frame{3},
                    "Peer did not commit on the crossed readiness update");
        if(cut==Cut::disconnected) left.wire.connection=MeetingConnection::disconnected;
        const auto sent=left.wire.sent;
        const auto expected=delivered?State::complete:State::failed;
        Require(left.wire.pending==pending && !sent.empty() && sent.back()==Frame{3} &&
                left.exchange->Poll(true)==expected && left.exchange->Poll()==expected &&
                left.wire.sent==sent && left.wire.pending==pending &&
                left.calls==staged+(delivered?"C":"") && left.live==(delivered?2u:0u) &&
                (delivered ? left.exchange->received_row()==(extended?602u:0u) : !left.exchange->received_row()),
                "Back flushed an offer, discarded a delivered reply or committed twice");
    }
}

int Run() {
    CheckSeats();
    CheckBackAtReady(false);
    CheckBackAtReady(true);
    Pair(false);
    Pair(true);
    const auto card=FrameFor(4,Card(2));
    const auto note=FrameFor(5,Note(2,Card(1),limit));
    Require(note.size()==RoomMeetingChannel::max_message,"Missing maximum length supplement");
    const Frame receipt{2},ready{3};
    unsigned rejected=0;
    const auto reject=[&](Frames input,const char* calls,unsigned blocked=0,bool extended=true,
                          std::size_t length=limit) {
        Owner owner(1);
        owner.wire.inbox=std::move(input);
        owner.wire.blocked=blocked;
        owner.length=length;
        owner.Open(extended);
        for(unsigned i=0;i<12;++i) owner.exchange->Poll();
        Require(owner.exchange->state()==State::failed && !owner.live && !owner.exchange->received_row() &&
                owner.calls==calls,"Bad record sequence was accepted or repeated a callback");
        if(!owner.staged) for(const auto& frame:owner.wire.sent)
            Require(frame.front()!=2 && frame.front()!=3,"Rejected data received an acknowledgement");
        if(owner.calls.empty())
            Require(owner.wire.sent==Frames{FrameFor(extended?4:1,Card(1))},"Mixed protocols disclosed a supplement");
        ++rejected;
    };
    reject({FrameFor(1,Card(2))},"");
    reject({card},"",0,false);
    reject({note},"");
    reject({Frame{}},"");
    reject({FrameFor(4,Card(1))},"P");
    reject({card,card},"PO");
    reject({card,receipt},"PO");
    reject({card,Frame{5}},"PO");
    auto truncated=note;
    truncated.pop_back();
    reject({card,truncated},"PO");
    auto trailing=FrameFor(5,Card(2));
    trailing.push_back(0);
    reject({card,trailing},"PO");
    reject({card,FrameFor(5,Note(2,Card(1),limit+1))},"PO");
    reject({card},"PO",0,true,limit+1);
    reject({card,FrameFor(5,Note(2,Card(2),limit))},"POA");
    reject({card,note,note},"POA");
    reject({card,note,ready},"POA");
    reject({card,note,Frame{2,0}},"POA");
    reject({card,note,receipt,receipt},"POA");
    reject({card,note,receipt,ready,ready},"POA");
    reject({card,note},"PO",4);
    reject({card,note,receipt},"POA",5);
    reject({card,note,receipt,ready},"POA",2);
    for(bool cancel:{false,true}) {
        Owner owner(1);
        owner.wire.inbox={card,note,receipt,ready};
        owner.wire.blocked=3;
        owner.Open(true);
        for(unsigned i=0;i<10;++i) owner.exchange->Poll();
        Require(owner.exchange->state()==State::exchanging && owner.staged==2,
                "Missing prepared supplement before cancellation");
        if(cancel) owner.exchange.reset();
        else {
            owner.wire.connection=MeetingConnection::disconnected;
            Require(owner.exchange->Poll()==State::failed,"Lost connection accepted a pending commit");
        }
        Require(owner.calls=="POA" && !owner.live,"Cancellation published a prepared supplement");
    }
    std::cout<<"Record exchange legacy 1 extended 1 rejected "<<rejected
             <<" cancelled 1 disconnected 1 maximum "<<note.size()<<std::endl;
    return 0;
}
} // namespace record_stage_checks

int CheckRecordStages() {
    return record_stage_checks::Run();
}
