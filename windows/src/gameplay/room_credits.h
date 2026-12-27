#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dokodemo::recovered { class PackageView; }

namespace dokodemo::gameplay {

// CEnding owns the screen between the completed GAME75 save and the
// title handoff. No room clock, input or motion advances under the roll.
class RoomCredits {
public:
    explicit RoomCredits(const std::filesystem::path& directory);
    void Begin();
    void Draw(const recovered::PackageView& font, std::vector<std::uint8_t>& vram, std::size_t offset);
    bool active() const { return active_; }
    bool done() const { return closed_; }
    unsigned tick() const { return tick_; }
    unsigned first_row() const { return first_; }
    unsigned hold_frame() const { return hold_; }

private:
    struct Row {
        unsigned kind, size;
        std::string text;
        bool label() const { return kind == 1 || kind == 3; }
    };
    void Scroll(const recovered::PackageView&, std::vector<std::uint8_t>&, std::size_t);
    std::vector<Row> rows_;
    unsigned tick_ = 0, first_ = 0, hold_ = 0;
    float y_ = 136.f, step_ = 0, radius_ = 0;
    bool active_ = false, closed_ = false;
};


// ENDCG is the last interactive screen of GAME75 mode 2. Loading it
// before the farewell save leaves a missing or damaged image recoverable.
class RoomEndCard {
public:
    enum class State { opening, visible, closing, closed };
    RoomEndCard(const std::filesystem::path& directory, unsigned actor);
    void Draw(bool circle, std::vector<std::uint8_t>& vram, std::size_t offset);
    State state() const { return state_; }
    unsigned tick() const { return tick_; }

private:
    std::vector<std::uint8_t> image_;
    State state_ = State::opening;
    unsigned tick_ = 0;
    float radius_ = -50.f;
    bool held_ = false;
};

} // namespace dokodemo::gameplay
