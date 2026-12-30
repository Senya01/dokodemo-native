#pragma once

#include <cstdint>

namespace dokodemo::gameplay {

// 19F94 clears the previous bank before 19E18 calls 19B6C for the
// replacement scene. The final alternate in each source group cannot
// be reached by the same-choice test with previous bank zero.
constexpr int SelectTravelRoomBank(unsigned period, std::uint32_t draw) {
    switch (period) {
    case 0: case 1: return 6 + int(draw % 2);
    case 2: return 9 + int(draw % 5);
    case 3: return 15 + int(draw % 2);
    case 4: case 5: return 18 + int(draw % 6);
    default: return -1;
    }
}

// Fresh scene 0: 5DC8 clears room+82 before 7398 classifies the clock.
// 177C4 also puts the previous bank outside all four groups.
inline int SelectFirstRoomBank(unsigned hour, unsigned minute, std::uint32_t draw) {
    const unsigned minutes = hour * 60 + minute;
    if (minutes < 4*60 || minutes >= 18*60) return SelectTravelRoomBank(5, draw);
    if (minutes < 10*60) return SelectTravelRoomBank(1, draw);
    if (minutes < 15*60 + 30) return SelectTravelRoomBank(2, draw);
    return SelectTravelRoomBank(3, draw);
}

// The timer uses the period stored on scene entry, even if a solar
// threshold passes in the meantime. BOOT 19B6C draws from N-1 choices
// and skips the previous one by moving to its successor on a tie.
constexpr int SelectNextRoomBank(int previous, std::uint32_t draw) {
    if (previous < 6 || previous > 24) return -1;
    const auto period = previous <= 8 ? 0u : previous <= 14 ? 2u : previous <= 17 ? 3u : 4u;
    const int drawn = SelectTravelRoomBank(period, draw);
    return drawn == previous ? drawn + 1 : drawn;
}

// 4AEA0 arms only on a successful home music start. 4A760 services
// preparation, the outgoing tail and its retirement on separate updates.
class RoomMusicTimer {
public:
    enum class Cue { none, preload, fade, start };
    void Clear() { *this = {}; }
    void Arm(std::uint64_t now) {
        next_ = -1;
        deadline_ = now + 10 * minute;
        phase_ = Phase::waiting;
    }
    bool Due(std::uint64_t now) const { return phase_ != Phase::off && now >= deadline_; }
    int NextBank() const { return next_; }

    template<class Draw>
    Cue Advance(std::uint64_t now, int previous, bool free, bool playing, bool prepared, Draw&& draw) {
        switch (phase_) {
        case Phase::waiting:
            // Once a bank is selected, a clock correction must not hold up
            // preparation or leave the room silent after the old tail ends.
            if (!Due(now)) return Cue::none;
            if (!playing || previous < 6 || previous > 24) break;
            // 4A7EC checks the controller only before the single draw.
            if (!free) {
                deadline_ = now + 3 * minute;
                break;
            }
            next_ = SelectNextRoomBank(previous, draw());
            phase_ = Phase::loading;
            return Cue::preload;
        case Phase::loading:
            if (prepared) phase_ = Phase::ready;
            break;
        case Phase::ready:
            phase_ = Phase::retiring;
            return Cue::fade;
        case Phase::retiring:
            if (!playing) return Cue::start;
            break;
        case Phase::off: break;
        }
        return Cue::none;
    }
private:
    static constexpr std::uint64_t minute = 60000000;
    enum class Phase { off, waiting, loading, ready, retiring };
    Phase phase_ = Phase::off;
    std::uint64_t deadline_ = 0;
    int next_ = -1;
};

} // namespace dokodemo::gameplay
