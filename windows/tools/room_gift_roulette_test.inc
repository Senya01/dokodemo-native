// Include after room_mail_forms_test.inc. The enclosing translation unit
// provides gameplay/room_record_exchange.h, Check and mail_forms::Side.
namespace gift_roulette_test {
using namespace gameplay;
using Bytes=std::vector<std::uint8_t>;

template<class Function>
void Reject(Function action,const char* message) {
    try { action(); } catch(const std::logic_error&) { return; }
    throw std::runtime_error(message);
}

Bytes Render(const RoomGiftRouletteRenderer& renderer,const recovered::PackageView& font,
             const RoomGiftRoulette& wheel) {
    constexpr unsigned pad=64,stride=512*4,height=272;
    Bytes image(2*pad+stride*height,0xa5);
    Check(renderer.Draw(wheel,font,image,pad),"PRESENT failed to draw");
    for(unsigned i=0;i<pad;++i)
        Check(image[i]==0xa5 && image[image.size()-1-i]==0xa5,"PRESENT changed an adjacent buffer");
    for(unsigned y=0;y<height;++y) for(unsigned x=480*4;x<stride;++x)
        Check(image[pad+y*stride+x]==0xa5,"PRESENT overran the visible row");
    return image;
}

void Motion(unsigned seat,const RoomGiftRouletteRenderer& renderer,const recovered::PackageView& font) {
    // Independent checkpoints from the single-precision 4379C update.
    const unsigned target=1-seat,ticks=target?232:239;
    const RoomGiftRoulette::Labels labels{"BLUE","RED"};
    RoomGiftRoulette wheel(labels,seat,3,"PLAYER","PET");
    std::vector<RoomSound> cues;
    Check(!wheel.Advance(cues) && !wheel.ticks() && wheel.target()==-1 && cues.empty(),
          "GAME56 started before GAME57");
    Reject([&]{wheel.Start(seat);},"Roulette accepted the sender's own seat");
    auto other=labels;
    other[target]="OTHER";
    const auto still=Render(renderer,font,wheel);
    Check(still!=Render(renderer,font,RoomGiftRoulette(other,seat,3,"PLAYER","PET")),
          "The other participant's gift label was invisible");
    wheel.Start(target);
    Reject([&]{wheel.Start(target);},"Roulette started twice");
    unsigned clicks=0,last=0;
    for(unsigned t=1;t<=ticks;++t) {
        cues.clear();
        const bool finished=wheel.Advance(cues);
        Check(finished==(t==ticks) && wheel.complete()==finished && wheel.ticks()==t,
              "Wrong roulette completion update");
        if(t==11) Check(wheel.position()==40,"Wrong gift acceleration");
        if(t==45) Check(wheel.position()==559,"Wrong gift cruise");
        if(t==54 || t==90 || t==126) Check(wheel.position()==19,"Wrong gift lap");
        if(t==131) Check(wheel.position()==(target?114:119),"Wrong gift braking");
        if(t==214) Check(wheel.position()==(target?400:485),"Wrong final approach");
        if(t==45) Check(still!=Render(renderer,font,wheel),"PRESENT did not move");
        if(!cues.empty()) {
            const auto& cue=cues.front();
            Check(cues.size()==1 && cue.volume==128 && !cue.scaled,"Repeated or scaled gift cue");
            if(finished) Check(cue.bank==3 && cue.group==4 && cue.sequence==12,"Missing actor stop cue");
            else {
                Check(cue.bank==5 && cue.group==1 && cue.sequence==4,"Wrong gift tick cue");
                if(!clicks) Check(t==1,"Missing first gift tick");
                ++clicks;
                last=t;
            }
        } else Check(!finished,"Silent gift stop");
    }
    Check(clicks==(target?84u:86u) && last==(target?228u:226u) &&
          wheel.position()==(target?450:540) && wheel.degrees()==(target?225u:270u),
          "Wrong gift tick count or final sector");
    cues.clear();
    for(unsigned i=0;i<11;++i) Check(!wheel.Advance(cues),"Repeated event 36");
    const auto stars=Render(renderer,font,wheel);
    for(unsigned i=0;i<100;++i) Check(!wheel.Advance(cues),"Repeated event after stop");
    Check(wheel.ticks()==ticks && cues.empty() && wheel.celebration()==24 &&
          stars!=Render(renderer,font,wheel),"Gift celebration did not end cleanly");
}

// Only the byte transport is in memory. The two real record owners must
// decode one another's offers and finish both receipt and approval phases.
struct Link {
    std::array<std::vector<Bytes>,2> inbox;
};
class End final : public RoomMeetingChannel {
public:
    End(Link& link,unsigned seat) : link_(link),seat_(seat) {}
    MeetingConnection Poll() override { return MeetingConnection::connected; }
    bool FirstParticipant() const override { return seat_==0; }
    bool HasPendingOutput() const override { return false; }
    bool Send(const Bytes& message) override {
        link_.inbox[1-seat_].push_back(message);
        return true;
    }
    std::optional<Bytes> Receive() override {
        auto& pending=link_.inbox[seat_];
        if(pending.empty()) return {};
        auto packet=std::move(pending.front());
        pending.erase(pending.begin());
        return packet;
    }
private:
    Link& link_;
    unsigned seat_;
};

struct Participant {
    mail_forms::Side owner;
    std::optional<RoomInventory> accepted;
    std::optional<RoomRecordExchange> records;
    const unsigned seat,offered;
    unsigned receipts=0;
    RoomInventoryItem original;

