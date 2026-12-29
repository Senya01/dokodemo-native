#include "room_friends.h"
#include "room_inventory.h"
#include "room_record_exchange.h"
#include "room_talk_state.h"
#include "recovered/rng_native.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
unsigned CountIntroductionFriends(const RoomVocabulary& vocabulary) {
    // 16F4 places G3151's 100 references after G0018's 600 in G3DD2.
    if(vocabulary.row_count()!=700) throw std::runtime_error("Friend notebook rows unavailable");
    unsigned count=0;
    for(unsigned row=600;row<700;++row) {
        if(vocabulary.HasField(row,1) && !(vocabulary.FieldInt(row,0)&2)) ++count;
    }
    return count;
}

void RoomTalkState::InterruptIntroduction() {
    const auto& route=friends_routes[actor_number_];
    if(!ordinary_ || !friends_introduction_ || !blocks_.empty() ||
       (!callers_.empty() && callers_.front().resume!=route.dispatcher+0x294))
        throw std::logic_error("No introduction action to interrupt");
    // Event (12,5) calls 8D4CC(2,0). At this stage the call skips the
    // action reset, but still sends the GAME73 cue at 8D507 before unwinding.
    scheduled_sound_=RoomSound{5,0,4,128,true};
    // Only the active wait and its local action can own this call chain.
    callers_.clear(); locals_.clear(); stack_.clear(); result_={};
    actor_wait_=false; delay_=script_deadline_=0;
    scheduled_navigation_=false;
    ordinary_=false; phase_=Phase::done;
    introduction_phase_=IntroductionPhase::return_requested;
}

bool RoomTalkState::TakeIntroductionReturn() {
    if(introduction_phase_!=IntroductionPhase::return_requested) return false;
    introduction_phase_=IntroductionPhase::approach;
    return true;
}

bool RoomTalkState::CallIntroduction(unsigned target, const std::vector<Value>& args) {
    const auto& menu=friends_routes[actor_number_];
    const auto& intro=introductions[actor_number_];
    if(target==intro.timer && pc_==menu.contact+0x74 && args.empty()) {
        friend_timer_requested_=true;
        return true;
    }
    const bool closing=introduction_phase_==IntroductionPhase::waiting;
    if(target==menu.resume && pc_==menu.dispatcher+(closing ? 0x2a6 : 0x274)) {
        if(args.size()!=1 || args[0].kind!=Kind::truth || bool(args[0].data)!=closing ||
           !callers_.empty() || !stack_.empty() || !blocks_.empty())
            throw std::runtime_error("Unbalanced introduction return");
        const auto mode=friends_cells_.at(intro.mode);
        const bool repeat=introduction_phase_==IntroductionPhase::identity && mode.data==1;
        if(mode.kind!=Kind::integer || (!repeat && mode.data!=int(!friend_timer_requested_)) ||
           (closing && friend_timer_requested_))
            throw std::runtime_error("Invalid introduction mode");
        if(visitor_award_row_) throw std::runtime_error("Introduction left during its notebook award");
        visitor_inventory_=nullptr;
        if(repeat) friend_timer_requested_=false;
        if(friend_timer_requested_) {
            // Cancellation has already played the farewell. The room applies
            // the contact timer and returns the camera to its normal view.
            introduction_phase_=IntroductionPhase::menu;
            friends_introduction_=ordinary_=false;
            ordinary_return_=true; phase_=Phase::done; indirect_topic_=0;
            return true;
        }

        // Re-enter at 8D94D after the shared contact and activity bookkeeping.
        // Leave the mode decision, deadline and both banners to the KSC.
        vocabulary_.BeginConversation();
        introduction_phase_=closing ? IntroductionPhase::close : IntroductionPhase::start;
        locals_=args;
        pc_=menu.resume+0x1b;
        return true;
    }
    if(VisitorMenuActive() && pc_==intro.notebook+0x11 &&
       target==(alternate_greeting_?alternate_greeting_->modal_wait:robo_greeting_?0x1c5cu:0x1c5bu)) {
        if(!args.empty() || !visitor_notebook_open_ || visitor_selection_)
            throw std::runtime_error("No open visitor notebook at the modal wait");
        phase_=Phase::visitor;
        return true;
    }
    if(introduction_phase_==IntroductionPhase::menu) return false;
    if(introduction_phase_==IntroductionPhase::identity && target==intro.EnterName()-0x6a) {
        if(pc_!=intro.entry+0x343 || args.size()!=1 || args.front().kind!=Kind::string || !calendar_minute_)
            throw std::runtime_error("Invalid first visitor entry");
        result_={Kind::integer,int(vocabulary_.IntroduceVisitor(args[0].text,*calendar_minute_))};
        return true;
    }
    const auto reset=alternate_greeting_?alternate_greeting_->schedule.reset:robo_greeting_?0x6b38du:0x8d4ccu;
    if(target==reset && (pc_==menu.resume+0x52 || pc_==menu.resume+0x6d)) {
        const auto expected=introduction_phase_==IntroductionPhase::start ? 3 : 1;
        if(args.size()!=2 || args[0].kind!=Kind::integer || args[0].data!=expected || args[1].kind!=Kind::nil)
            throw std::runtime_error("Invalid introduction controller handoff");
        return true;
    }
    if(introduction_phase_==IntroductionPhase::close) {
        if(target==0xe34 && pc_==menu.resume+0x26 && args.empty()) {
            // 0E34 releases temporary dictionary rows before clearing question
            // drafts. A committed lesson no longer carries the reservation bit.
            for(unsigned i=162;i<600;++i)
                if(vocabulary_.FieldInt(i,0)&1) vocabulary_.ReleaseWord(i);
            return true;
        }
        if(target==(actor_number_==0?0x2962u:actor_number_==1?0x2963u:0x2978u) && pc_==menu.resume+0x44) {
            if(args.size()!=1 || args[0].kind!=Kind::integer || args[0].data)
                throw std::runtime_error("Invalid introduction camera request");
            wide_camera_requested_=true;
            return true;
        }
    }
    return false;
}

