#include "room_activity_phase.h"
#include "recovered/rng_native.h"
#include <stdexcept>

namespace dokodemo::gameplay {
namespace {
// 2919 calls builtin 11 with the inclusive range width.
unsigned Between(unsigned lower, unsigned upper, recovered::RngNativeOwner& rng) {
    return lower + rng.NextC3234() % (upper - lower + 1);
}
int SignedCalendarMinute(std::uint32_t value) {
    const int payload = static_cast<int>(value & 0x0fffffffu);
    return payload & 0x08000000 ? payload - 0x10000000 : payload;
}

std::uint32_t StartOfDay(std::uint32_t value) {
    const int minute = SignedCalendarMinute(value);
    return static_cast<std::uint32_t>(minute - minute % 1440) & 0x0fffffffu;
}

bool Sleeping(int mood) { return mood == 4 || mood == 5; }
}

void RoomActivityPhase::SetSleepDeadline(std::uint32_t now, recovered::RngNativeOwner& rng) {
    const auto clock = now % 1440;
    // 135DD uses 135CA's inclusive 21:00..07:00 window. Outside it
    // the next sleep deadline is relative to midnight.
    sleep_ = clock >= 21 * 60 || clock <= 7 * 60
        ? now + Between(5, 10, rng)
        : now - clock + Between(21 * 60, 1439, rng);
}

void RoomActivityPhase::ResetRestTimes(std::uint32_t now, int mood, recovered::RngNativeOwner& rng) {
    if (!Sleeping(mood)) SetSleepDeadline(now,rng);
    quiet_ = now + Between(2, 4, rng); // 13652
}

bool RoomActivityPhase::RegisterFirstDay(std::uint32_t minute) {
    return !registered_midnight_ && day_number_ == 0 && RegisterDay(minute);
}

bool RoomActivityPhase::RegisterDay(std::uint32_t minute) {
    // 1B36..1B53 returns before the daily callbacks for a disabled stay.
    if (last_day_ == 0) day_number_ = -1;
    if (day_number_ < 0) return false;

    const auto midnight = StartOfDay(minute);
    const int current = SignedCalendarMinute(midnight);
    const int previous = SignedCalendarMinute(registered_midnight_.value_or(0));
    int next = day_number_;
    if (!registered_midnight_) {
        ++next; // G59A5 starts as integer zero.
    } else if (previous < current) {
        // 1BB3 compares against a tagged calendar-minute sum, before the day limit.
        const int limit = SignedCalendarMinute(static_cast<unsigned>(previous) + 20160u);
        if (current >= limit) {
            next = -1;
        } else {
            // Only the penultimate day adds the elapsed whole days (1BD3..1BF3).
            next += next == last_day_ - 1 ? (current - previous) / 1440 : 1;
            next = SignedCalendarMinute(static_cast<unsigned>(next));
            if (next > last_day_) next = -1;
        }
    } else if (current < previous) {
        next = -1;
    }
    if (next == day_number_) return false;
    day_number_ = next;
    if (next >= 0) registered_midnight_ = midnight; // 1C34..1C42
    return true;
}

std::array<KscSaveValue,2> RoomActivityPhase::DaySaveWords() const {
    std::array<KscSaveValue,2> words{};
    words[0].word = 0x20000000u | (static_cast<unsigned>(day_number_) & 0x0fffffffu);
    words[1].word = registered_midnight_ ? (0x30000000u | *registered_midnight_) : 0x20000000u;
    return words;
}

void RoomActivityPhase::ValidateDaySaveWords(const std::array<KscSaveValue,2>& words) {
    for (const auto& value : words)
        if (!value.text.empty() || !value.children.empty())
            throw std::invalid_argument("Expected scalar room day fields");
    const int day = SignedCalendarMinute(words[0].word);
    if ((words[0].word >> 28) != 2u || day < -1)
        throw std::invalid_argument("Invalid room day type");
    if (words[1].word == 0x20000000u && (day == 0 || day == -1)) return;
    if (day == 0 || (words[1].word >> 28) != 3u || SignedCalendarMinute(words[1].word) % 1440 != 0)
        throw std::invalid_argument("Invalid registered room day or midnight");
}

void RoomActivityPhase::RestoreDaySaveWords(const std::array<KscSaveValue,2>& words) {
    ValidateDaySaveWords(words);
    day_number_ = SignedCalendarMinute(words[0].word);
    if (words[1].word == 0x20000000u)
        registered_midnight_.reset();
    else
        registered_midnight_ = words[1].word & 0x0fffffffu;
}

std::array<KscSaveValue,2> RoomActivityPhase::ProgressionSaveWords() const {
    return {KscSaveValue{0x20000000u | unsigned(last_day_),{},{}},
            KscSaveValue{0x20000000u | unsigned(scheduled_return_day_),{},{}}};
}

void RoomActivityPhase::RestoreProgressionSaveWords(const std::array<KscSaveValue,2>& words) {
    for (const auto& w : words)
        if ((w.word & 0xf8000000u)!=0x20000000u || !w.text.empty() || !w.children.empty())
            throw std::invalid_argument("Invalid actor stay or scheduled return day");
    last_day_=int(words[0].word & 0x0fffffffu);
    scheduled_return_day_=int(words[1].word & 0x0fffffffu);
}

unsigned RoomActivityPhase::ScheduledEvent(unsigned flags) const {
    const auto day=day_number();
    if (day==1 && !(flags&1)) return 1;
    if (day==scheduled_return_day_ && !(flags&0x80)) return 7;
    if (last_day_==14) {
        if (day>=last_day_-1 && !(flags&2)) return 2;
        if (day==last_day_ && !(flags&4)) return 3;
    } else if (last_day_>14) {
        if (!(flags&8)) return 6;
        if (day>=last_day_-1 && !(flags&0x10)) return 4;
        if (day>=last_day_ && !(flags&0x20)) return 5;
    }
    return 0;
}

void RoomActivityPhase::Enter(std::uint32_t now, recovered::RngNativeOwner& rng) {
    if (state_ != State::unloaded) return;
    RegisterFirstDay(now);
    // 8DDF5 initializes all four rest/activity deadlines and 2868, in order,
    // before 8DE14 dispatches the first-day introduction.
    ResetRestTimes(now, 0, rng);
    long_action_ = now + Between(30, 240, rng); // 1366F
    short_action_ = now + Between(30, 60, rng); // 13686
    next_event_ = now + Between(15, 120, rng); // 89787 -> 1A88
    state_ = State::introduction;
}

void RoomActivityPhase::EnterUnscheduledLoop() {
    // 8DE30 sets case 1; 8DE3B clears 9A79. There is no farewell or sixty-tick delay.
    if (state_ != State::introduction) throw std::logic_error("Unexpected resumed room loop");
    entry_delay_=1;
    state_=State::return_wait;
}

bool RoomActivityPhase::BeginInvitation(std::uint32_t now) {
    if (state_!=State::invitation) return false;
    // The menu can defer 8D4CC(2,6) after the timer check. No action
    // owns the old date yet. Restore 8DE7C priority before admission.
    if (StartOfDay(now)!=registered_midnight_) {
        state_=State::calendar;
        return false;
    }
    return BeginOrdinary();
}

bool RoomActivityPhase::BeginOrdinary() {
    if (state_ == State::unloaded || state_ == State::introduction || state_ == State::calendar ||
        state_ == State::calendar_after_action || state_ == State::ordinary || state_ == State::other_source_path)
        return false;
    // The event's 8DA49 (KSC 1C) unwinds the suspended VM wait to
    // the enclosing loop. It has no actor opcode of its own.
    current_.remaining_ticks = 0;
    control_request_.reset();
    interrupt_=false;
    state_ = State::ordinary;
    return true;
}

void RoomActivityPhase::FinishDayRegistration(bool scheduled) {
    if (state_ != State::calendar && state_ != State::calendar_after_action)
        throw std::logic_error("No calendar turn to resume");
    // 8DE89 resumes the same turn after 1B34. A day without a scheduled
    // scene at 8E038 still has the full 8DE68 wait ahead of it.
    if (state_ == State::calendar) entry_delay_ = 1;
    state_ = scheduled ? State::ordinary : State::return_wait;
}

void RoomActivityPhase::ResumeRoomTurn() {
    if (state_ == State::ordinary) {
        entry_delay_ = 1;
        state_ = State::return_wait;
    }
}

void RoomActivityPhase::ReturnToRoom(std::uint32_t now, int mood, recovered::RngNativeOwner& rng,
                                     bool reset_contact_timer) {
    if (state_ != State::introduction && state_ != State::ordinary) return;
    // 89A69 precedes 8D932(false). Only the two rest deadlines are reset
    // here; 3DF5/3DF6 retain their actual first-room values.
    if (reset_contact_timer) next_event_ = now + Between(15, 120, rng);
    ResetRestTimes(now, mood, rng);
    // 8D9BB -> 8D4CC sets 9A76=1 and 9A79=true. On entry to that case
    // 8DE63 clears 9A79 and 8DE68 waits 60 KSC updates.
    first_after_cleanup_ = true; // 8D948
    entry_delay_ = 60;
    // 8E02B checks 1B34 after 8D932(false), before waiting or accepting
    // another contact. The ambient check at 8DE7C runs after that wait.
    state_ = StartOfDay(now)==registered_midnight_ ? State::return_wait : State::calendar_after_action;
}

void RoomActivityPhase::OtherPath(unsigned pc) {
    alternate_pc_ = pc;
    state_ = State::other_source_path;
}

void RoomActivityPhase::ObserveActor(std::optional<unsigned> started, bool ready) {
    if (state_==State::wait_actor) {
        // B1D4 posts the new request. Its actor update runs 24700 and
        // resets the old command's 258/25E before a new receipt can count.
        if (!current_.started_command && started && started==current_.selected_command) {
            current_.started_command=started;
            if (!first_started_) first_started_=started;
        }
        if (current_.started_command && ready) {
            current_.actor_wait_released=true;
            state_=State::resume_actor;
        }
    } else if (state_==State::wait_control) {
        if (started==control_actor_) control_started_=true;
        if (control_started_ && ready) state_=State::resume_control;
    } else if (state_==State::prepare_control) {
        posture_.ObserveActor(started,ready);
    }
}

void RoomActivityPhase::Advance(std::uint32_t now, const RoomActivityFrame& frame,
                                recovered::RngNativeOwner& rng) {
    mood_write_.reset();
    control_request_.reset();
    interrupt_=false;
    switch (state_) {
    case State::return_wait:
        if (--entry_delay_) return;
        break;
    case State::wait_actor:
    case State::wait_control:
        return ObserveActor(frame.started,frame.ready);
    case State::resume_actor:
        // 1E768 wakes the suspended caller. The next scheduler update
        // resumes at 1384B before 2919 can consume the random draw.
        return StartPause(rng);
    case State::prepare_control:
        return PrepareControl(now,frame,rng);
    case State::resume_control:
        if (control_==Control::promotion) {
            // 13877 waited for ASC 288. Resume at 138A5 without repeating the rest check.
            state_=State::select;
            return;
        }
        // 1379B waits separately for both switches, the position and the
        // heading. The second random choice is made after the first return.
        if (control_==Control::tv_off) return StartControl(Control::lamp_off,now,frame,rng);
        if (control_==Control::lamp_off) return StartControl(Control::sleep_place,now,frame,rng);
        if (control_==Control::sleep_place) return StartControl(Control::sleep_heading,now,frame,rng);
        if (control_==Control::sleep_heading) return StartControl(Control::lie_down,now,frame,rng);
        if (control_==Control::light) {
            if (control_actor_!=157) return RequestControl(157,0x1388b);
            return CheckRest(now,frame,rng);
        }
        // 1380A uses the time sampled at 136AA before ASC162. The new
        // deadline, in contrast, is relative to the actual return time.
        if (control_==Control::long_action && rest_sample_>=short_action_)
            return StartControl(Control::short_action,now,frame,rng);
        return FinishRest(frame.mood,frame.mood_age,frame.scene);
    case State::pause:
        if (--current_.remaining_ticks) return;
        // 13856 -> 138A9 -> 8DEEA -> 8E067 restores the loop frame.
        // 9A79 was cleared at the initial 8DE63. It stays clear through
        // these ordinary turns; there is no second 60-tick entry wait.
        break;
    default:
        return;
    }
    CheckRoomTurn(now,frame,rng);
}

void RoomActivityPhase::CheckRoomTurn(std::uint32_t now, const RoomActivityFrame& frame,
                                      recovered::RngNativeOwner& rng) {
    // Cold event switches 9A78/9A7A are false. A changed calendar day
    // re-enters 1B34's daily event owner.
    if (StartOfDay(now) != registered_midnight_) {
        state_ = State::calendar;
        return;
    }
    if (now >= next_event_) {
        // 8DEA9 checks the mood before the outing deadline. A sleeping
        // actor only resets the timer. An awake actor calls 8D4CC(2,6).
        if (!Sleeping(frame.mood)) {
            state_=State::invitation;
            return;
        }
        next_event_=now+Between(15,120,rng);
        return CheckRest(now,frame,rng);
    }
    if (frame.scene) {
        if (frame.outing_deadline && now > *frame.outing_deadline) {
            state_ = State::return_home; // 125A1 -> 8DED9 -> 8D4CC(2,4)
            return;
        }
        // 8D7DA returns false for the nonzero place type. 1387B skips 157.
        return CheckRest(now,frame,rng);
    }
    wanted_lamp_ = frame.period < 1 || frame.period > 3;
    if (!Sleeping(frame.mood) && wanted_lamp_ != frame.lamp)
        return StartControl(Control::light,now,frame,rng);
    CheckRest(now,frame,rng);
}

void RoomActivityPhase::StartControl(Control control, std::uint32_t now, const RoomActivityFrame& frame,
                                     recovered::RngNativeOwner& rng) {
    if (control==Control::tv_off && !frame.television) control=Control::lamp_off;
    if (control==Control::lamp_off && !frame.lamp) control=Control::sleep_place;
    control_=control;
    if (control==Control::sleep_place) return RequestControl(Between(157,161,rng),0x137b1);
    if (control==Control::sleep_heading) return RequestControl(Between(178,185,rng),0x137c3);
    if (control==Control::long_action) long_action_=now+Between(30,240,rng); // 137EB
    if (control==Control::short_action) short_action_=now+Between(30,60,rng); // 13815
    state_=State::prepare_control;
    posture_.Begin(control==Control::lie_down ? 7 : control==Control::wake ? 3 : 1);
    PrepareControl(now,frame,rng);
}

void RoomActivityPhase::PrepareControl(std::uint32_t now, const RoomActivityFrame& f,
                                       recovered::RngNativeOwner& rng) {
    if (!posture_.Advance({f.lamp,f.locked,f.posture,f.interrupt,f.period,f.mood,f.started,f.ready,f.scene})) {
        interrupt_=posture_.interrupt();
        control_request_=posture_.command();
        control_site_=interrupt_ ? 0x8d5c1 : 0x8d524+posture_.site_offset();
        return;
    }
    switch (control_) {
    case Control::tv_off:
        if (!f.television) return StartControl(Control::lamp_off,now,f,rng);
        return RequestControl(156,0x8d8c2);
    case Control::lamp_off:
        if (!f.lamp) return StartControl(Control::sleep_place,now,f,rng);
        return RequestControl(154,0x8d85d);
    case Control::sleep_place:
    case Control::sleep_heading:
    case Control::promotion:
        throw std::logic_error("Unexpected posture wait for a direct room command");
    case Control::lie_down:
        mood_write_=4;
        dream_=now+Between(5,10,rng); // 1363C, measured from the actual return
        return FinishRest(4,0,f.scene);
    case Control::wake:
        mood_write_=3;
        SetSleepDeadline(now,rng);
        // 1373F returns true, so 1389C leaves the turn before 1357E/1383D.
        entry_delay_=1;
        state_=State::return_wait;
        return;
    case Control::light:
        if (f.lamp==wanted_lamp_) return CheckRest(now,f,rng);
        return RequestControl(wanted_lamp_ ? 153 : 154,wanted_lamp_ ? 0x8d851 : 0x8d85d);
    case Control::long_action:
        // The room applies 137F9's 206D(0,true) before requesting ASC162.
        return RequestControl(162,0x13801);
    case Control::short_action:
        // G9692 has the two checked entries in this order.
        return RequestControl(rng.NextC3234()%2 ? 171 : 168,0x1382a);
    }
}

void RoomActivityPhase::RequestControl(unsigned command,unsigned site) {
    control_request_=control_actor_=command;
    control_site_=site;
    control_started_=false;
    state_=State::wait_control;
}

void RoomActivityPhase::RefuseControl() {
    if (interrupt_ || control_request_) OtherPath(control_site_);
}

void RoomActivityPhase::CheckRest(std::uint32_t now, const RoomActivityFrame& frame,
                                  recovered::RngNativeOwner& rng) {
    const auto scene=frame.scene;
    int mood=frame.mood;
    const auto time = now % 1440;
    const bool quiet_hours = time >= 20 * 60 || time <= 8 * 60;
    const bool sleep_hours = time >= 21 * 60 || time <= 7 * 60;
    // 1369C handles early mood transitions before its scene switch. Each
    // early false return goes straight to 1357E, bypassing the later timers.
    if (quiet_hours && now >= quiet_ && mood == 0) {
        mood_write_ = mood = 3;
    } else if (!quiet_hours && mood == 3) {
        mood_write_ = mood = 0;
    } else if (scene == 0 && Sleeping(mood) && !sleep_hours) {
        return StartControl(Control::wake,now,frame,rng);
    } else if (scene == 0 && now >= sleep_) {
        if (Sleeping(mood) && now>=dream_) {
            mood= rng.NextC3234()%5==0 ? 5 : 4;
            mood_write_=mood;
            dream_=now+Between(5,10,rng);
        } else if (mood == 3) return StartControl(Control::tv_off,now,frame,rng);
        // 13798 returns false immediately for the other moods.
    } else if (scene == 0 && now >= long_action_) {
        rest_sample_=now;
        return StartControl(Control::long_action,now,frame,rng);
    } else if (scene == 0 && now >= short_action_) {
        return StartControl(Control::short_action,now,frame,rng);
    }

    FinishRest(mood,frame.mood_age,frame.scene);
}

void RoomActivityPhase::FinishRest(int mood, unsigned mood_age, unsigned scene) {
    if ((mood == 1 || mood == 2) && mood_age > 600)
        mood_write_ = 0; // 1357E -> 2151(0)
    // 13857 runs after 1357E. An outing leaves G5994 set until the first
    // ordinary home turn. Clear it at dispatch, before waiting for the actor.
    if (!scene && promotion_pending_) {
        promotion_pending_=false;
        control_=Control::promotion;
        return RequestControl(288,0x1386d);
    }
    state_ = State::select;
}

void RoomActivityPhase::StartPause(recovered::RngNativeOwner& rng) {
    // 1384B/1384D -> 2919 passes 31 to builtin 11. An empty result from
    // 13554 skips only builtin23, and reaches the very same random delay.
    current_.pause_ticks = Between(30, 60, rng);
    current_.remaining_ticks = current_.pause_ticks;
    state_ = State::pause;
}

void RoomActivityPhase::FinishSelection(const RoomActivityInputs& inputs, const RoomActivitySelection& choice,
                                       bool accepted, recovered::RngNativeOwner& rng) {
    if (state_ != State::select) return;
    const unsigned serial = current_.serial + 1;
    current_ = {};
    current_.serial = serial;
    current_.inputs = inputs;
    current_.selected_row = choice.selected_row;
    current_.selected_command = choice.command;
    current_.eligible_rows = static_cast<unsigned>(choice.rows.size());
    current_.effective_field58 = choice.effective_field58;
    first_after_cleanup_ = false; // 13563, including the empty-list path.
    if (!choice.command) return StartPause(rng);
    if (!accepted) return OtherPath(0x13573);
    state_ = State::wait_actor;
}
}
