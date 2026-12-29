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

void DirectionRepeats::Open(std::uint32_t buttons, const Samples& current) {
    // The opening frame has already been sampled by the calling screen.
    // Once repeats start, only parity matters for a two-frame cadence.
    for (unsigned i=0;i<held_.size();++i) {
        const auto count=current[i];
        if (!(buttons&masks[i])) held_[i]=0;
        else if (!count) held_[i]=1;
        else held_[i]=count<=12?count:11u+(count%2==0);
    }
}

std::array<bool,4> DirectionRepeats::Tick(std::uint32_t buttons) {
    // All four ages advance through animations, even when another
    // direction owns the frame. The repeat cadence is 94F90(held,10,2).
    std::array<bool,4> move{};
    for (unsigned i=0;i<held_.size();++i) {
        auto& age=held_[i];
        if (!(buttons&masks[i])) { age=0; continue; }
        move[i]=age==0 || (age>=10 && age%2==0);
        age=age<12?age+1:11;
    }
    return move;
}

std::array<bool,4> SoftkeyDirections::Read(std::uint32_t buttons, Mode mode) {
    auto move=Tick(buttons);
    const auto& held=samples();
    if (mode==Mode::candidates) {
        // 21DF8 takes Left or Right before asking either vertical key.
        // 21E64 still checks Down when a held Up has no repeat due.
        if (held[3]) return {false,false,false,move[3]};
        if (held[2]) return {false,false,move[2],false};
        if (move[1]) move[0]=false;
    } else {
        // A held arrow takes priority even between repeats.
        bool occupied=false;
        for (unsigned i=0;i<held.size();++i) {
            if (occupied) move[i]=false;
            if (held[i]) occupied=true;
        }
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
