#pragma once

#include "profile_fields.h"
#include "controller_input.h"
#include "retail_save_profile.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dokodemo::gameplay {

struct RoomMemoryBank {
    int actor = -1;
    std::string nickname, player;
    std::array<unsigned,3> first{}, last{};
    unsigned count = 0;
};

struct RoomMemoryPage {
    int photo = -1;
    std::string text;
    std::array<unsigned,3> date{};
    bool revealed = false;
};

struct RoomMemoriesSnapshot {
    // MMENU 16 archives the current diary. MMENU 7 reads an existing archive.
    bool archive = false, ready = false, confirming = false, detail = false, closing = false;
    unsigned selection = 0, page_index = 0, page_count = 0, frame = 0;
    float scroll = 0;
    std::array<RoomMemoryBank,10> banks{};
    RoomMemoryPage page;
};

class RoomMemories {
public:
    static bool HasArchive(const RetailSaveProfile& profile) noexcept;
    void Open(RetailSaveProfile& profile, bool archive, std::uint32_t held,
              const DirectionRepeats::Samples& samples={});
    // A copy returns its one-based bank once. The room owns the save on exit.
    std::optional<unsigned> Step(RetailSaveProfile& profile, std::uint32_t buttons, bool fade_complete = true);
    void FinishPageTurn(std::uint32_t buttons);
    std::vector<unsigned> TakeEffects();
    const RoomMemoriesSnapshot& snapshot() const { return state_; }
    const ProfileConfirmation& prompt() const { return prompt_; }
    bool ready() const { return state_.ready; }
    bool confirming() const { return state_.confirming; }
    bool detail() const { return state_.detail; }
    bool archive_mode() const { return state_.archive; }
    bool closing() const { return state_.closing; }
    bool turning_page() const { return turn_ != Turn::none; }
    bool changed() const { return changed_; }
    unsigned selection() const { return state_.selection; }
    unsigned page_index() const { return state_.page_index; }
    unsigned page_count() const { return state_.page_count; }

private:
    enum class Turn { none, list, page };
    RoomMemoriesSnapshot state_;
    ProfileConfirmation prompt_;
    DirectionRepeats directions_;
    std::uint32_t previous_ = 0;
    std::vector<unsigned> effects_;
    std::vector<RoomMemoryPage> pages_;
    Turn turn_ = Turn::none;
    unsigned next_page_ = 0;
    float target_scroll_ = 0;
    bool changed_ = false;

    void RequestTurn(Turn target, unsigned page = 0);
    unsigned CopyDiary(RetailSaveProfile& profile);
};

} // namespace dokodemo::gameplay