void RoomTalkState::RecoverComparisonPicker() {
    // All five scripts subtract one from SELECT before indexing the
    // three comparison endings. Back produces 4 and a timeout produces -1.
    // Neither reaches the store. The protected dispatcher closes its block
    // and repeats the current argument, with the temporary row still owned.
    const auto& route=friends_routes[actor_number_];
    const auto& intro=introductions[actor_number_];
    const auto& mode=friends_cells_.at(intro.mode);
    if(phrase_lists_.at(intro.presets+0x1a).size()!=3 || visitor_notebook_open_ ||
       visitor_contact_pending_ || mode.kind!=Kind::integer)
        throw std::runtime_error("Unexpected comparison recovery");
    const auto valid_card=[&](int row) {
        return row>600 && row<700 && vocabulary_.HasField(row,1) && !(vocabulary_.FieldInt(row,0)&2);
    };
    unsigned resume=0;
    if(introduction_phase_==IntroductionPhase::identity && valid_card(mode.data)) {
        resume=route.dispatcher+0x174;
    } else if(introduction_phase_==IntroductionPhase::menu && mode.data==1 &&
              indirect_topic_==intro.entry && callers_.size()==6 &&
              callers_[0].resume==route.dispatcher+0x1a7 && callers_[1].resume==intro.entry+0x84 &&
              callers_[2].resume==intro.entry-0x31b && callers_[3].resume==intro.entry-0x3d8 &&
              callers_[4].resume==intro.entry-0x5da && callers_[5].resume==intro.editor+0x921) {
        // The addressed editor owns the card and the next free question.
        // On this path the introduction mode is 1, never the card number.
        const auto& request=callers_[4].locals;
        if(request.size()<2 || request[0].kind!=Kind::integer || !valid_card(request[0].data) ||
           request[1].kind!=Kind::integer || unsigned(request[1].data)>=RoomVocabulary::question_slots ||
           vocabulary_.QuestionField(unsigned(request[1].data),0)!=0x20200203u)
            throw std::runtime_error("Missing addressed comparison draft");
        resume=route.dispatcher+0x196;
    } else throw std::runtime_error("Missing comparison menu owner");
    stack_.clear(); locals_.clear(); callers_.clear(); blocks_.clear();
    control_resumes_.clear();
    result_={}; last_answer_=-1; delay_=0;
    pc_=resume;
}

