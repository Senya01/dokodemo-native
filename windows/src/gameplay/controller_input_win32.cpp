#include "controller_input_win32.h"

#include <windows.h>
#include <Xinput.h>

namespace dokodemo::gameplay {

namespace {
std::uint32_t KeyButton(std::uintptr_t key) {
    switch (key) {
    case VK_UP: return 0x10;
    case VK_RIGHT: return 0x20;
    case VK_DOWN: return 0x40;
    case VK_LEFT: return 0x80;
    case VK_RETURN: return 0x2000; // PSP Circle
    case VK_ESCAPE: return 0x4000; // PSP Cross
    case VK_SPACE: return 0x0008; // PSP Start
    case VK_TAB: return 0x8000; // PSP Square
    case 'T': return 0x1000; // PSP Triangle
    case VK_F2: return 0x0001; // PSP Select
    case 'L': return 0x0100; // PSP left shoulder
    case 'R': return 0x0200; // PSP right shoulder
    default: return 0;
    }
}

std::uint32_t OppositeDirections(std::uint32_t buttons) {
    // Raw PSP Up/Right and Down/Left are two bits apart.
    return ((buttons & 0x30u) << 2) | ((buttons & 0xc0u) >> 2);
}

unsigned Variant(std::intptr_t flags) {
    return (flags & (1 << 24)) != 0;
}
} // namespace

bool WindowsKeyboard::CanPress(std::uintptr_t key, std::intptr_t flags) const {
    // A repeat needs a press since focus returned or text entry began.
    return key < 256 && (!(flags & (1 << 30)) || repeatable_[Variant(flags)][key]);
}

bool WindowsKeyboard::Press(std::uintptr_t key, std::intptr_t flags) {
    const auto button = KeyButton(key);
    if (CanPress(key, flags)) {
        const auto variant = Variant(flags);
        down_[variant].set(key);
        repeatable_[variant].set(key);
        const auto fresh = button & ~held_;
        // A completed tap followed by its opposite is a reversal. Two
        // arrows pressed together still go through the game's tie rules.
        reversals_ |= fresh & OppositeDirections(taps_ & ~held_);
        taps_ |= fresh;
        held_ |= button;
    }
    return button != 0;
}

bool WindowsKeyboard::Release(std::uintptr_t key, std::intptr_t flags) {
    if (key >= 256) return false;
    const auto variant = Variant(flags);
    const auto button = KeyButton(key);
    down_[variant].reset(key);
    repeatable_[variant].reset(key);
    if (!down_[variant ^ 1][key]) held_ &= ~button;
    return button != 0;
}

std::uint32_t WindowsKeyboard::Read(std::uint32_t fresh_pad_buttons) {
    // The D-pad is sampled after the keyboard messages. Give a newly
    // observed direction priority over a completed opposite tap only.
    // A physically down keyboard arrow remains in held_ for the game tie.
    const auto superseded = OppositeDirections((reversals_ & held_) | fresh_pad_buttons);
    const auto sample = held_ | (taps_ & ~superseded);
    taps_ = reversals_ = 0;
    return sample;
}

void WindowsButtonLatch::Reset(WindowsKeyboard& keyboard) {
    keyboard.Reset();
    pad_.Reset();
    previous_pad_ = 0;
    before_reset_ = last_;
    pending_.reset();
}

std::uint32_t WindowsButtonLatch::Read(WindowsKeyboard& keyboard,
                                       std::optional<std::uint32_t> pad_buttons) {
    const auto pad = pad_.Read(pad_buttons);
    auto sample = keyboard.Read(pad & ~previous_pad_) | pad;
    previous_pad_ = pad;
    if (pending_) {
        // Preserve the next observation separately, including releases.
        // Combining two updates could make a direction consume a later Back.
        const auto earlier = *pending_;
        if (!earlier && !sample) pending_.reset();
        else pending_ = sample;
        sample = earlier;
    } else if (sample & before_reset_) {
        // Publish the lost release first. The pad still needs neutral.
        pending_ = sample;
        sample = 0;
    }
    before_reset_ = 0;
    last_ = sample;
    return sample;
}

ControllerSample MapXInputGamepad(std::uint16_t host_buttons,std::int16_t left_x,std::int16_t left_y) {
    // Match physical button positions. This is a Windows device mapping.
    static constexpr struct { WORD host; std::uint32_t psp; } mapping[] = {
        {XINPUT_GAMEPAD_BACK, 0x0001}, {XINPUT_GAMEPAD_START, 0x0008},
        {XINPUT_GAMEPAD_DPAD_UP, 0x0010}, {XINPUT_GAMEPAD_DPAD_RIGHT, 0x0020},
        {XINPUT_GAMEPAD_DPAD_DOWN, 0x0040}, {XINPUT_GAMEPAD_DPAD_LEFT, 0x0080},
        {XINPUT_GAMEPAD_LEFT_SHOULDER, 0x0100}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, 0x0200},
        {XINPUT_GAMEPAD_Y, 0x1000}, {XINPUT_GAMEPAD_B, 0x2000},
        {XINPUT_GAMEPAD_A, 0x4000}, {XINPUT_GAMEPAD_X, 0x8000}
    };
    std::uint32_t buttons = 0;
    for (const auto& button : mapping) {
        if ((host_buttons & button.host) != 0) buttons |= button.psp;
    }
    // Both axes rest at 128. PSP analog Y increases downward.
    const auto x = static_cast<std::uint8_t>((32768 + int(left_x)) / 256);
    const int y_up = left_y;
    const auto y = static_cast<std::uint8_t>(
        y_up == -32768 ? 255 : (32768 - y_up) / 256);
    return {buttons,x,y};
}

std::optional<ControllerRead> XInputController::ReadOne() {
    XINPUT_STATE state{};
    if (user_index_ >= XUSER_MAX_COUNT ||
        XInputGetState(user_index_, &state) != ERROR_SUCCESS) return std::nullopt;
    const auto& pad=state.Gamepad;
    return ControllerRead{1,MapXInputGamepad(pad.wButtons,pad.sThumbLX,pad.sThumbLY)};
}

} // namespace dokodemo::gameplay
