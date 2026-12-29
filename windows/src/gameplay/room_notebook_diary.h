#pragma once
#include "cb2a_scene.h"
#include "controller_input.h"
#include "room_memories.h"
#include <array>
#include <cstddef>
#include <string_view>

namespace dokodemo::recovered { class PackageView; class RngNativeOwner; }
namespace dokodemo::gameplay {
class RoomMessages;
class RoomNotebookDiary {
public:
    bool Load(const std::filesystem::path& directory,std::string& error,unsigned actor=0);
    void Restore(const RetailSaveProfile& profile);
    // The destination is bank zero only. The profile owns its metadata and the archives.
    bool SaveRows(std::uint8_t* bank,std::size_t length) const noexcept;
    bool RecordFirstDay(RoomMessages& staging,recovered::RngNativeOwner& rng,std::string_view player,unsigned year,unsigned month,unsigned day);
    void RestoreFirstDay(std::string text, const std::array<unsigned,3>& date, bool revealed);
    bool RecordToday(unsigned descriptor,std::string_view text,unsigned year,unsigned month,unsigned day);
    void Open(std::uint32_t buttons,unsigned year,unsigned month,unsigned day,unsigned hour,
              bool restricted=false,const DirectionRepeats::Samples& samples={});
    void Step(std::uint32_t buttons,bool fade_complete=true);
    void FinishPageTurn(std::uint32_t buttons);
    bool visible() const { return phase_!=Phase::closed; }
    bool closing() const { return phase_==Phase::closing; }
    bool turning_page() const { return phase_==Phase::turning; }
    bool ready() const { return phase_==Phase::reading; }
    // First-day accessors refer to the first physical row, regardless of page turns.
    unsigned actor() const { return actor_; }
    bool has_entry() const { return rows_[0].photo>=0; }
    std::string_view entry_text() const { return rows_[0].text; }
    const std::array<unsigned,3>& entry_date() const { return rows_[0].date; }
    bool entry_revealed() const { return rows_[0].revealed; }
    unsigned page_count() const { return pages_; }
    unsigned selection() const { return selection_; }
    unsigned current() const { return current_; }
    unsigned row_index() const { return visible_rows_[current_]; }
    const RoomMemoryPage& page() const { return rows_[row_index()]; }
    bool page_has_content() const { return page().revealed; }
    const Cb2aScene& scene() const { return scene_; }
    std::vector<unsigned> TakeEffects();
    bool Draw(const recovered::PackageView& font,std::vector<std::uint8_t>& vram,std::size_t offset) const;
private:
    enum class Phase { closed, opening, reading, turning, closing };
    Phase phase_=Phase::closed;
    Cb2aScene scene_;
    std::string template_;
    std::string_view marker_;
    unsigned actor_=0, descriptor_id_=0, descriptor_kind_=0;
    std::vector<std::uint8_t> photo_;
    std::vector<unsigned> effects_;
    std::uint32_t previous_=0;
    DirectionRepeats directions_;
    static constexpr unsigned row_count=28;
    std::array<RoomMemoryPage,row_count> rows_{};
    std::array<unsigned,row_count> visible_rows_{};
    unsigned pages_=1, selection_=0, current_=0;
    unsigned FindToday(const std::array<unsigned,3>& date) const;
};
}