bool RoomTalkState::AdvanceIntroduction() {
    const auto& menu=friends_routes[actor_number_];
    const auto& intro=introductions[actor_number_];
    if(visitor_award_row_ && pc_==intro.PlayerAwardReturn()) {
        if(introduction_phase_!=IntroductionPhase::identity || !visitor_inventory_ ||
           outing_inventory_!=visitor_inventory_ || locals_.size()!=6 ||
           locals_.at(1).kind!=Kind::integer || locals_[1].data!=int(*visitor_award_row_))
            throw std::runtime_error("Notebook award lost its visitor");
        FinishNotebookAward();
        visitor_award_row_.reset();
    }
    if(pc_==menu.contact+0x2f && introduction_phase_==IntroductionPhase::identity) {
        // At 89A28 a guest can return to the invitation. The player
        // closes it and the room counts that contact at the final handoff.
        const auto& mode=friends_cells_.at(intro.mode);
        if(visitor_contact_pending_ || counted_contact_ || locals_.size()!=2 ||
           locals_[1].kind!=Kind::truth || !locals_[1].data || mode.kind!=Kind::integer)
            throw std::runtime_error("Invalid visitor contact handoff");
        if(mode.data==1) visitor_contact_pending_=true;
        else if(mode.data==0 && friends_cells_.at(intro.RecentVisitor()).kind==Kind::nil &&
                !visitor_award_row_) counted_contact_=true;
        else throw std::runtime_error("Introduction still owns the visitor");
        pc_=menu.contact+0x6b;
        return false;
    }
    if(pc_==menu.resume+0x8e) { // Last mode assignment complete, release the menu argument.
        if(!callers_.empty() || locals_.size()!=1 || !stack_.empty())
            throw std::runtime_error("Unbalanced introduction handoff");
        locals_.clear();
        if(introduction_phase_==IntroductionPhase::close) {
            const auto mode=friends_cells_.at(intro.mode);
            if(mode.kind!=Kind::integer || mode.data!=0 || friends_cells_.at(intro.mode+14).kind!=Kind::nil)
                throw std::runtime_error("Introduction still owns the room");
            introduction_phase_=IntroductionPhase::menu;
            friends_introduction_=ordinary_=false;
            ordinary_return_=true; phase_=Phase::done; indirect_topic_=0;
            return true;
        }
        if(introduction_phase_!=IntroductionPhase::start ||
           friends_cells_.at(intro.deadline).kind!=Kind::integer)
            throw std::runtime_error("Missing introduction deadline");
        introduction_phase_=IntroductionPhase::waiting;
    } else if(pc_!=menu.dispatcher+0x2ae) {
        return false;
    }
    if(introduction_phase_!=IntroductionPhase::waiting || !callers_.empty() || !stack_.empty())
        throw std::runtime_error("Invalid introduction idle loop");
    // Yield at the end of one main update. The next update enters case 3.
    // 8E049 checks elapsed time only after the current motion completes.
    pc_=menu.dispatcher+0x290;
    return true;
}

int RoomTalkState::ClearQuestionDrafts() {
    const auto& route=introductions[actor_number_];
    const auto actions=Pop(),condition=Pop(),table=Pop();
    if(table.kind!=Kind::global_ref || table.data!=route.questions ||
       condition.kind!=Kind::constant_ref || condition.data!=route.active_filter-0x5e ||
       actions.kind!=Kind::constant_ref || actions.data!=route.active_filter-0x4e)
        throw std::runtime_error("Wrong introduction cleanup table");
    int count=0;
    for(unsigned row=0;row<RoomVocabulary::question_slots;++row) {
        if(!(vocabulary_.QuestionField(row,0)&1)) continue;
        for(unsigned field=0;field<7;++field) vocabulary_.WriteQuestionField(row,field,0);
        ++count;
    }
    return count;
}

bool RoomTalkState::has_introduction_script() const {
    const auto& route=introductions[actor_number_];
    return code_.count(friends_routes[actor_number_].dispatcher) && code_.count(route.entry)
        && code_.count(route.editor) && phrase_lists_.count(route.presets);
}
void RoomTalkState::PrepareQuestionFilters() {
    const auto& route=introductions[actor_number_];
    if(!friends_cells_.count(route.active_filter)) {
        // A718 changes the operand of CT2A3C's field-0 contains-all filter.
        auto filter=std::make_shared<std::vector<Value>>(
            std::initializer_list<Value>{{Kind::integer,0},{Kind::integer,6},{}});
        friends_cells_[route.active_filter]={Kind::array,0,{},0,std::move(filter)};
        // A769 replaces four operands in this five-triple comparison.
        auto match=std::make_shared<std::vector<Value>>(15);
        friends_cells_[route.MatchFilter()]={Kind::array,0,{},0,std::move(match)};
        // A7BC adds the second displayed alternative to the duplicate key.
        auto comparison=std::make_shared<std::vector<Value>>(18);
        friends_cells_[route.ComparisonFilter()]={Kind::array,0,{},0,std::move(comparison)};
        // A658 matches both the current mask and the guest row in field 1.
        auto guest=std::make_shared<std::vector<Value>>(6);
        friends_cells_[route.GuestFilter()]={Kind::array,0,{},0,std::move(guest)};
        // B191 in Robo's script rejects a matching row if it already has a reply.
        auto outgoing=std::make_shared<std::vector<Value>>(9);
        friends_cells_[route.OutgoingFilter()]={Kind::array,0,{},0,std::move(outgoing)};
        // A819 searches by mask, guest and the exact question text.
        auto preference=std::make_shared<std::vector<Value>>(9);
        friends_cells_[route.PreferenceFilter()]={Kind::array,0,{},0,std::move(preference)};
    }
}
bool RoomTalkState::BeginFriendsIntroduction(RoomInventory* inventory) {
    if(phase_!=Phase::done || ordinary_ || !has_introduction_script()) return false;
    const auto& route=introductions[actor_number_];
    if(introduction_phase_==IntroductionPhase::approach) {
        if(!friends_introduction_) throw std::logic_error("Lost the introduction menu");
        visitor_inventory_=inventory;
        introduction_phase_=IntroductionPhase::identity;
        pc_=friends_routes[actor_number_].dispatcher+0x174;
        phase_=Phase::running; indirect_topic_=route.visit;
        ordinary_=true; ordinary_return_=ordinary_rejected_=false;
        last_answer_=-1; delay_=0; result_={};
        return true;
    }
    // The room owns the approach. Resume in the dispatcher's argument-2 branch.
    pc_=friends_routes[actor_number_].dispatcher+0x196;
    phase_=Phase::running; indirect_topic_=route.entry;
    ordinary_=friends_introduction_=true; ordinary_return_=ordinary_rejected_=false;
    frontier_.reset(); friend_timer_requested_=visitor_contact_pending_=false; counted_contact_=false;
    PrepareQuestionFilters();
    last_answer_=-1; delay_=0; result_={}; locals_.clear(); stack_.clear(); callers_.clear();
    farewell_=actor_wait_=message_wait_=false;
    return true;
}

