#include "controller_input.h"

namespace dokodemo::gameplay {
namespace {

// BOOT 52DE4..52E70 maps PSP direction, face, shoulder and system bits.
std::uint32_t GameButtons(std::uint32_t raw) {
    return ((raw >> 4) & 0x001u) | ((raw >> 5) & 0x006u) |
           ((raw >> 2) & 0x008u) | ((raw >> 9) & 0x030u) |
           ((raw >> 6) & 0x040u) | ((raw >> 8) & 0x080u) |
           (raw & 0x300u) | ((raw & 1u) << 10) | ((raw & 8u) << 8);
}

} // namespace

void SoftkeyDirections::Open(std::uint32_t buttons) {
    held_.fill(0);
    Read(buttons);
}

std::array<bool,4> SoftkeyDirections::Read(std::uint32_t buttons) {
    // All holds continue through animations. Only the first held direction
    // calls 94F90(held,10,2), even on a frame without a repeat.
    std::array<bool,4> move{};
    bool occupied=false;
    for (unsigned i=0;i<held_.size();++i) {
        auto& age=held_[i];
        if (!(buttons&masks[i])) { age=0; continue; }
        move[i]=!occupied && (age==0 || (age>=10 && age%2==0));
        age=age<12?age+1:11;
        occupied=true;
    }
    return move;
}

std::uint32_t ControllerButtonLatch::Read(std::optional<std::uint32_t> buttons) {
    if (!buttons) {
        Reset();
        return 0;
    }
    if (*buttons==0) needs_release_=false;
    return needs_release_ ? 0 : *buttons;
}

std::optional<std::uint32_t> PollController(
    bool enabled, ControllerSource& source, std::optional<ControllerSample>& retained,
    ControllerFields& fields) {
    if (!enabled) return 0;
    const auto read = source.ReadOne();
    if (!read) return std::nullopt;
    // 52DC4 branches only on zero. A negative return can therefore consume
    // stack bytes. If they are unknown the retained sample also becomes unknown.
    if (read->returned != 0) retained = read->sample;
    if (!retained) return std::nullopt;
    fields.axes = {128, 128, retained->analog_x, retained->analog_y};
    fields.buttons = GameButtons(retained->buttons);
    return fields.buttons;
}

} // namespace dokodemo::gameplay