    Participant(const std::filesystem::path& media,const recovered::PackageView& font,
                unsigned actor,Link& link,unsigned index)
        : owner(media,font,actor,index!=0),seat(index),offered(index?3:0) {
        auto& bag=owner.bag;
        auto& talk=owner.talk;
        if(!seat) {
            Check(bag.AwardGift(actor,0,"POKE",2026,11,19)==0,"No stored gift");
        } else {
            // Use an actual catalogue gift with a gap before its storage row.
            auto source=bag;
            Check(source.AwardGift(actor,3,"POKE",2026,11,19)==0,"No stored gift with gap");
            const auto& item=*source.slot_item(0);
            bag.StoreOutingGift(int(offered),unsigned(item.id),item.fields[3]&0x0fffffffu,0x261119,
                                item.name,item.description);
        }
        original=*bag.slot_item(int(offered));
        Check(talk.BeginFriendsExchange(9,bag),"Present exchange unavailable");
        owner.Ask(5,1);
        for(unsigned i=0;i<8000 && !talk.meeting_request();++i) {
            Check(!talk.finished() && !talk.answer_interactive(),"Missing gift handoff");
            owner.Tick();
        }
        const auto place=talk.meeting_request();
        Check(place && place->mode==MeetingMode::gifts && !place->venue &&
              bag.ExchangeableGifts()==std::vector<unsigned>{offered},"Wrong gift venue or choices");
        records.emplace(std::make_unique<End>(link,seat),bag.OfferGift(offered),
            [this](const KscSaveValue& offer) {
                if(accepted) return false;
                accepted=owner.bag.WithGiftSwap(offered,offer,0x261119);
                return true;
            },
            [this](const KscSaveValue&) { ++receipts; return owner.bag.GiftDestination(offered); });
    }