bool RoomTalkState::has_exchange_script() const {
    const auto& route=friends_routes[actor_number_];
    return code_.count(route.dispatcher) && code_.count(route.meeting) && global_arrays_.count(route.labels);
}

bool RoomTalkState::BeginFriendsExchange(unsigned argument,RoomInventory& inventory) {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::done || ordinary_ || argument<7 || argument>9 ||
       !has_exchange_script() || !code_.count(route.Exchange(argument))) return false;
    pc_=route.dispatcher+0x20b+(argument-7)*0x22;
    indirect_topic_=route.Exchange(argument);
    phase_=Phase::running;
    ordinary_=true; ordinary_return_=ordinary_rejected_=false;
    exchange_inventory_=&inventory; counted_contact_=friend_timer_requested_=false;
    meeting_event_depth_=0;
    // Each actor owns ten independently mutable two-cell records.
    if(!global_arrays_.count(route.Roster())) {
        auto& roster=global_arrays_[route.Roster()];
        for(unsigned i=0;i<10;++i)
            roster.push_back({Kind::array,0,{},0,std::make_shared<std::vector<Value>>(2)});
    }
    frontier_.reset(); last_answer_=-1; delay_=0; result_={};
    locals_.clear(); stack_.clear(); callers_.clear();
    // The prior completed contact clears CT2873 at 89A67.
    farewell_=skip_farewell_=actor_wait_=message_wait_=false;
    return true;
}

void RoomTalkState::BeginCardPreview() {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::meeting || !meeting_request_ || meeting_request_->mode!=MeetingMode::cards ||
       !ordinary_ || !exchange_inventory_ || executing_child_ || meeting_event_depth_ || approved_card_ ||
       card_phase_!=CardPhase::inactive || pc_!=route.meeting+0x90 || blocks_.empty() ||
       blocks_.back().close!=route.meeting+0x176 || blocks_.back().depth!=callers_.size() ||
       blocks_.back().base!=stack_.size() || locals_.size()!=7 || locals_[0].kind!=Kind::integer ||
       locals_[0].data!=int(MeetingMode::cards) || !code_.count(route.CardTransfer()))
        throw std::logic_error("Invalid card presentation frame");
    // The local meeting service takes the place of venue discovery.
    // Run the actor placement and BI23 wait before opening MEISHI.
    card_phase_=CardPhase::placing;
    pc_=route.meeting+0x9c;
    phase_=Phase::running;
}

void RoomTalkState::ApproveCard(unsigned row,const RoomCardSeats& seats,bool share_phone) {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::meeting || card_phase_!=CardPhase::consent || approved_card_ ||
       pc_!=route.CardTransfer()+0x3a || row<=600 || row>=700 || !vocabulary_.HasField(row,1))
        throw std::logic_error("Invalid approved card");
    if(locals_.size()!=4 || !seats.matches(vocabulary_.FriendCard(row)))
        throw std::logic_error("Registered card belongs to a different participant");
    // 8C5C4, 8C5D1, 8C5F6 and 8C619. The Windows meeting selects the
    // seats after consent, so bind the four locals before the first walk.
    locals_[0]={Kind::integer,int(seats.local())};
    locals_[1]={Kind::integer,int(seats.other())};
    locals_[2]={Kind::truth,int(share_phone)};
    locals_[3]={Kind::integer,int(seats.peer_id()^0x08000000u)-0x08000000};
    // The local record channel has committed the peer. Resume at the
    // first seat lookup, before the two greetings and GAME53.
    approved_card_=row;
    pc_=route.CardTransfer()+0x54;
    card_phase_=CardPhase::approved;
    phase_=Phase::running;
}

