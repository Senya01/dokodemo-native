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
    bool pending=false,hold=false;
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
    bool FirstParticipant() const override { return true; }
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
            [this](const KscSaveValue& peer) {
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
int Run() {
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
