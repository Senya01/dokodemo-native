#pragma once
#include "controller_input.h"
#include "profile_fields.h"
#include "ksc_save_graph.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dokodemo::gameplay {
struct RoomInventoryItem {
    int slot=-1, id=-1, category=1, year=0, month=0, day=0;
    std::array<std::uint32_t,10> fields{}; // KSC tags and scalar payloads of this inventory row.
    std::string name, description;  // CP932 after the script's giver substitution.
};

struct RoomGiftEvent {
    unsigned id;
    int argument;
};

class RoomInventory {
public:
    static constexpr int slot_count=170;
    bool Load(const std::filesystem::path& game_directory,std::string& error);
    int AwardGift(unsigned actor,unsigned choice,std::string_view nickname,int year,int month,int day);
    int AwardGiftOnDate(unsigned actor,unsigned choice,std::string_view nickname,std::uint32_t bcd_date);
    void StoreOutingGift(int slot,unsigned id,unsigned property,std::uint32_t bcd_date,
                         std::string name,std::string description);
    KscSaveValue SaveRow(unsigned slot) const;
    std::vector<unsigned> ExchangeableGifts() const;
    KscSaveValue OfferGift(unsigned slot) const;
    unsigned GiftDestination(unsigned offered) const;
    RoomInventory WithGiftSwap(unsigned slot,const KscSaveValue& gift,std::uint32_t date) const;
    KscSaveValue SaveTable() const;
    void RestoreSaveTable(const KscSaveValue& table);
    std::uint32_t PlacementWord(int slot,unsigned field) const;
    void SetPlacementWord(int slot,unsigned field,std::uint32_t word);
    void Open(int requested_slot,std::uint32_t held_buttons,bool away=false,
              const DirectionRepeats::Samples& samples={});
    // GAME67 uses the same MOCHIMONO screen with its own SELECT and event.
    void OpenGift(int requested_slot,std::uint32_t held_buttons,
                  const DirectionRepeats::Samples& samples={});
    bool offering() const { return mode_==Mode::offer; }
    bool viewing_gift() const { return mode_==Mode::received; }
    std::optional<RoomGiftEvent> TakeGiftEvent();
    // The room fade owner can hold the open gate while its surface is still covered.
    void Step(std::uint32_t buttons,bool fade_complete=true);
    bool visible() const { return phase_!=Phase::idle && phase_!=Phase::closed; }
    bool closed() const { return phase_==Phase::closed; }
    bool closing() const { return phase_==Phase::closing; }
    bool opening() const { return phase_==Phase::opening; }
    bool list_ready() const { return phase_==Phase::list; }
    bool actions_ready() const { return phase_==Phase::actions; }
    bool actions_visible() const { return phase_==Phase::action_open || phase_==Phase::actions || phase_==Phase::action_close; }
    unsigned action_clip() const { return phase_==Phase::action_close ? 14 : 13; }
    unsigned action_frame() const { return action_frame_; }
    std::vector<unsigned> TakeEffects();
    const ProfileConfirmation& confirmation() const { return confirmation_; }
    int active_confirmation() const {
        return phase_==Phase::confirm && confirmation_.active() ? int(confirmation_.cursor()) : -1;
    }
    int active_discard_choice() const { return offering() ? -1 : active_confirmation(); }
    unsigned filter() const { return filter_; }
    unsigned action_count() const { return offering()?2:viewing_gift()?0:5-first_action_; }
    unsigned action_cursor() const { return action_cursor_; }
    unsigned selection() const { return selection_; }
    float scroll_offset() const;
    unsigned count() const { return static_cast<unsigned>(visible_rows_.size()); }
    const RoomInventoryItem* item_at(unsigned visible_index) const;
    const RoomInventoryItem* selected_item() const { return item_at(selection_); }
    const RoomInventoryItem* slot_item(int slot) const;
    static std::string_view ActionLabel(unsigned index);
    std::string_view VisibleActionLabel(unsigned row) const;
    unsigned requested_action() const { return event_; }
    const RoomInventoryItem* action_item() const { return event_ ? slot_item(event_slot_) : nullptr; }
    void CompleteAction();
private:
    enum class Phase { idle,opening,list,action_open,actions,action_close,confirm,pending,closing,closed };
    enum class Mode { bag,offer,received };
    Mode mode_=Mode::bag;
    std::optional<RoomGiftEvent> gift_event_;
    void OpenList(Mode mode,int requested_slot,std::uint32_t held_buttons,bool away,
                  const DirectionRepeats::Samples& samples);
    struct Gift { unsigned id=0, property=0; std::string name,description; };
    std::array<std::array<Gift,5>,5> gifts_{};
    bool loaded_=false;
    Phase phase_=Phase::idle;
    std::array<RoomInventoryItem,slot_count> slots_{};
    std::vector<unsigned> visible_rows_;
    unsigned filter_=1,selection_=0,first_action_=0,action_cursor_=0,action_frame_=0,event_=0;
    float gift_scroll_=0, gift_target_=0;
    int event_slot_=-1;
    std::uint32_t previous_=0;
    DirectionRepeats directions_;
    ProfileConfirmation confirmation_;
    std::vector<unsigned> effects_;
    void OpenActions(unsigned cursor);
    void Rebuild();
    void Queue(unsigned event);
};
} // namespace dokodemo::gameplay
