#pragma once
#include "cb2a_scene.h"
#include "controller_input.h"
#include "profile_adoption.h"
#include "profile_fields.h"
#include <array>
#include <string>
#include <string_view>

namespace dokodemo::recovered { class PackageView; class RngNativeOwner; }
namespace dokodemo::gameplay {
class RoomVocabulary;

// Notebook fields from the two tagged answers in columns 23 and 24.
struct FriendCardAnswers {
    std::string birthday;
    std::string_view zodiac, blood;
};
FriendCardAnswers FormatFriendCardAnswers(std::uint32_t birthday_word,std::uint32_t blood_word);

// The player's own card remains independent of the saved contact rows.
class RoomFriendNotebook {
public:
    enum class Purpose { browse, choose_guest };
    bool Load(const std::filesystem::path& dir, std::string& error);
    void Open(std::uint32_t buttons,const RoomVocabulary* vocabulary=nullptr,Purpose purpose=Purpose::browse,
              const DirectionRepeats::Samples& samples={});
    int ChosenGuest() const;
    void Step(std::uint32_t buttons, bool fade_complete, recovered::RngNativeOwner* rng);
    bool Draw(const AcceptedProfile& profile, std::string_view saying,
              const recovered::PackageView& font, std::vector<std::uint8_t>& vram,
              std::size_t offset) const;
    bool ready() const { return phase_==Phase::list || detail(); }
    bool closing() const { return phase_==Phase::closing; }
    bool detail() const { return phase_==Phase::detail; }
    bool actions_visible() const {
        return phase_==Phase::action_open || phase_==Phase::actions || phase_==Phase::action_close;
    }
    bool actions_ready() const { return phase_==Phase::actions; }
    unsigned action_count() const { return action_count_; }
    unsigned action_cursor() const { return action_; }
    bool delete_visible() const { return phase_==Phase::confirm_delete && question_.visible(); }
    int active_delete_choice() const {
        return phase_==Phase::confirm_delete && question_.active() ? int(question_.cursor()) : -1;
    }
    // Keep selected_row() stable until the room applies event 30 to that contact.
    bool deletion_pending() const { return phase_==Phase::delete_contact; }
    void FinishDeletion();
    unsigned tab() const { return tab_; }
    unsigned count() const { return unsigned(contacts_.size()); }
    unsigned selection() const { return selected_; }
    float scroll() const { return scroll_; }
    int selected_row() const { return contacts_.empty() ? -1 : int(contacts_.at(selected_)); }
    std::vector<unsigned> TakeEffects();
private:
    enum class Phase { opening,list,action_open,actions,action_close,confirm_delete,delete_contact,detail,closing };
    Phase phase_=Phase::opening;
    Purpose purpose_=Purpose::browse;
    int chosen_guest_=-1;
    Cb2aScene scene_,select_,prompt_;
    std::array<std::string,4> labels_;
    ProfileConfirmation question_;
    unsigned action_=0,action_count_=0,frame_=0;
    unsigned tab_=0,stamp_=0,selected_=0;
    float scroll_=0,target_scroll_=0;
    bool own_card_=true;
    const RoomVocabulary* vocabulary_=nullptr;
    std::vector<unsigned> contacts_;
    void ReadContacts();
    void SortContacts();
    void HandleInput(std::uint32_t buttons,bool fade_complete,recovered::RngNativeOwner* rng);
    void OpenActions(unsigned cursor);
    std::uint32_t previous_=0;
    DirectionRepeats directions_;
    std::vector<unsigned> effects_;
};
}