void RoomTalkState::SignalCardView(unsigned event) {
    const auto& route=friends_routes[actor_number_];
    if((event!=32 || card_phase_!=CardPhase::preview) && (event!=33 || card_phase_!=CardPhase::closing))
        throw std::logic_error("Unexpected card presentation event");
    // The opening and closing event handlers at 8DD29 and 8DD39
    // release different one-tick wait loops.
    auto& flag=friends_cells_.at(event==32 ? route.Waiting() : route.Pending());
    if(flag.kind!=Kind::truth || !flag.data) throw std::logic_error("Card event already delivered");
    flag={Kind::truth,0};
    if(event==33) card_phase_=CardPhase::closed;
}

void RoomTalkState::EndCardView(bool completed,std::optional<unsigned> received_card) {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::meeting || !meeting_request_ || meeting_request_->mode!=MeetingMode::cards ||
       card_phase_!=(completed ? CardPhase::returned : CardPhase::consent) ||
       received_card!=approved_card_ || completed!=received_card.has_value() ||
       pc_!=route.CardTransfer()+(completed ? 0x14f : 0x3a) || !exchange_inventory_ || executing_child_ ||
       meeting_event_depth_ || blocks_.empty() || blocks_.back().close!=route.meeting+0x176 ||
       blocks_.back().depth+1!=callers_.size() || blocks_.back().base!=stack_.size() ||
       callers_.back().resume!=route.meeting+0xa7 || locals_.size()!=4)
        throw std::logic_error("Unbalanced card presentation");
    auto parent=std::move(callers_.back());
    callers_.pop_back();
    pc_=parent.resume;
    locals_=std::move(parent.locals);
    indirect_topic_=parent.indirect_topic;
    approved_card_.reset();
    card_phase_=CardPhase::inactive;
}

void RoomTalkState::BeginGiftOffer() {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::meeting || !meeting_request_ || meeting_request_->mode!=MeetingMode::gifts ||
       !ordinary_ || !exchange_inventory_ || executing_child_ || meeting_event_depth_ || gift_roulette_ ||
       pc_!=route.meeting+0x90 || blocks_.empty() || blocks_.back().close!=route.meeting+0x176 ||
       blocks_.back().depth!=callers_.size() || blocks_.back().base!=stack_.size() ||
       locals_.size()!=7 || locals_[0].kind!=Kind::integer || locals_[0].data!=int(MeetingMode::gifts) ||
       global_arrays_.count(route.GiftLabels()) || global_arrays_.count(route.GiftResult()) ||
       !code_.count(route.GiftWait()) || !HasCodeAt(route.GiftShow()) || !code_.count(route.GiftViewer()) ||
       !code_.count(route.GiftParticipants()) || !code_.count(route.EventHandler()) ||
       gift_view_ || exchange_inventory_->visible() || exchange_inventory_->ExchangeableGifts().empty())
        throw std::logic_error("Invalid gift meeting frame");

    // Start at 8C7F9. The original L1 assignment survives both the native
    // approval barrier and the announcements. Seat L0 is known only later.
    phase_=Phase::running;
    EnterProcedure(route.GiftOffer(),std::vector<Value>(9),false,false);
}

void RoomTalkState::OpenGiftView(int slot) {
    const auto& route=friends_routes[actor_number_];
    if(!exchange_inventory_ || !meeting_request_ || meeting_request_->mode!=MeetingMode::gifts ||
       gift_view_ || gift_roulette_ || exchange_inventory_->visible() || callers_.empty() ||
       friends_cells_.at(route.GiftSelection()).kind!=Kind::nil ||
       locals_.size()!=1 || locals_[0].kind!=Kind::integer || locals_[0].data!=slot)
        throw std::logic_error("Unexpected GAME67 request");
    const auto& swap=callers_.back();
    if(swap.locals.size()!=9 || (slot==-1
            ? swap.resume!=route.GiftOffer()+10 || swap.locals[1].kind!=Kind::nil
            : swap.resume!=route.GiftReceipt()+8 || swap.locals[8].kind!=Kind::integer ||
              swap.locals[8].data!=slot || !exchange_inventory_->slot_item(slot)))
        throw std::logic_error("Wrong GAME67 inventory slot");
    gift_view_=slot;
}

