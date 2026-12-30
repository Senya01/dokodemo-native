#pragma once
#include "room_activity_selector.h"
#include "room_conversation_flow.h"
#include "ksc_save_graph.h"
#include <array>

namespace dokodemo::gameplay {

struct RoomActivitySnapshot {
    unsigned serial = 0;
    RoomActivityInputs inputs{};
    std::optional<unsigned> selected_row, selected_command, started_command;
    unsigned pause_ticks = 0, remaining_ticks = 0, eligible_rows = 0;
    int effective_field58 = 0;
    bool actor_wait_released = false;
    unsigned boundary_pc = 0;
    std::optional<unsigned> waiting_control;
    // The active room supplies these alongside the activity on the same update.
    float subject_x = 0, camera_x = 0, tracking_x = 0;
    bool wide_view = false;
    bool secondary_loaded = false, secondary_visible = false;
    unsigned solar_tick = 0; // Seasonal clip position for the next scene draw.
};

struct RoomActivityFrame {
    unsigned period;
    bool lamp;
    int mood;
    unsigned mood_age, posture, interrupt;
    bool locked;
    std::optional<unsigned> started;
    bool ready;
    unsigned scene = 0;
    std::optional<std::uint32_t> outing_deadline; // 2875 for the current nonzero destination
    bool television = false;
};

// The ordinary room loop shared by the five companion scripts.
class RoomActivityPhase {
public:
    enum class State { unloaded, introduction, return_wait, select, wait_actor, resume_actor, pause,
                       prepare_control, wait_control, resume_control, ordinary, other_source_path,
                       invitation, return_home, calendar, calendar_after_action };
    // 1B34 returns whether the daily reset callbacks should run.
    bool RegisterDay(std::uint32_t minute);
    // Initial registration for callers entering a newly created room.
    bool RegisterFirstDay(std::uint32_t minute);
    int day_number() const { return day_number_; }
    std::array<KscSaveValue,2> DaySaveWords() const;
    static void ValidateDaySaveWords(const std::array<KscSaveValue,2>& words);
    void RestoreDaySaveWords(const std::array<KscSaveValue,2>& words);
    // G59A4 (last day of the stay), G59A6 (scheduled return day).
    std::array<KscSaveValue,2> ProgressionSaveWords() const;
    void RestoreProgressionSaveWords(const std::array<KscSaveValue,2>& words);
    unsigned ScheduledEvent(unsigned progress_flags) const; // 8979F -> 8DD91
    int last_day() const { return last_day_; }
    void Enter(std::uint32_t minute, recovered::RngNativeOwner& rng);
    void EnterUnscheduledLoop();
    void SetAmbientDeadline(std::uint32_t minute) { next_event_=minute; }
    void QueueShiritoriPromotion() { promotion_pending_=true; } // 8BF19, session-local G5994
    bool BeginOrdinary();
    bool BeginInvitation(std::uint32_t now);
    // An admitted action owns the registered date until its caller returns.
    std::optional<std::uint32_t> contact_midnight() const {
        return state_==State::ordinary ? registered_midnight_ : std::nullopt;
    }
    void FinishDayRegistration(bool scheduled);
    void ResumeRoomTurn();
    void ReturnToRoom(std::uint32_t minute, int mood, recovered::RngNativeOwner& rng,
                      bool reset_contact_timer = true);
    // Record a running actor's receipts without resuming the script or consuming a tick.
    void ObserveActor(std::optional<unsigned> started, bool ready);
    void Advance(std::uint32_t minute, const RoomActivityFrame& frame, recovered::RngNativeOwner& rng);
    std::optional<unsigned> control_command() const { return control_request_; }
    std::optional<unsigned> waiting_control() const {
        return state_==State::wait_control ? std::optional<unsigned>{control_actor_} : std::nullopt;
    }
    bool interrupt_requested() const { return interrupt_; }
    void RefuseControl();
    void FinishSelection(const RoomActivityInputs& inputs, const RoomActivitySelection& choice,
                         bool accepted, recovered::RngNativeOwner& rng);
    State state() const { return state_; }
    bool first_after_cleanup() const { return first_after_cleanup_; }
    std::optional<unsigned> first_started() const { return first_started_; }
    const RoomActivitySnapshot& snapshot() const { return current_; }
    std::optional<int> mood_write() const { return mood_write_; }
    unsigned alternate_pc() const { return alternate_pc_; }
private:
    int last_day_=14, scheduled_return_day_=0;
    State state_ = State::unloaded;
    RoomActivitySnapshot current_;
    int day_number_ = 0;
    std::optional<std::uint32_t> registered_midnight_;
    std::uint32_t next_event_ = 0, sleep_ = 0, dream_ = 0, quiet_ = 0, long_action_ = 0, short_action_ = 0;
    unsigned entry_delay_ = 0, alternate_pc_ = 0;
    enum class Control { light, long_action, short_action, tv_off, lamp_off, sleep_place, sleep_heading, lie_down, wake,
                         promotion };
    Control control_=Control::light;
    RoomPosture posture_;
    bool first_after_cleanup_=false, wanted_lamp_=false, control_started_=false, interrupt_=false;
    bool promotion_pending_=false;
    std::uint32_t rest_sample_=0;
    unsigned control_actor_=0, control_site_=0;
    std::optional<unsigned> control_request_;
    std::optional<unsigned> first_started_;
    std::optional<int> mood_write_;
    void CheckRoomTurn(std::uint32_t minute, const RoomActivityFrame& frame, recovered::RngNativeOwner& rng);
    void StartControl(Control control, std::uint32_t now, const RoomActivityFrame& frame, recovered::RngNativeOwner& rng);
    void PrepareControl(std::uint32_t now, const RoomActivityFrame& frame, recovered::RngNativeOwner& rng);
    void RequestControl(unsigned command, unsigned site);
    void CheckRest(std::uint32_t now, const RoomActivityFrame& frame, recovered::RngNativeOwner& rng);
    void FinishRest(int mood, unsigned mood_age, unsigned scene);
    void SetSleepDeadline(std::uint32_t minute, recovered::RngNativeOwner& rng);
    void StartPause(recovered::RngNativeOwner& rng);
    void ResetRestTimes(std::uint32_t minute, int mood, recovered::RngNativeOwner& rng);
    void OtherPath(unsigned pc);
};
}
