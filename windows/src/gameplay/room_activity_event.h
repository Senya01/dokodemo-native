#pragma once
#include "room_pending_topics.h"
#include "room_messages.h"
#include "ksc_save_graph.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dokodemo::recovered { class RngNativeOwner; }
namespace dokodemo::gameplay {

// Each script calls the same invitation twice, first for a new destination,
// then for an existing one. The selectors and the VM share this entry.
inline constexpr std::array<unsigned,5> home_invitation_entries{
    0x12f39,0x13983,0x13559,0x13fcb,0x13ad4
};

inline constexpr std::array<unsigned,5> outing_gift_entries{
    0x12c61,0x136a7,0x13281,0x13ced,0x137f4
};

// Current script descriptor CT243F[0], CT243F[1][0], and the transfer
// timestamp written to CT3DE7. The scene manager owns the loaded selector.
struct RoomContactLocation {
    unsigned scene=0, descriptor_id=0, kind=0;
    std::optional<std::uint32_t> transfer_minute;
    std::function<void(std::uint32_t)> stamp_transfer_minute;
    std::function<unsigned(unsigned,recovered::RngNativeOwner&)> select_home_offer;
    std::function<std::uint32_t()> current_minute;
    std::function<unsigned()> current_destination_id;
};

struct RoomEventSelection {
    std::optional<unsigned> topic_pc;
    unsigned boundary_pc = 0;
    std::optional<unsigned> selected_row;
    std::vector<unsigned> eligible_rows;
    bool finished = false;
    bool greeting = false;
    bool queued = false;
    unsigned progress_on_success = 0;
};

// Builtin 60 scans a script-owned callback table. The caller owns which
// category to test and what to do with the selected callback.
class RoomTopicTable {
  public:
    enum class Actor : unsigned { toro, robo, usagi, inu, kaeru };
    bool Load(const std::filesystem::path& directory, Actor actor,
              std::uint32_t packed_birthday, std::string& error);
    RoomEventSelection Select(unsigned key, bool mask, recovered::RngNativeOwner& rng);
    std::vector<unsigned> Callbacks() const;
    void RecordConsumedRows(std::array<std::uint32_t,5>& words) const;
    void RemoveConsumedRows(const std::array<std::uint32_t,5>& words);
  private:
    struct Row { unsigned category; std::vector<unsigned> entries; bool present = true; };
    std::vector<Row> rows_;
    unsigned capacity_ = 0;
};

// The main flow owns admission and the camera. The topic owner supplies
// the actual callback and farewell returns.
class RoomActivityEvent {
  public:
    bool Load(const std::filesystem::path& post_profile, std::uint32_t packed_birthday, std::string& error,
              RoomTopicTable::Actor actor=RoomTopicTable::Actor::toro);
    RoomEventSelection SelectCatalogTopic(unsigned key, bool mask, recovered::RngNativeOwner& rng);
    void SetStayDay(int day, int last_day, unsigned progress);
    RoomEventSelection SelectPenultimateTopic(recovered::RngNativeOwner& rng);
    void BindPartnerTopic(std::function<std::optional<unsigned>()> select) { partner_topic_=std::move(select); }
    RoomEventSelection SelectPartnerTopic() const;
    RoomEventSelection SelectNamedTravelEvent(std::uint32_t minute, RoomContactLocation location,
                                           recovered::RngNativeOwner& rng);
    unsigned home_offer_mode() const { return home_offer_mode_.value(); }
    RoomEventSelection SelectDayGroup(recovered::RngNativeOwner& rng);
    KscSaveValue ContactCountSaveWord() const;
    unsigned total_contacts() const { return total_contacts_; }
    static void ValidateContactCount(const KscSaveValue& word);
    void RestoreContactCount(const KscSaveValue& word);
    KscSaveValue HomeCounterSaveTable() const;
    static void ValidateHomeCounter(const KscSaveValue& table);
    void RestoreHomeCounter(const KscSaveValue& table);
    void PrepareTopicHistoryForSave();
    KscSaveValue TopicHistorySaveTable() const;
    void RestoreTopicHistory(const KscSaveValue& table);
    KscSaveValue OutingCounterSaveTable() const;
    static void ValidateOutingCounter(const KscSaveValue& table);
    void RestoreOutingCounter(const KscSaveValue& table);
    KscSaveValue MessageCounterSaveTable() const;
    static void ValidateMessageCounter(const KscSaveValue& table);
    void RestoreMessageCounter(const KscSaveValue& table);
    RoomMessages& messages() { return messages_; }
    const RoomMessages& messages() const { return messages_; }
    using DiarySelection=std::function<void(std::uint32_t,recovered::RngNativeOwner&)>;
    void BindDiarySelection(DiarySelection select) { diary_selection_=std::move(select); }
    void ResetMessageDay(std::uint32_t minute);
    void StartActorScript(std::uint32_t minute);
    void ResumeDay(std::uint32_t registered_minute);
    void FinishIntroduction(std::uint32_t minute);
    unsigned last_location_check() const { return location_check_; }
    void Enqueue(std::optional<unsigned> current_topic) { pending_callbacks_.Enqueue(current_topic); }
    void HomeInvitationReturned();
    void OutingGiftReturned(bool handled);
    unsigned FinishConversation(std::uint32_t minute, bool count_contact = true,
                                recovered::RngNativeOwner* rng = nullptr);
    // Scheduled events and the other actors have their own topic dispatchers.
    unsigned FinishExternalContact(std::uint32_t minute, bool count_contact, recovered::RngNativeOwner* rng = nullptr);
    unsigned RecordVisitorContact(std::uint32_t minute, recovered::RngNativeOwner* rng = nullptr);
    RoomEventSelection SelectConversation(unsigned month, unsigned day, std::uint32_t minute,
                                               recovered::RngNativeOwner& rng,
                                               const std::function<std::optional<bool>()>& first_contact_special = {},
                                               const std::function<void()>& begin_vocabulary = {},
                                               RoomContactLocation location = {},
                                               std::optional<std::uint32_t> contact_midnight = {});
    RoomEventSelection SelectTeaching(std::uint32_t minute, const std::function<void()>& begin_vocabulary = {},
                                      std::optional<std::uint32_t> contact_midnight = {});
    RoomEventSelection SelectFriendsAction(unsigned argument);
    RoomEventSelection SelectOuting(bool return_home = false);
    RoomEventSelection ResumeAfterGreeting(unsigned month, unsigned day, std::uint32_t minute,
                                          recovered::RngNativeOwner& rng,
                                          const std::function<std::optional<bool>()>& first_contact_special = {},
                                          const std::function<void()>& begin_vocabulary = {});
    RoomEventSelection ResumeAfterRejectedTopic(unsigned returned_topic, recovered::RngNativeOwner& rng,
                                               const std::function<std::optional<bool>()>& first_contact_special = {});
    // 89A6E may select a word-dependent handler. Resume only after its actual
    // false return. A topic or a missing dictionary input remains with its owner.
    RoomEventSelection ResumeAfterEmptyWordLookup(recovered::RngNativeOwner& rng);
  private:
    enum class Stage { unloaded, introduction, idle, greeting, queued, penultimate, partner, word, calendar, day, day_group, fallback, terminal, direct_menu };
    Stage stage_ = Stage::unloaded;
    RoomTopicTable::Actor actor_ = RoomTopicTable::Actor::toro;
    RoomTopicTable topic_table_;
    RoomPendingTopics pending_callbacks_;
    std::function<std::optional<unsigned>()> partner_topic_;
    std::optional<unsigned> pending_topic_;
    std::uint32_t cleanup_minute_ = 0, minute_ = 0, registered_day_ = 0, hour_topic_after_ = 0;
    unsigned stay_day_ = 1, last_day_ = 14, progress_ = 0;
    RoomContactLocation location_;
    std::array<std::uint32_t,5> saved_topic_rows_{};
    std::optional<std::uint32_t> home_timer_start_, outing_timer_start_;
    unsigned home_count_=0, home_interval_=10;
    unsigned outing_count_=0,outing_interval_=30,location_check_=0;
    RoomMessages messages_;
    DiarySelection diary_selection_;
    std::optional<std::uint32_t> message_timer_start_;
    unsigned counted_contacts_ = 0; // current G59C7 trigger count
    unsigned total_contacts_ = 0;   // G59CC, accumulated across timer resets
    void CountContact();
    unsigned CompleteContact(std::uint32_t minute, bool count_contact, recovered::RngNativeOwner* rng,
                             bool leave_menu=true);
    std::optional<unsigned> home_offer_mode_;
    RoomEventSelection CheckOutingGift(recovered::RngNativeOwner& rng);
    RoomEventSelection CheckHomeOffers(recovered::RngNativeOwner& rng);
    std::uint32_t CurrentMinute() const;
    bool teaching_ = false, hourly_topic_ = false, awaiting_cleanup_ = false;
    unsigned month_ = 0, day_ = 0;
    RoomEventSelection Continue(recovered::RngNativeOwner& rng);
    RoomEventSelection AfterQueue(recovered::RngNativeOwner& rng,
                                 const std::function<std::optional<bool>()>& first_contact_special);
    RoomEventSelection AfterPenultimate(recovered::RngNativeOwner& rng,
                                       const std::function<std::optional<bool>()>& first_contact_special);
    RoomEventSelection AfterPartner(recovered::RngNativeOwner& rng,
                                   const std::function<std::optional<bool>()>& first_contact_special);
    std::optional<RoomEventSelection> Begin(std::uint32_t minute, bool teaching,
                                            std::optional<std::uint32_t> contact_midnight);
    RoomEventSelection Dispatch(unsigned month, unsigned day, std::uint32_t minute,
                                recovered::RngNativeOwner& rng,
                                const std::function<std::optional<bool>()>& first_contact_special,
                                const std::function<void()>& begin_vocabulary);
    RoomEventSelection Teach(const std::function<void()>& begin_vocabulary);
    RoomEventSelection Choose(unsigned key, bool mask, recovered::RngNativeOwner& rng);
};
}