RoomGiftEvent RoomTalkState::FinishGiftView() {
    const auto& route=friends_routes[actor_number_];
    if(!gift_view_ || !exchange_inventory_ || !exchange_inventory_->closed() ||
       phase_!=Phase::running || executing_child_ || meeting_event_depth_ ||
       pc_!=route.GiftViewer()+0x36 || delay_!=1 ||
       friends_cells_.at(route.GiftSelection()).kind!=Kind::nil)
        throw std::logic_error("No inventory event wait");
    const auto event=exchange_inventory_->TakeGiftEvent();
    const auto* chosen=exchange_inventory_->selected_item();
    if(!event || event->id!=35 || (*gift_view_==-1
            ? !exchange_inventory_->offering() || !chosen || chosen->fields[7] || chosen->slot!=event->argument
            : !exchange_inventory_->viewing_gift() || event->argument!=-1))
        throw std::logic_error("Invalid inventory completion event");
    // Run the actor's event switch (NEKO 8DA28). Case 35 writes the
    // argument to G9A74. RETCB restores the one-tick wait at 8C743.
    BeginCallback(route.EventHandler(),{{Kind::integer,int(event->id)},{Kind::integer,event->argument}});
    gift_view_.reset();
    return *event;
}

bool RoomTalkState::gift_opening() const {
    return phase_==Phase::meeting && meeting_request_ && meeting_request_->mode==MeetingMode::gifts &&
           pc_==friends_routes[actor_number_].GiftOffer()+0x18;
}

void RoomTalkState::SignalGiftOpening() {
    // 43E20 posts event 32 after PRESENT opens. Resume at the original
    // wait call. Its return issues ASC272 before the gift link is polled.
    if(!gift_opening()) throw std::logic_error("Unexpected PRESENT opening");
    auto& waiting=friends_cells_.at(friends_routes[actor_number_].Waiting());
    if(waiting.kind!=Kind::truth || !waiting.data)
        throw std::logic_error("Gift presentation was not requested");
    waiting={Kind::truth,0};
    phase_=Phase::running;
}

std::optional<unsigned> RoomTalkState::gift_offer() const {
    const auto& route=friends_routes[actor_number_];
    if(phase_!=Phase::meeting || pc_!=route.GiftOffer()+0x24 || !meeting_request_ ||
       meeting_request_->mode!=MeetingMode::gifts) return {};
    return unsigned(locals_.at(1).data);
}

void RoomTalkState::BeginGiftRoulette(unsigned slot,const RoomInventory& approved,bool first) {
    const auto& route=friends_routes[actor_number_];
    if(gift_offer()!=slot || !exchange_inventory_ || gift_roulette_ || gift_view_ ||
       global_arrays_.count(route.GiftLabels()) || global_arrays_.count(route.GiftResult()))
        throw std::logic_error("Missing or mismatched confirmed offer");
    const auto* local=exchange_inventory_->slot_item(int(slot));
    const auto* peer=approved.slot_item(int(exchange_inventory_->GiftDestination(slot)));
    if(!local || !peer || local->name.empty() || peer->name.empty())
        throw std::logic_error("Missing accepted gift labels");
    const auto& waiting=friends_cells_.at(route.Waiting());
    if(waiting.kind!=Kind::truth || waiting.data)
        throw std::logic_error("Gift presentation is still opening");

    // NEKO 8C870 copies column 1 of every offer. 8C8A2 calls 2919(1,n-1).
    // For two participants that returns one without drawing, so 8C8CB's
    // (seat + displacement) % n always points at the other participant.
    const unsigned seat=first?0:1, target=1-seat;
    auto& labels=global_arrays_[route.GiftLabels()];
    labels.resize(8);
    labels[seat]={Kind::string,0,local->name};
    labels[target]={Kind::string,0,peer->name};
    auto& result=global_arrays_[route.GiftResult()];
    result.resize(4);
    result[2]={Kind::integer,int(target)};

    // Both records have passed the channel's validation and approval.
    // Enter at 8C9C9 with the original inventory choice still in L1.
    locals_[0]={Kind::integer,int(seat)};
    pc_=route.GiftShow();
    phase_=Phase::running;
}

void RoomTalkState::OpenGiftLabels() {
    const auto& route=friends_routes[actor_number_];
    const auto& source=global_arrays_.at(route.GiftLabels());
    RoomGiftRoulette::Labels labels;
    for(unsigned i=0;i<labels.size();++i) {
        const auto& value=source.at(i);
        if(value.kind==Kind::string) labels[i]=value.text;
        else if(value.kind!=Kind::nil) throw std::logic_error("Invalid gift label");
    }
    gift_roulette_.emplace(std::move(labels),unsigned(locals_.at(0).data),actor_number_,player_,nickname_);
}

bool RoomTalkState::AdvanceGiftRoulette(std::vector<RoomSound>& sounds) {
    if(!gift_roulette_ || !gift_roulette_->Advance(sounds)) return false;
    // BOOT 44180 posts event 36. NEKO 8DD77 sets the flag that 8C7B3
    // cleared before its one-tick wait loop.
    auto& flag=friends_cells_.at(friends_routes[actor_number_].GiftSignal());
    if(flag.kind!=Kind::truth || flag.data) throw std::logic_error("Unexpected gift completion event");
    flag={Kind::truth,1};
    return true;
}

