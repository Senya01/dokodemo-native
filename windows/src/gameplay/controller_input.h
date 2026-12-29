#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace dokodemo::gameplay {

struct ControllerSample {
    std::uint32_t buttons;
    std::uint8_t analog_x;
    std::uint8_t analog_y;
};

// Result of one sample request (BOOT 52DB4, sceCtrlReadBufferPositive).
// A native device failure is distinct from a source return value of zero.
struct ControllerRead {
    std::int32_t returned;
    std::optional<ControllerSample> sample;
};

class ControllerSource {
public:
    virtual ~ControllerSource() = default;
    virtual std::optional<ControllerRead> ReadOne() = 0;
};

// The Windows game's per-frame sample latch. A missing device sample is
// distinct from a neutral sample after focus loss, sleep, or disconnect.
class ControllerButtonLatch {
public:
    void Reset() { needs_release_=true; }
    std::uint32_t Read(std::optional<std::uint32_t> buttons);
private:
    bool needs_release_=false;
};

// One sampled frame per call, ordered Down, Up, Right, Left.
class DirectionRepeats {
public:
    static constexpr std::array<std::uint32_t,4> masks{0x40,0x10,0x20,0x80};
    using Samples = std::array<unsigned,4>;
    void Open(std::uint32_t buttons, const Samples& current={});
    const Samples& samples() const { return held_; }
    std::array<bool,4> Tick(std::uint32_t buttons);
private:
    Samples held_{};
};

// BOOT 212AC and 21AC4 apply keyboard priority after all ages advance.
class SoftkeyDirections : public DirectionRepeats {
public:
    enum class Mode { keys, candidates };
    std::array<bool,4> Read(std::uint32_t buttons, Mode mode=Mode::keys);
};

struct ControllerFields {
    std::array<std::uint8_t, 4> axes; // input object +5..+8
    std::uint32_t buttons;            // input object +C
};

// Source binding: research/stage3/title-menu/instruction-evidence.txt,
// BOOT 95508 -> 950DC -> 52E7C -> 52DA8. Caller owns the poll-enable byte,
// retained globals and destination fields. Separate storage corresponds to
// the registered input object, distinct from the global sample and stack.
// A disabled poll returns 0 and leaves fields unchanged. A missing result
// suspends this operation before publishing fields; it has no game return.
std::optional<std::uint32_t> PollController(
    bool enabled, ControllerSource& source, std::optional<ControllerSample>& retained,
    ControllerFields& fields);

} // namespace dokodemo::gameplay
