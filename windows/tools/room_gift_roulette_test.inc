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

void Press(RoomInventory& bag,unsigned key) {
    bag.Step(key);
    bag.Step(0);
}

template<class Predicate>
void WaitForBag(RoomInventory& bag,Predicate ready) {
    for(unsigned i=0;i<60 && !ready();++i) bag.Step(0);
    Check(ready(),"No inventory control after animation");
}

void MarkOffer(RoomInventory& bag,unsigned slot) {
    bag.Open(int(slot),0);
    bag.Step(0);
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.actions_ready();});
    Press(bag,0x40);
    Press(bag,0x40);
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.requested_action()==15;});
    Check(bag.action_item() && bag.action_item()->slot==int(slot),"Missing exchange mark target");
    bag.CompleteAction();
    Press(bag,0x4000);
    Check(bag.closed() && bag.slot_item(int(slot))->category==2 && !bag.TakeGiftEvent(),
          "Ordinary bag emitted a gift selection");
    bag.TakeEffects();
}

void OpenView(mail_forms::Side& owner,int expected) {
    auto& talk=owner.talk;
    auto& bag=owner.bag;
    owner.Tick();
    Check(talk.meeting_request() && talk.gift_view_requested()==expected && !talk.gift_roulette() &&
          !talk.gift_offer() && !talk.gift_view_returned() && talk.busy_for_room_input(),
          "Wrong GAME67 argument or owner");
    const unsigned held=expected<0?0x2000:0x4000;
    bag.OpenGift(*talk.gift_view_requested(),held);
    bag.Step(held,false);
    Check(bag.opening() && bag.TakeEffects()==std::vector<unsigned>{12},"Missing GAME67 opening");
    bag.Step(held);
    bag.Step(held);
    bag.Step(0);
    Check(bag.list_ready() && !bag.TakeGiftEvent() && !bag.requested_action(),"Held input escaped GAME67");
    Reject([&]{talk.FinishGiftView();},"Accepted an unfinished inventory event");
    Reject([&]{talk.FinishPeerMeeting(true);},"Ended an active inventory wait");
    // Run the script's one-tick wait again while its selection is still NIL.
    owner.Tick();
    Check(talk.gift_view_requested()==expected && !talk.gift_offer() && !talk.gift_view_returned(),
          "A missing event was treated as a selection");
}

void ReturnView(mail_forms::Side& owner,int expected) {
    auto& talk=owner.talk;
    auto& bag=owner.bag;
    Check(bag.closing() && !bag.requested_action(),"Inventory stayed active after gift decision");
    bag.Step(0,false);
    Reject([&]{talk.FinishGiftView();},"Released a covered inventory");
    bag.Step(0);
    const auto event=talk.FinishGiftView();
    Check(event.id==35 && event.argument==expected && !bag.TakeGiftEvent() && !talk.gift_view_requested(),
          "Missing, repeated or wrong inventory event");
    Reject([&]{talk.FinishGiftView();},"Inventory callback restarted");
    owner.Tick();
    Check(!talk.gift_offer() && !talk.gift_view_returned(),"Inventory callback skipped its KSC return");
    owner.Tick();
    if(expected>=0) {
        Check(talk.gift_opening() && !talk.gift_offer() && !talk.actor_command(),
              "Gift link opened before the speaker was ready");
        owner.Tick();
        Check(talk.gift_opening() && !talk.gift_offer(),"Gift escaped a missing event 32");
        talk.SignalGiftOpening();
        Reject([&]{talk.SignalGiftOpening();},"Repeated PRESENT opening");
        owner.Tick();
        Check(!talk.gift_opening() && talk.actor_command()==272 && !talk.gift_roulette(),
              "Missing ASC272 after event 32");
    }
    Check(expected<0 ? talk.gift_view_returned() : talk.gift_offer()==unsigned(expected),
          "KSC did not consume inventory event 35");
}

