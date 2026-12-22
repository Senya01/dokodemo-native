#pragma once

#include <array>

namespace dokodemo::gameplay {

// BOOT 709C. The new lighting track takes effect on day seven.
constexpr unsigned RoomSolarSeason(unsigned month, unsigned day) {
    constexpr unsigned rows[]{1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1, 0};
    return rows[(month + 12 - (day >= 7 ? 1 : 2)) % 12];
}

// 7398 uses the half-open intervals in the selected row. Midnight
// up to the first threshold belongs to the previous night's period 5.
constexpr unsigned RoomPeriod(unsigned row, unsigned hour, unsigned minute) {
    const unsigned now = hour * 60 + minute;
    if (now < 240 - 10 * row) return 5;
    if (now < 360 - 10 * row) return 0;
    if (now < 600) return 1;
    if (now < 930 + 10 * row) return 2;
    if (now < 1080 + 10 * row) return 3;
    return 4;
}

// 4848 selects one of three models when the game requests the next scene.
inline constexpr std::array<unsigned,6> room_scene_variants{0,1,1,2,0,0};

} // namespace dokodemo::gameplay
