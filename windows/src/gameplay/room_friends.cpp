#include "room_friends.h"
#include "room_talk_state.h"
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

bool RoomTalkState::has_introduction_script() const {
    const auto& route=introductions[actor_number_];
    return code_.count(friends_routes[actor_number_].dispatcher) && code_.count(route.entry)
        && code_.count(route.editor) && phrase_lists_.count(route.presets);
}
bool RoomTalkState::BeginFriendsIntroduction() {
    if(phase_!=Phase::done || ordinary_ || !has_introduction_script()) return false;
    const auto& route=introductions[actor_number_];
    // The room owns the approach. Resume in the dispatcher's argument-2 branch.
    pc_=friends_routes[actor_number_].dispatcher+0x196;
    phase_=Phase::running; indirect_topic_=route.entry;
    ordinary_=friends_introduction_=true; ordinary_return_=ordinary_rejected_=false;
    frontier_.reset(); friend_timer_requested_=false; counted_contact_=false;
    if(!friends_cells_.count(route.active_filter)) {
        // A718 changes the operand of CT2A3C's field-0 contains-all filter.
        auto filter=std::make_shared<std::vector<Value>>(
            std::initializer_list<Value>{{Kind::integer,0},{Kind::integer,6},{}});
        friends_cells_[route.active_filter]={Kind::array,0,{},0,std::move(filter)};
        // A769 replaces four operands in this five-triple comparison.
        auto match=std::make_shared<std::vector<Value>>(15);
        friends_cells_[route.MatchFilter()]={Kind::array,0,{},0,std::move(match)};
    }
    last_answer_=-1; delay_=0; result_={}; locals_.clear(); stack_.clear(); callers_.clear();
    farewell_=actor_wait_=message_wait_=false;
    return true;
}

bool RoomTalkState::has_exchange_script() const {
    const auto& route=friends_routes[actor_number_];
    return code_.count(route.dispatcher) && code_.count(route.meeting) && global_arrays_.count(route.labels);
}

bool RoomTalkState::BeginFriendsExchange(unsigned argument,const RoomInventory& inventory) {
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

void RoomTalkState::FinishPeerMeeting(bool completed) {
    const auto entry=friends_routes[actor_number_].meeting;
    if (phase_!=Phase::meeting || !meeting_request_ || !exchange_inventory_ || pc_!=entry+0x90 ||
        blocks_.empty() || blocks_.back().close!=entry+0x176)
        throw std::logic_error("No active meeting script");
    meeting_request_.reset();
    phase_=Phase::running;
    if (completed) {
        // The native connection owns the exchange. Rejoin the common
        // protected-block close and normal room/contact cleanup.
        pc_=entry+0x1c8;
    } else {
        Call(entry-3,{},false); // Retain the original cancellation unwind and farewell.
    }
}

std::optional<bool> RoomTalkState::TakeFriendsBanner() {
    return std::exchange(friends_banner_,{});
}
}