void ChooseOffer(mail_forms::Side& owner,unsigned offered,bool marked) {
    auto& talk=owner.talk;
    auto& bag=owner.bag;
    const auto initial=EncodeKscSaveGraph(bag.SaveTable().children.front());
    talk.BeginGiftOffer();
    Reject([&]{talk.BeginGiftOffer();},"Repeated GAME67 admission");
    OpenView(owner,-1);
    Check(bag.offering() && bag.filter()==4 && bag.count()==unsigned(marked) && bag.action_count()==2 &&
          !bag.VisibleActionLabel(0).empty() && bag.VisibleActionLabel(1)==RoomInventory::ActionLabel(4) &&
          bag.VisibleActionLabel(2).empty(),"Wrong offer tab or SELECT controls");
    Press(bag,0x4000);
    if(!marked) {
        Press(bag,0x2000);
        Check(bag.list_ready() && !bag.TakeGiftEvent(),"Selected an empty offer tab");
        Press(bag,0x80);
    }
    Check(bag.list_ready() && bag.count()==1 && bag.selected_item()->slot==int(offered),
          "Lost the selected gift storage index");
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.actions_ready();});
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.active_confirmation()==0;});
    Check(bag.active_discard_choice()<0,"Gift offer used the discard action");
    Press(bag,0x20);
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.actions_ready();});
    Check(!bag.action_cursor() && !bag.TakeGiftEvent(),"Declined offer moved the cursor or posted event 35");
    if(marked) {
        // The marked outing item is in a nonzero storage slot. Carry L and
        // Right through both opening clips, then add a fresh Circle.
        constexpr unsigned held=0x100|0x20, confirm=0x2000;
        bag.Step(held|confirm);
        for(unsigned n=0;n<21;++n) bag.Step(held);
        Check(bag.active_confirmation()==0,"Gift offer did not open on Yes");
        bag.Step(held|confirm);
        Check(bag.active_confirmation()==1 && bag.active_discard_choice()<0,
              "A repeat accepted the offer instead of moving to No");
        bag.Step(0);
        Press(bag,confirm);
        WaitForBag(bag,[&]{return bag.actions_ready();});
        Check(!bag.action_cursor() && bag.selected_item() && bag.selected_item()->slot==int(offered) &&
              !bag.TakeGiftEvent() && !talk.gift_offer(),"Held decline leaked a gift or lost its slot");
    }
    Press(bag,0x40);
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.list_ready();});
    Check(!bag.TakeGiftEvent() && !talk.gift_offer(),"Back command confirmed an offer");
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.actions_ready();});
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.active_confirmation()==0;});
    bag.TakeEffects();
    Press(bag,0x2000);
    WaitForBag(bag,[&]{return bag.closing();});
    Check(bag.TakeEffects()==std::vector<unsigned>{4,11,12},"Wrong offer or close cues");
    ReturnView(owner,int(offered));
    Check(EncodeKscSaveGraph(bag.SaveTable().children.front())==initial,"Selection consumed a gift");
}

void GiftNames() {
    // No ID, ID zero and the last 28-bit ID must all survive the wire.
    for(const GiftSender who : {GiftSender{"MINA",{}},GiftSender{"NANA",0},
                                GiftSender{"\x82\xc8",0x0fffffffu}}) {
        const auto output=who.Record();
        Check(output.children.size()==2 && output.children[0].text==who.name &&
              output.children[1].word==(who.id?(0x20000000u|*who.id):0u),"Wrong gift disclosure");
        const auto bytes=EncodeKscSaveGraph(output);
        std::size_t used=0;
        const auto value=GiftSender::Read(DecodeKscSaveGraph(bytes.data(),bytes.size(),used));
        Check(used==bytes.size() && value.id==who.id && value.name==who.name,"Gift identity round trip");
    }
    const GiftSender local{"LOCAL",0};
    Reject([]{GiftSender{"",0}.Record();},"Empty sender name");
    Reject([]{GiftSender{"MINA",0x10000000u}.Record();},"ID exceeds 28 bits");
    const auto altered=[&](auto change) {
        auto body=local.Record();
        change(body);
        Reject([&]{GiftSender::Read(body);},"Malformed gift sender");
    };
    altered([](auto& r){r.children.push_back({});});
    altered([](auto& r){r.children[0].text="\x82";});
    altered([](auto& r){r.children[0].text="   ";});
    altered([](auto& r){r.children[1].word=0x30000000u;});
    altered([](auto& r){r.children[1].children.push_back({});});
    std::optional<GiftSender> peer;
    const auto form=GiftNameExchange(local,peer);
    Check(!form.accept({},local.Record()) && !peer,"Own ID accepted as a gift partner");
    const GiftSender other{"MINA",1};
    Check(form.accept({},other.Record()) && peer && peer->name==other.name &&
          !form.accept({},other.Record()),"Duplicate gift sender admitted");
    Reject([&]{GiftNameExchange(local,peer);},"Reused preceding gift sender");
}