void RoomTalkState::EndGiftRoulette() {
    const auto& route=friends_routes[actor_number_];
    if(!gift_roulette_ || !gift_roulette_->complete() || !exchange_inventory_ || !meeting_request_ ||
       meeting_request_->mode!=MeetingMode::gifts || !friends_cells_.at(route.GiftSignal()).data ||
       blocks_.empty() || blocks_.back().close!=route.meeting+0x176 ||
       blocks_.back().depth+1!=callers_.size() || blocks_.back().base!=stack_.size() ||
       callers_.back().resume!=route.meeting+0x90 || locals_.size()!=9)
        throw std::logic_error("Unbalanced gift presentation");
    global_arrays_.erase(route.GiftLabels());

    friends_cells_.erase(route.GiftSignal());
    phase_=Phase::meeting;
}

void RoomTalkState::ReceiveGift(const RoomInventory& approved,unsigned destination,std::uint32_t date,
                                const GiftSender& sender,std::optional<std::uint32_t> local_id) {
    const auto& route=friends_routes[actor_number_];
    if(!gift_roulette_returned() || pc_!=route.GiftShow()+0x2b || !exchange_inventory_ ||
       gift_report_ || global_arrays_.count(route.GiftRoster()) || locals_.at(0).kind!=Kind::integer ||
       unsigned(locals_[0].data)>1 || (local_id && (*local_id>0x0fffffffu || local_id==sender.id)) ||
       locals_.at(1).kind!=Kind::integer || exchange_inventory_->GiftDestination(unsigned(locals_[1].data))!=destination)
        throw std::logic_error("Invalid gift delivery");
    sender.Record(); // Revalidate the exact record before replacing the local item.
    const auto tag=[](std::optional<std::uint32_t> id) {
        return id ? Value{Kind::integer,int(*id^0x08000000u)-0x08000000} : Value{};
    };
    const unsigned seat=unsigned(locals_[0].data);
    auto& roster=global_arrays_[route.GiftRoster()];
    roster.resize(2);
    for(unsigned i=0;i<2;++i) {
        auto row=std::make_shared<std::vector<Value>>(5);
        row->at(0)={Kind::string,0,i==seat ? player_ : sender.name};
        row->at(3)=tag(i==seat ? local_id : sender.id);
        roster[i]={Kind::array,0,{},0,std::move(row)};
    }
    auto filter=std::make_shared<std::vector<Value>>(3);
    filter->at(0)={Kind::integer,19};
    filter->at(1)={Kind::integer,0};
    gift_report_.emplace(GiftReportState{destination,tag(local_id),tag(sender.id),std::move(filter)});
    // 8C9F4 releases the offered slot. 304E returns the first vacancy,
    // which can be earlier. The two seats remain live for the sender lookup.
    *exchange_inventory_=exchange_inventory_->WithGiftSwap(
        unsigned(locals_[1].data),approved.OfferGift(destination),date);
    locals_[8]={Kind::integer,int(destination)};
    gift_roulette_.reset();
    pc_=route.GiftReceipt()-0x40;
    phase_=Phase::running;
}

bool RoomTalkState::gift_view_returned() const {
    return phase_==Phase::meeting && meeting_request_ && meeting_request_->mode==MeetingMode::gifts &&
           pc_==friends_routes[actor_number_].GiftReceipt()+14;
}

void RoomTalkState::ReturnGiftSwap() {
    const auto& route=friends_routes[actor_number_];
    if(gift_view_ || gift_roulette_ || blocks_.empty() || blocks_.back().close!=route.meeting+0x176 ||
       blocks_.back().depth+1!=callers_.size() || blocks_.back().base!=stack_.size() ||
       callers_.back().resume!=route.meeting+0x90 || locals_.size()!=9)
        throw std::logic_error("Unbalanced gift exchange");
    auto parent=std::move(callers_.back());
    callers_.pop_back();
    pc_=parent.resume;
    locals_=std::move(parent.locals);
    indirect_topic_=parent.indirect_topic;
    friends_cells_.erase(route.GiftSelection());
    result_={};
}

bool RoomTalkState::HasCardStory() const {
    const auto& notes=global_arrays_.at(ContactGlobal(0));
    return std::any_of(notes.begin(),notes.end(),[](const auto& cell){
        return cell.kind==Kind::string && ValidCardStory(cell.text);
    });
}

