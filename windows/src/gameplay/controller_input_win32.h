#pragma once

#include "controller_input.h"

#include <bitset>
#include <optional>

namespace dokodemo::gameplay {

ControllerSample MapXInputGamepad(std::uint16_t buttons,std::int16_t left_x,std::int16_t left_y);

// The navigation keys and Return have independent keypad and extended
// variants. Windows identifies the variant in bit 24 and repeats in bit 30.
class WindowsKeyboard {
public:
    bool CanPress(std::uintptr_t key, std::intptr_t flags) const;
    bool Press(std::uintptr_t key, std::intptr_t flags);
    bool Release(std::uintptr_t key, std::intptr_t flags);
    // A held digit or Backspace must not start repeating in a new field.
    // Keep both physical key variants, button holds and pending taps intact.
    void BeginTextEntry() { repeatable_ = {}; }
    void Reset() { *this = {}; }
    std::uint32_t Read(std::uint32_t fresh_pad_buttons = 0);
private:
    std::array<std::bitset<256>,2> down_{}, repeatable_{};
    std::uint32_t held_ = 0, taps_ = 0, reversals_ = 0;
};

// Combine both sources before deciding whether focus loss needs a release
// sample. Ordinary overlap remains a single continuous game button.
class WindowsButtonLatch {
public:
    void Reset(WindowsKeyboard& keyboard);
    std::uint32_t Read(WindowsKeyboard& keyboard, std::optional<std::uint32_t> pad_buttons);
private:
    ControllerButtonLatch pad_;
    std::uint32_t last_ = 0, before_reset_ = 0, previous_pad_ = 0;
    std::optional<std::uint32_t> pending_; // A deferred neutral sample separates two taps.
};

// Samples one explicitly selected XInput user (0..3). Scheduling remains
// with the caller. A disconnected device supplies no observation.
class XInputController final : public ControllerSource {
public:
    explicit XInputController(std::uint32_t user_index) : user_index_(user_index) {}
    std::optional<ControllerRead> ReadOne() override;
private:
    std::uint32_t user_index_;
};

} // namespace dokodemo::gameplay
