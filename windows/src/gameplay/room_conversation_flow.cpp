#include "room_conversation_flow.h"
#include <stdexcept>

namespace dokodemo::gameplay {

void RoomPosture::Begin(std::optional<unsigned> target) {
    *this={};
    target_=target;
}

bool RoomPosture::Request(unsigned command, unsigned site) {
    request_=current_=command;
    started_=false;
    site_=site;
    state_=State::wait;
    return false;
}

void RoomPosture::ObserveActor(std::optional<unsigned> started, bool ready) {
    if (state_==State::wait && started==current_) started_=true;
    if (ready && (state_==State::interrupt || (state_==State::wait && started_)))
        state_=State::compare;
}

bool RoomPosture::Advance(const RoomConversationFrame& f) {
    request_.reset();
    interrupt_=false;
    switch (state_) {
    case State::lock:
        if (f.locked) return false; // 8D5D2 polls GAME45 once per update.
        state_=State::read;
        break;
    case State::read: break;
    case State::interrupt:
    case State::wait:
        ObserveActor(f.started,f.ready);
        return false;
    case State::compare:
        // 8D75D compares the saved posture, then waits one tick before
        // reading a fresh GAME23. A ready actor alone cannot end the wait.
        if (target_==saved_) return true;
        state_=State::read;
        return false;
    }
    saved_=f.posture;
    switch (saved_) {
    case 0: case 1: case 3: case 4: case 5: case 7:
        if (f.interrupt) {
            interrupt_=true;
            state_=State::interrupt;
            return false;
        }
        break;
    default:
        // No interrupt helper or ASC ran. Compare now, then resample
        // GAME23 after the single wait at 8D76E.
        state_=State::read;
        return target_==saved_;
    }
    if (saved_==7) {
        if (target_==7) return true;
        return f.mood==5 ? Request(150,0x21d) : Request(146,0x229);
    }
    if (!target_) return true;
    if (saved_==0) {
        // GAME17 owns the walk. Case 0 jumps to 8D75D without issuing
        // ASC144. Only case 1 may sit after the next GAME23 sample.
        state_=State::read;
        return *target_==0 || *target_==1;
    }
    if (saved_==1) {
        if (*target_==1) return true;
        return Request(144,0x12b);
    }
    if (*target_==3) return true;
    if (saved_==3) return *target_==1 ? Request(147,0x16c) : Request(145,0x178);
    if (saved_==4) return Request(151,0x1af);
    return Request(152,0x1e6);
}

bool RoomConversationFlow::Begin(unsigned argument) {
    if (argument==5 || argument>9) return false;
    if (state_ != State::idle && state_ != State::finished) return false;
    const auto serial = snapshot_.serial + 1;
    snapshot_ = {};
    snapshot_.serial = serial;
    snapshot_.argument = argument;
    snapshot_.running = true;
    preparation_ = sleep_checks[0];
    state_ = State::begin;
    return true;
}

void RoomConversationFlow::ReturnToIntroduction() {
    if(state_!=State::playing || !snapshot_.running || snapshot_.argument!=2)
        throw std::logic_error("No active introduction to resume");
    // (12,5) returns from mode 3 to mode 2. Run the normal approach again,
    // retaining the serial and owner of the menu command.
    snapshot_.topic_pc=0;
    state_=State::begin;
}

bool RoomConversationFlow::BeginNamedContact(unsigned actor, unsigned argument) {
    // Same sequence of actor requests, based at each script's mood check.
    if (actor<1 || actor>=sleep_checks.size() || (argument>2 && argument<6) || !Begin(argument)) return false;
    preparation_=sleep_checks[actor];
    return true;
}

void RoomConversationFlow::AskActor(unsigned command, unsigned site) {
    request_site_ = site;
    request_ = current_command_ = command;
    started_ = false;
    state_ = State::wait_actor;
}

void RoomConversationFlow::Advance(const RoomConversationFrame& f, const std::function<bool()>& query_region,
                                  const std::function<bool()>& approach_done,
                                  const std::function<bool()>& direct_approach) {
    wide_camera_ = false;
    start_approach_ = false;
    close_camera_ = false;
    request_.reset();
    interrupt_requested_ = false;
    for (;;) {
        switch (state_) {
        case State::begin:
            // Case 2 first calls 8D524. The ordinary awake branch then
            // checks GAME19, GAME27 and GAME45 at the start of 8D8CB.
            if (f.mood == 4 || f.mood == 5) {
                state_=State::sleep_check;
                return;
            }
            if (snapshot_.argument == 4) { // 8DF16 skips 8D8CB after the mood check.
                state_ = State::choose;
                return;
            }
            if (!query_region() || f.interrupt || f.locked) {
                state_ = State::attention;
                return;
            }
            state_ = State::television;
            break;
        case State::television:
            // Only action 6 calls 8D868(false). After standing, GAME28
            // is sampled again before the actor can switch the TV off.
            if (snapshot_.argument==6 && !f.scene && f.television) {
                posture_.Begin(1);
                after_posture_=State::television;
                state_=State::posture;
            } else state_=State::lamp;
            break;
        case State::lamp:
            // 2192 supplies the current place kind. 8D7E8 returns before GAME36/GAME40 away from home.
            if (f.scene != 0) {
                state_ = State::face;
                break;
            }
            wanted_lamp_ = f.period < 1 || f.period > 3;
            if (wanted_lamp_ != f.lamp) {
                posture_.Begin(1);
                state_ = State::posture;
                after_posture_ = State::lamp;
                break;
            }
            state_ = State::face;
            break;
        case State::face:
            // GAME19 at 8D784 also records the actual nearest region centre
            // outside. GAME17 uses this saved query after the ASC186 return.
            after_posture_ = query_region() ? State::face : State::outside;
            // G9A7B and the matching four tables request an upright
            // posture for outings and exchanges even in the near region.
            if (after_posture_==State::outside || snapshot_.argument>=3) posture_.Begin(1);
            else posture_.Begin(std::nullopt);
            if (after_posture_ == State::outside) wide_camera_ = true; // 8D7A5
            state_ = State::posture;
            break;
        case State::posture:
            if (!posture_.Advance(f)) {
                request_=posture_.command();
                if (request_) request_site_=preparation_+posture_.site_offset();
                interrupt_requested_=posture_.interrupt();
                return;
            }
            state_ = State::posture_done;
            break;
        case State::posture_done:
            if (after_posture_==State::television) {
                if (f.television) return AskActor(156,preparation_+0x39e);
                state_=State::lamp;
                break;
            }
            if (after_posture_ == State::lamp) {
                if (f.lamp != wanted_lamp_)
                    return AskActor(wanted_lamp_ ? 153 : 154,
                                    preparation_+(wanted_lamp_ ? 0x32d : 0x339));
                state_ = State::face;
                break;
            }
            if (after_posture_ == State::outside) {
                // Check the saved GAME19 centre after the second query. In scene 8
                // the walk and centre can share a rectangle without crossing an edge.
                if (f.posture==0 && f.crossing_blocker && !(direct_approach && direct_approach())) return;
                return AskActor(186, preparation_+0x290);
            }
            return AskActor(178, preparation_+0x277);
        case State::wait_actor:
            if (f.started == current_command_) started_ = true;
            if (started_ && f.ready) state_ = State::resume_actor;
            return;
        case State::resume_actor:
            if (current_command_ == 186) {
                start_approach_ = true; // GAME17 at 8D7BF, then wait one tick
                state_ = State::approach_wait;
                return;
            }
            state_ = current_command_ == 178 ? State::zoom : current_command_==156 ? State::lamp : State::face;
            break;
        case State::approach_wait:
            if (!approach_done()) return; // GAME18 at 8D7C8, wait one tick and poll again
            state_ = State::zoom;
            break;
        case State::zoom:
            // 8D91B requests GAME44(1) on return from either path.
            close_camera_ = true;
            delay_ = 15;
            state_ = State::zoom_wait;
            return;
        case State::zoom_wait:
            if (--delay_ == 0) state_ = State::choose; // 8DF10 dispatches on the saved argument.
            return;
        default:
            return;
        }
    }
}

void RoomConversationFlow::FinishSleepCheck(bool wake) {
    if (state_!=State::sleep_check) return;
    snapshot_.wake_accepted=wake;
    if (wake) state_=State::begin; // 8D595 has already reset the actor's mood.
    else Finish(); // 8DEFE goes straight back to the room without a topic.
}

void RoomConversationFlow::FinishAttention() {
    if (state_ == State::attention) state_ = State::television;
}

void RoomConversationFlow::Play(unsigned pc) {
    snapshot_.topic_pc = pc;
    state_ = State::playing;
}

void RoomConversationFlow::Finish() {
    snapshot_.running = false;
    snapshot_.completed = true;
    state_ = State::finished;
}

void RoomConversationFlow::Boundary(unsigned pc) {
    snapshot_.running = false;
    snapshot_.boundary_pc = pc;
    state_ = State::boundary;
}

void RoomConversationFlow::UnwindContact() {
    if (state_!=State::playing || !snapshot_.running)
        throw std::logic_error("No active room conversation to unwind");
    snapshot_.running=false;
    state_=State::finished;
}

void RoomConversationFlow::ReleaseBoundary() {
    if (state_ == State::boundary) state_ = State::finished;
}

}