std::optional<RoomTalkState::CardStory> RoomTalkState::PreviewCardStory(recovered::RngNativeOwner& rng) const {
    const auto& notes=global_arrays_.at(ContactGlobal(0));
    // 26F4 counts occupied slots but indexes G59A8 with the draw itself.
    // A hole consumes a draw and yields no story. Do not retry or compact.
    const auto count=std::count_if(notes.begin(),notes.end(),[](const auto& cell){return cell.kind!=Kind::nil;});
    if(!count) return {};
    const auto slot=static_cast<unsigned>(rng.NextC3234()%count);
    const auto& selected=notes.at(slot);
    if(selected.kind!=Kind::string || !ValidCardStory(selected.text)) return {};
    return CardStory{slot,selected.text};
}

bool RoomTalkState::MatchesCardStory(const CardStory& proposed) const {
    const auto& notes=global_arrays_.at(ContactGlobal(0));
    return proposed.slot<notes.size() && notes[proposed.slot].kind==Kind::string &&
           notes[proposed.slot].text==proposed.text && ValidCardStory(proposed.text);
}

void RoomTalkState::CommitCardStory(const CardStory& proposed) {
    // Defer the NIL store until the approved exchange commits, as with questions.
    if(!MatchesCardStory(proposed)) throw std::logic_error("Visiting card story changed after preview");
    global_arrays_.at(ContactGlobal(0)).at(proposed.slot)=Value{};
}

void RoomTalkState::FinishPeerMeeting(bool completed,std::optional<unsigned> received_card,
                                      bool share_phone,std::string story) {
    if(!story.empty() && (!completed || !received_card || card_phase_!=CardPhase::returned ||
                          !ValidCardStory(story)))
        throw std::logic_error("A story requires a completed card handoff");
    const bool cards=card_phase_!=CardPhase::inactive;
    if(cards) EndCardView(completed,received_card);
    const auto entry=friends_routes[actor_number_].meeting;
    if (phase_!=Phase::meeting || !meeting_request_ || !exchange_inventory_ ||
        blocks_.empty() || blocks_.back().close!=entry+0x176)
        throw std::logic_error("No active meeting script");
    if (received_card && (!completed || meeting_request_->mode!=MeetingMode::cards))
        throw std::logic_error("A friend interview requires a completed card exchange");
    if(meeting_request_->mode==MeetingMode::gifts) {
        if(completed ? !gift_view_returned() : pc_!=entry+0x90 && !gift_offer())
            throw std::logic_error("Gift exchange has not reached its return");
        if(completed) {
            if(!gift_report_ || gift_view_ || gift_roulette_ || meeting_event_depth_ ||
               blocks_.back().depth+1!=callers_.size() || blocks_.back().base!=stack_.size() ||
               callers_.back().resume!=entry+0x90 || locals_.size()!=9 || locals_[8].kind!=Kind::integer ||
               unsigned(locals_[8].data)!=gift_report_->slot)
                throw std::logic_error("Unbalanced gift receipt");
            // GAME67 has released input. Keep the actual swap frame alive
            // through the closing motion, the question and its response.
            callers_.back().resume=entry+0x1c8;
            friends_cells_.erase(friends_routes[actor_number_].GiftSelection());
            meeting_request_.reset();
            phase_=Phase::running;
            return;
        }
        if(pc_!=entry+0x90) ReturnGiftSwap();
    }
    if(pc_!=entry+(cards?0xa7:0x90)) throw std::logic_error("Invalid meeting continuation");
    meeting_request_.reset();
    phase_=Phase::running;
    if (completed) {
        // Both card greetings return to this protected-block close.
        pc_=entry+0x1c8;
        if (received_card) BeginCardInterview(*received_card,share_phone,std::move(story));
    } else {
        Call(entry-3,{},false); // Retain the original cancellation unwind and farewell.
    }
}

bool RoomTalkState::ForgetFriend(unsigned slot) {
    // NEKO 8DCA9 receives the relative GAME11 slot. Invalidate the current
    // introduction selection only if the erased card was the selected one.
    if (!vocabulary_.EraseFriendCard(slot)) return false;
    const auto selected=friends_cells_.find(introductions[actor_number_].mode+13);
    if (selected!=friends_cells_.end() && selected->second.kind==Kind::integer &&
        selected->second.data==int(600+slot)) selected->second={};
    return true;
}

void RoomTalkState::FinishVisitorChoice(int row) {
    if(!choosing_visitor() || !visitor_notebook_open_ || visitor_selection_ ||
       (row!=-1 && (row<=600 || row>=700 || !vocabulary_.HasField(row,1) || (vocabulary_.FieldInt(row,0)&2))))
        throw std::logic_error("Invalid visitor notebook result");
    // AFA5 returns a zero-based contact index. AFBB adds the 600 word
    // rows itself and separately handles a cancelled selection.
    visitor_selection_=row<0 ? -1 : row-600;
    visitor_notebook_open_=false;
    delay_=1;
    phase_=Phase::running;
}

std::optional<bool> RoomTalkState::TakeFriendsBanner() {
    return std::exchange(friends_banner_,{});
}
}