enum class History { unknown, plain, alias, renamed, other_id, anonymous, mixed };
constexpr const char* history_names[]{"new","known","alias","renamed","different","absent","single"};

std::optional<std::uint32_t> Identity(History history,unsigned seat,std::uint32_t issued) {
    if(history==History::anonymous || (history==History::mixed && seat)) return {};
    if(history==History::mixed || history==History::alias) return seat?0x0fffffffu:0u;
    return issued;
}

struct Participant {
    mail_forms::Side owner;
    std::optional<RoomInventory> accepted;
    std::optional<RoomRecordExchange> records;
    const unsigned seat,offered,destination;
    std::optional<GiftSender> sender;
    std::optional<std::uint32_t> identity;
    unsigned receipts=0;
    RoomInventoryItem original;
    std::shared_ptr<const RoomScriptVisits> trace;

    Participant(const std::filesystem::path& media,const recovered::PackageView& font,
                unsigned actor,Link& link,unsigned index,History history,bool occupied)
        : owner(media,font,actor,index!=0),seat(index),offered(index?3:unsigned(occupied)),
          destination(unsigned(occupied)) {
        identity=Identity(history,seat,owner.id);
        auto& bag=owner.bag;
        auto& talk=owner.talk;
        if(!offered) {
            Check(bag.AwardGift(actor,0,"POKE",2026,11,19)==0,"No stored gift");
        } else {
            // Use an actual catalogue gift with a gap before its storage row.
            auto source=bag;
            Check(source.AwardGift(actor,seat?3:0,"POKE",2026,11,19)==0,"No stored gift with gap");
            const auto& item=*source.slot_item(0);
            bag.StoreOutingGift(int(offered),unsigned(item.id),item.fields[3]&0x0fffffffu,0x261119,
                                item.name,item.description);
        }
        if(occupied) {
            Check(bag.AwardGift(actor,2,"POKE",2026,11,18)==0,"Missing unrelated item");
            bag.SetPlacementWord(0,7,0x20000000u);
        }
        if(seat) MarkOffer(bag,offered);
        original=*bag.slot_item(int(offered));
        trace=talk_sweep::Track(talk,true);
        Check(talk.BeginFriendsExchange(9,bag),"Present exchange unavailable");
        owner.Ask(5,1);
        for(unsigned i=0;i<8000 && !talk.meeting_request();++i) {
            Check(!talk.finished() && !talk.answer_interactive(),"Missing gift handoff");
            owner.Tick();
        }
        const auto place=talk.meeting_request();
        Check(place && place->mode==MeetingMode::gifts && !place->venue &&
              bag.ExchangeableGifts()==std::vector<unsigned>{offered},"Wrong gift venue or choices");
        Reject([&]{talk.BeginGiftRoulette(offered,bag,!seat);},"Bypassed GAME67 offer selection");
        ChooseOffer(owner,offered,seat!=0);
        Reject([&]{talk.FinishPeerMeeting(true);},"Selection substituted for two-party consent");
        records.emplace(std::make_unique<End>(link,seat),bag.OfferGift(*talk.gift_offer()),
            [this](const KscSaveValue& offer) {
                if(accepted) return false;
                accepted=owner.bag.WithGiftSwap(offered,offer,0x261119);
                return true;
            },
            [this](const KscSaveValue&) { ++receipts; return owner.bag.GiftDestination(offered); },
            GiftNameExchange({seat?"MINA":"NANA",identity},sender));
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

// Attach the two speech procedures to the participant that saw them.
// Local link setup and host-side inventory work do not add script commands.
struct PriorCard {
    unsigned row=0;
    bool same_name=false;
    std::string display;
    std::array<KscSaveValue,3> rows;
};

PriorCard Remember(Participant& side,const Participant& peer,History history) {
    auto& local=side.owner.talk;
    auto& words=local.vocabulary();
    const auto& remote=peer.owner.talk.vocabulary();
    Check(side.sender && side.sender->id==peer.identity,"Gift speaker mismatch");
    PriorCard result;
    result.display="\x16"+side.sender->name+"\x16\x82\xb3\x82\xf1";
    local.SetCalendarMinute(14140030);
    const bool second=history==History::alias || history==History::renamed;
    if(second || history==History::other_id || history==History::anonymous ||
       (history==History::mixed && !peer.identity)) {
        // Put a card with the right spelling but a different identity first.
        const auto id=peer.identity ? 1234u : 0u;
        Check(words.ReceiveFriendCard(remote.OfferFriendCard(false,id))==601,"Could not record namesake");
        words.WriteText(601,13,"OTHER");
    }
    if(history==History::plain || second || (history==History::mixed && peer.identity)) {
        result.row=second?602:601;
        Check(words.ReceiveFriendCard(remote.OfferFriendCard(false,peer.identity.value()))==result.row &&
              words.FieldInt(result.row,20)==1 && words.FieldInt(result.row,6)==14140030,
              "Could not welcome the gift sender");
        if(second) words.WriteText(result.row,13,"BUDDY");
        if(history==History::renamed) words.WriteText(result.row,1,"BEFORE");
        else {
            result.same_name=true;
            result.display=second ? std::string("BUDDY") : side.sender->name+"\x82\xb3\x82\xf1";
        }
    }
    local.SetCalendarMinute(14140080);
    for(unsigned n=0;n<3;++n) {
        auto record=words.FriendCard(600+n);
        if(600+n==result.row) {
            auto& fields=record.children;
            ++fields.at(20).word;
            fields.at(5).word=fields.at(6).word=0x20000000u|14140080u;
        }
        result.rows[n]=std::move(record);
    }
    return result;
}

void CheckCards(const RoomVocabulary& words,const PriorCard& prior,bool farewell) {
    for(unsigned n=0;n<3;++n) {
        auto expected=prior.rows[n];
        // The shared farewell calls 0FD1 before selecting a word, including
        // a tagged zero in a vacant row. The viewer itself does not.
        if(farewell) {
            auto& flag=expected.children.at(11).word;
            flag=0x20000000u|(flag&0x0ffffffdu);
            // A successful word draw clears the temporary match marks in all rows.
            expected.children.at(17).word=0x20000000u;
        }
        const auto actual=words.FriendCard(600+n);
        if(EncodeKscSaveGraph(expected)==EncodeKscSaveGraph(actual)) continue;
        for(unsigned j=0;j<30;++j) {
            const auto& a=expected.children.at(j);
            const auto& b=actual.children.at(j);
            if(a.word!=b.word || a.text!=b.text)
                throw std::runtime_error(std::string(farewell?"Farewell":"Gift")+" card "+
                   std::to_string(600+n)+" field "+std::to_string(j)+" differs");
        }
        Check(false,"Gift changed the notebook row shape");
    }
}

void CheckPresentation(const Participant& side,const PriorCard& card,unsigned answer,ObservedProgram& seen) {
    const auto actor=side.owner.actor;
    const auto& frames=side.trace->program;
    const auto& speech=messages[actor];
    const unsigned show=friends_routes[actor].GiftShow();
    using Outcome=RoomScriptVisits::Outcome;
    constexpr unsigned results[]{0x8a32f,0x68230,0x64164,0x68379,0x6815a};
    auto cursor=frames.begin();
    const auto next=[&](unsigned site,unsigned op) {
        while(cursor!=frames.end() && cursor->site!=site) ++cursor;
        if(cursor==frames.end() || cursor->opcode!=op)
            throw std::runtime_error("Missing gift instruction "+std::to_string(site));
        return cursor++;
    };
    const auto announcement=[&](unsigned call,unsigned entry,unsigned first,unsigned last) {
        const auto start=next(call,0x21);
        Check(start->outcome==Outcome::target_frame && cursor!=frames.end() &&
              cursor->site==entry && cursor->opcode==0x30,"Gift announcement did not enter the local script");
        next(first,0x48);
        if(first!=last) next(last,0x48);
        const auto end=next(call+4,0x80);
        Check((end-1)->opcode==0x31,"Missing return from gift announcement");
    };
    next(show+5,0x8b);
    announcement(show+8,speech.before-8,speech.before,speech.ready);
    next(show+20,0x8b);
    next(show+29,0x21);
    next(show+35,0x44);
    announcement(show+36,results[actor],speech.after,speech.last);
    next(show+42,0x44);
    const auto& route=friends_routes[actor];
    const unsigned receipt=route.GiftReceipt(),report=route.GiftReport();
    next(receipt-0x40,0x91);
    next(receipt-0x19,0x20);
    next(route.GiftFind()+0xd0+(card.same_name?0x2e:0x36),card.same_name?0x20:0x8e);
    next(receipt-4,0x21);
    next(route.GiftVisits()+0xa,0x94);
    if(card.row) {
        next(route.GiftVisits()+0x59,0x51);
        next(route.GiftVisits()+0x6c,0x51);
        next(route.GiftVisits()+0x7f,0x51);
    }
    next(receipt+3,0x20);
    next(receipt+8,0x95);
    next(receipt+14,0x21);
    next(route.close_link+5,0x20);
    next(route.close_link+0xa,0x8b);
    next(route.close_link+0x10,0x20);
    next(route.close_link+0x17,0x44);
    next(route.close_link+0x18,0x31);
    next(receipt+0x1b,0x20);
    next(report,0x30);
    next(report+0xb,0xf4);
    next(report+0x16,0x20);
    next(report+0x23,0x8b);
    next(report+(answer==1?0x2e:0x36),0x21);
    next(report+0x40,0x20);
    const auto matched=next(report+0x4d,0x11);
    Check(matched->outcome==(card.row?Outcome::fallthrough:Outcome::jump),"Wrong partner handoff");
    if(card.row) next(report+0x57,0x51);
    next(report+0x58,0x31);
    next(receipt+0x20,0x31);
    next(route.meeting+0x1c8,0x1a);
    RecordProgram(seen,*side.trace);
}

void Present(Participant& side,const Participant& peer,const RoomGiftRouletteRenderer& renderer,
             History history,unsigned answer,ObservedProgram& seen) {
    const auto prior=Remember(side,peer,history);
    const auto sample=answer==side.seat+1 && (history==History::unknown ||
                      (history==History::plain && (side.seat ? peer.owner.actor : side.owner.actor)==0));
    auto& owner=side.owner;
    auto& talk=owner.talk;
    const auto& expected=messages[owner.actor];
    const auto seat=side.seat;
    const auto source=side.records->first_participant();
    const auto row=side.records->received_row();
    Check(source && *source==(seat==0) && row && *row==side.destination && side.accepted &&
          side.accepted->slot_item(int(*row)) && side.accepted->slot_item(int(*row))->id==peer.original.id,
          "Mismatched gift approval");
    const auto unrelated=EncodeKscSaveGraph(owner.bag.SaveRow(0).children.front());
    owner.messages.clear();
    const auto said=[&](unsigned pc) {
        const auto it=owner.messages.find(pc);
        return it!=owner.messages.end() && !it->second.empty();
    };
    Reject([&]{talk.BeginGiftRoulette(side.offered+1,*side.accepted,*source);},"Changed the accepted gift slot");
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
    Reject([&]{talk.FinishPeerMeeting(true);},"Skipped the received gift view");
    Reject([&]{talk.ReceiveGift(*side.accepted,*row+1,0x261120,*side.sender,side.identity);},"Wrong incoming slot accepted");
    talk.ReceiveGift(*side.accepted,*row,0x261120,*side.sender,side.identity);
    Reject([&]{talk.ReceiveGift(*side.accepted,*row,0x261120,*side.sender,side.identity);},"Duplicate incoming gift");
    OpenView(owner,int(*row));
    auto& bag=owner.bag;
    Check(bag.viewing_gift() && bag.filter()==1 && bag.count()==1+side.destination &&
          !bag.action_count() && bag.selected_item() && bag.selected_item()->slot==int(*row) &&
          bag.selected_item()->id==peer.original.id && bag.selected_item()->name==peer.original.name &&
          bag.selected_item()->fields[4]==0x20261120u,"GAME67 did not focus the committed receipt");
    if(*row) {
        Check(EncodeKscSaveGraph(bag.SaveRow(0).children.front())==unrelated,"A placed gift changed");
        Press(bag,0x10);
        Check(bag.selected_item()->slot==0 && bag.selected_item()->category==0,"Receipt lost the bag list");
        bag.TakeEffects();
    }
    Press(bag,0x2000);
    for(unsigned tick=0;tick<120;++tick) bag.Step(0);
    Check(bag.list_ready() && !bag.actions_visible() && !bag.TakeGiftEvent() && bag.TakeEffects().empty() &&
          !talk.gift_view_returned(),"Receipt opened a command or closed without Cross");
    bag.Step(0x4000);
    Check(bag.TakeEffects()==std::vector<unsigned>{5,12},"Wrong receipt close cues");
    ReturnView(owner,-1);
    Reject([&]{talk.FinishPeerMeeting(false);},"Receipt dismissal reversed the exchange");
    talk.FinishPeerMeeting(true);
    Reject([&]{talk.FinishPeerMeeting(true);},"Repeated gift report");
    const auto& words=talk.vocabulary();
    if(prior.row) {
        Check(words.FieldInt(prior.row,20)==2 && words.FieldInt(prior.row,6)==14140080 &&
              words.FieldInt(prior.row,5)==14140080,"Gift visit was not counted exactly once");
    }
    CheckCards(words,prior,false);
    Check(owner.asks==1,"Expected only the venue before the gift report");
    const auto label=[&]() {
        if(history!=History::plain) return owner.Ask(2,answer);
        // Both occupied-slot cases use outing items. Reach the actual ASK
        // after event 35 instead of waiting for a fully interactive list.
        for(unsigned i=0;i<8000 && !talk.answer_visible();++i) owner.Tick();
        Check(talk.answer_visible() && !talk.answer_frame() && !talk.answer_closing() &&
              talk.answer_options().size()==2,"Missing gift reply opening");
        const auto selected=talk.answer_options().at(answer-1);
        constexpr unsigned shoulder=0x100,down=0x40,confirm=0x2000;
        for(unsigned i=0;i<10;++i) {
            // Release Circle just before the last opening sample. Down
            // has age nine for Yes and ten for No on the next update.
            owner.Tick(shoulder | ((answer==2 || i) ? down : 0u) | (i<9 ? confirm : 0u));
            Check(!talk.answer_cursor() && !talk.answer_ticks() && !talk.answer_closing(),
                  "Opening the gift question advanced or accepted a choice");
        }
        Check(talk.answer_interactive(),"Gift question did not finish opening");
        owner.Tick(shoulder|down|confirm);
        Check(talk.answer_closing() && talk.answer_ticks()==1 && talk.answer_cursor()+1==answer &&
              talk.last_answer()==int(answer),"Gift reply ignored the opening hold length");
        ++owner.asks;
        owner.Tick();
        return selected;
    }();
    constexpr unsigned from[]{0x8a36a,0x6826d,0x641ab,0x683af,0x68194};
    const auto pc=from[owner.actor];
    const auto& display=prior.display;
    Check(!label.empty() && owner.messages.at(pc).rfind("\x16"+display+"\x16",0)==0,
          "Gift report did not display the sender");
    Check(owner.messages.at(pc+14).rfind("\x16"+peer.original.name+"\x16",0)==0,
          "Gift report did not display the incoming item");
    for(unsigned i=0;i<8000 && !talk.finished();++i) owner.Tick();
    const auto* item=owner.bag.slot_item(int(*row));
    Check(talk.finished() && talk.ordinary_source_return() && talk.counted_contact() &&
          talk.friends_reset_contact_timer() && !talk.gift_roulette() && !talk.meeting_request() &&
          !talk.TakeCardInterviewReturn() && item && item->id==peer.original.id &&
          item->name==peer.original.name && item->description==peer.original.description &&
          item->fields[3]==peer.original.fields[3] && item->fields[4]==0x20261120u &&
          !item->fields[6] && !item->fields[7] && owner.bag.ExchangeableGifts()==std::vector<unsigned>{*row} &&
          (*row==side.offered || !bag.slot_item(int(side.offered))),
          "Gift owner or meeting cleanup mismatch");
    Check(owner.asks==2,"Duplicate gift question");
    CheckCards(words,prior,true);
    constexpr unsigned yes[]{0x8a39c,0x6829b,0x641dd,0x683e1,0x681c1};
    constexpr unsigned no[]{0x8a3bd,0x682cf,0x64202,0x68401,0x681eb};
    Check(said(yes[owner.actor])==(answer==1) && said(no[owner.actor])==(answer==2),
          "Wrong reaction after gift exchange");
    CheckPresentation(side,prior,answer,seen);
    std::cout<<"Gift reply actor="<<owner.actor<<" seat="<<seat<<" history="<<history_names[unsigned(history)]
             <<" answer="<<answer<<" match="<<prior.row<<" field="<<(prior.same_name ?
                  (words.HasField(prior.row,13)?13:1) : 0)
             <<" visits="<<(prior.row?words.FieldInt(prior.row,20):0)
             <<" item="<<item->id<<" reaction="<<(said(yes[owner.actor])?1:2)<<" returned=1\n";
    if(!sample) return;
    std::cout<<"GAME67 actor="<<owner.actor<<" seat="<<seat<<" offer="<<side.offered
             <<" received="<<*row<<" event35="<<side.offered<<",-1 returned=1\n";
    if(side.destination) return;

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
    gift_roulette_test::GiftNames();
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
    std::array<std::array<ObservedProgram,2>,5> programs;
    const auto exchange=[&](unsigned actor,History history,unsigned answer) {
        const bool occupied=history==History::plain;
        Link link;
        auto a=std::make_unique<Participant>(media,font,actor,link,0,history,occupied);
        auto b=std::make_unique<Participant>(media,font,(actor+1)%5,link,1,history,occupied);
        Check(a->original.id!=b->original.id && a->original.name!=b->original.name,
              "Gift comparison requires distinct gifts");
        for(unsigned i=0;i<12 && (!a->receipts || !b->receipts);++i) {
            a->Poll();
            b->Poll();
        }
        Check(a->receipts==1 && b->receipts==1 && link.inbox[0].empty() && link.inbox[1].empty(),
              "Incomplete two-party approval");
        Check(a->sender && a->sender->id==b->identity && a->sender->name=="MINA" &&
              b->sender && b->sender->id==a->identity && b->sender->name=="NANA","Reversed gift senders");
        Present(*a,*b,renderer,history,answer,programs[actor][0]);
        Present(*b,*a,renderer,history,answer,programs[(actor+1)%5][1]);
    };
    using roster_sweep::Profile;
    for(unsigned actor=0;actor<5;++actor) {
        for(auto history:{History::unknown,History::plain,History::alias,History::renamed,
                          History::other_id,History::anonymous,History::mixed})
            for(unsigned answer:{1u,2u}) exchange(actor,history,answer);
        roster_sweep::WriteCommands(programs[actor][0],actor,Profile::gift_first);
        roster_sweep::WriteCommands(programs[(actor+1)%5][1],(actor+1)%5,Profile::gift_second);
    }
}