    void Poll() {
        const auto state=records->Poll();
        Check(state!=RecordExchangeState::failed,"Gift record handshake failed");
        const bool ready=state==RecordExchangeState::complete;
        Check(records->first_participant().has_value()==ready && receipts==unsigned(ready) &&
              !owner.talk.gift_roulette() && owner.bag.slot_item(int(offered)) &&
              owner.bag.slot_item(int(offered))->fields==original.fields,
              "Gift escaped the approval barrier");
    }
};

// The first and last announcement PCs on each side of event 36, by script.
struct Announcements { unsigned before,ready,after,last; };
constexpr Announcements messages[]{
    {0x8a2e9,0x8a315,0x8a337,0x8a337},
    {0x681dc,0x68213,0x68238,0x68238},
    {0x6410f,0x64148,0x64175,0x64186},
    {0x6832d,0x6835b,0x68381,0x68381},
    {0x68104,0x6813e,0x6816f,0x6816f}
};

void Present(Participant& side,const Participant& peer,const RoomGiftRouletteRenderer& renderer) {
    auto& owner=side.owner;
    auto& talk=owner.talk;
    const auto& expected=messages[owner.actor];
    const auto seat=side.seat;
    const auto source=side.records->first_participant();
    const auto row=side.records->received_row();
    Check(source && *source==(seat==0) && row && *row==0 && side.accepted && side.accepted->slot_item(0) &&
          side.accepted->slot_item(0)->id==peer.original.id,"Mismatched gift approval");
    owner.messages.clear();
    const auto said=[&](unsigned pc) {
        const auto it=owner.messages.find(pc);
        return it!=owner.messages.end() && !it->second.empty();
    };
    talk.BeginGiftRoulette(side.offered,*side.accepted,*source);
    Reject([&]{talk.BeginGiftRoulette(side.offered,*side.accepted,*source);},"Repeated gift admission");
    unsigned events=0,stopped=0,frame=0;
    bool opened=false,spinning=false;
    for(;frame<8000 && !talk.gift_roulette_returned();++frame) {
        std::vector<RoomSound> cues;
        if(talk.AdvanceGiftRoulette(cues)) {
            ++events;
            stopped=frame;
            Check(spinning && cues.size()==1 && cues[0].bank==owner.actor &&
                  cues[0].group==4 && cues[0].sequence==12,"Missing actual actor stop sound");
        }
        owner.Tick();
        const auto* wheel=talk.gift_roulette();
        Check(wheel && talk.meeting_request() && talk.busy_for_room_input() && !talk.finished() &&
              !talk.answer_interactive() && owner.bag.slot_item(int(side.offered)) &&
              owner.bag.slot_item(int(side.offered))->fields==side.original.fields,
              "Gift presentation escaped or changed a live row");
        if(!opened) {
            Check(wheel->local()==seat && wheel->actor()==owner.actor && wheel->target()==-1 &&
                  wheel->player()==(seat?"MINA":"NANA") && wheel->nickname()=="POKE" &&
                  wheel->labels()[seat]==side.original.name && wheel->labels()[1-seat]==peer.original.name,
                  "GAME56 assigned incorrect labels or identity");
            for(unsigned k=2;k<8;++k) Check(wheel->labels()[k].empty(),"Spurious player gift");
            Render(renderer,owner.font,*wheel);
            opened=true;
        }
        if(!spinning && wheel->target()>=0) {
            Check(said(expected.before) && said(expected.ready) && !wheel->ticks() &&
                  wheel->target()==int(1-seat),"GAME57 skipped the opening lines or chose the wrong seat");
            Reject([&]{talk.FinishPeerMeeting(false);},"Cancellation escaped the gift event wait");
            spinning=true;
        }
        Check(wheel->complete()==(events==1),"Gift event 36 disagrees with the wheel");
        if(!events || frame-stopped<60)
            Check(!said(expected.after) && !said(expected.last),"Gift reply bypassed event 36 or its delay");
    }
    const auto* wheel=talk.gift_roulette();
    Check(opened && spinning && events==1 && wheel && wheel->ticks()==(seat?239u:232u) &&
          talk.gift_roulette_returned() && frame-stopped>=90 &&
          said(expected.after) && said(expected.last),"Incomplete gift result announcement");
    Render(renderer,owner.font,*wheel);
    Reject([&]{talk.FinishPeerMeeting(false);},"Approved gift cancelled after the ceremony");
    // Match the room's second date read at 8C9F4, including a midnight change.
    owner.bag=owner.bag.WithGiftSwap(side.offered,side.accepted->OfferGift(*row),0x261120);
    talk.FinishPeerMeeting(true);
    for(unsigned i=0;i<8000 && !talk.finished();++i) owner.Tick();
    const auto* item=owner.bag.slot_item(0);
    Check(talk.finished() && talk.ordinary_source_return() && talk.counted_contact() &&
          talk.friends_reset_contact_timer() && !talk.gift_roulette() && !talk.meeting_request() &&
          !talk.TakeCardInterviewReturn() && item && item->id==peer.original.id &&
          item->name==peer.original.name && item->description==peer.original.description &&
          item->fields[3]==peer.original.fields[3] && item->fields[4]==0x20261120u &&
          !item->fields[6] && !item->fields[7] && owner.bag.ExchangeableGifts()==std::vector<unsigned>{0},
          "Gift owner or meeting cleanup mismatch");
    std::cout<<"Gift roulette actor="<<owner.actor<<" seat="<<seat<<" target="<<(1-seat)
             <<" ticks="<<(seat?239:232)<<" event36="<<events<<" offered="<<side.offered
             <<" slot="<<*row<<" received="<<item->id
             <<" returned=1\n";
}
} // namespace gift_roulette_test

void CheckGiftRoulette(const std::filesystem::path& media,const recovered::PackageView& font) {
    using namespace gift_roulette_test;
    RoomGiftRouletteRenderer renderer;
    std::string error;
    if(!renderer.Load(media.parent_path()/"inventory",error)) throw std::runtime_error(error);
    Check(renderer.fov()==13 && renderer.speaker_pose()==std::array<float,3>{900,0,-6},
          "Wrong gift camera angle or ASC 272 position");
    constexpr float heights[]{950,1050,880,1050,950};
    for(unsigned actor=0;actor<5;++actor)
        Check(renderer.camera(actor)==std::array<float,3>{0,-6500,heights[actor]},
              "Incorrect gift camera preset for actor");
    Reject([]{RoomGiftRoulette({"ONE"},0,0,"","");},"Missing peer gift accepted");
    Reject([]{RoomGiftRoulette({"ONE","TWO","EXTRA"},0,0,"","");},"Unexpected third gift accepted");
    Motion(0,renderer,font);
    Motion(1,renderer,font);
    for(unsigned actor=0;actor<5;++actor) {
        Link link;
        auto a=std::make_unique<Participant>(media,font,actor,link,0);
        auto b=std::make_unique<Participant>(media,font,(actor+1)%5,link,1);
        Check(a->original.id!=b->original.id && a->original.name!=b->original.name,
              "Gift comparison requires distinct gifts");
        for(unsigned i=0;i<12 && (!a->receipts || !b->receipts);++i) {
            a->Poll();
            b->Poll();
        }
        Check(a->receipts==1 && b->receipts==1 && link.inbox[0].empty() && link.inbox[1].empty(),
              "Incomplete two-party approval");
        Present(*a,*b,renderer);
        Present(*b,*a,renderer);
    }
}
