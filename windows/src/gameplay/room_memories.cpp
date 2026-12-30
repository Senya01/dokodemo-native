#include "room_memories.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
// 25020 indexes the current diary and ten archives in the live profile.
constexpr unsigned diary_base = 0x114, bank_size = 0x1834, row_size = 0xdc;
constexpr unsigned rows = 28, banks = 10;
static_assert(diary_base + (banks + 1) * bank_size == RetailSaveProfile::kSize);
static_assert(rows * row_size == 0x1810);

const std::uint8_t* Bank(const RetailSaveProfile& profile, unsigned selection) noexcept {
    return profile.bytes().data() + diary_base + (selection + 1) * bank_size;
}

std::uint32_t Word(const std::uint8_t* data) noexcept {
    return data[0] | (std::uint32_t(data[1]) << 8) | (std::uint32_t(data[2]) << 16) |
           (std::uint32_t(data[3]) << 24);
}

std::string Text(const std::uint8_t* data, unsigned length) {
    const auto* begin = reinterpret_cast<const char*>(data);
    return {begin, std::find(begin, begin + length, '\0')};
}

std::array<unsigned,3> Date(const std::uint8_t* row) {
    return {Word(row + 0xd0), Word(row + 0xd4), Word(row + 0xd8)};
}

RoomMemoryBank Describe(const std::uint8_t* bank) {
    RoomMemoryBank result;
    const auto actor = Word(bank + 0x1830);
    if (actor == UINT32_MAX) return result;
    if (actor >= 5) throw std::invalid_argument("Invalid diary archive actor");
    result.actor = int(actor);
    result.nickname = Text(bank + 0x1810, 16);
    result.player = Text(bank + 0x1820, 16);
    // 3DEE0 scans the first and last revealed entries in physical row order.
    for (unsigned i = 0; i < rows; ++i) {
        const auto* row = bank + i * row_size;
        if (row[0] != 1) continue;
        result.last = Date(row);
        if (!result.count) result.first = result.last;
        ++result.count;
    }
    return result;
}

std::vector<RoomMemoryPage> Pages(const std::uint8_t* bank) {
    std::vector<RoomMemoryPage> result;
    // 3E0A0 calls 3E014 with row zero selected. Keep that page even if
    // unrevealed and skip all other hidden rows, including gaps in the bank.
    for (unsigned i = 0; i < rows; ++i) {
        const auto* row = bank + i * row_size;
        if (i && !row[0]) continue;
        auto& page = result.emplace_back();
        if (!row[0]) continue;
        page.revealed = true;
        page.photo = int(Word(row + 4));
        page.text = Text(row + 8, 200);
        page.date = Date(row);
    }
    return result;
}
} // namespace

bool RoomMemories::HasArchive(const RetailSaveProfile& profile) noexcept {
    // MMENU 137C8 -> 3E35C excludes bank zero even when its diary is full.
    for (unsigned i = 0; i < banks; ++i)
        if (Word(Bank(profile, i) + 0x1830) != UINT32_MAX) return true;
    return false;
}

void RoomMemories::Open(RetailSaveProfile& profile, bool archive, std::uint32_t held,
                        const DirectionRepeats::Samples& samples) {
    // 3C648 always starts on the first of ten positions, including empty ones.
    profile.BindDiaryOwner();
    state_ = {};
    state_.archive = archive;
    for (unsigned i = 0; i < banks; ++i) state_.banks[i] = Describe(Bank(profile, i));
    previous_ = held;
    directions_.Open(held,samples);
    prompt_ = {};
    pages_.clear();
    turn_ = Turn::none;
    next_page_ = 0;
    target_scroll_ = 0;
    changed_ = false;
    effects_ = {12};
}

std::vector<unsigned> RoomMemories::TakeEffects() {
    return std::exchange(effects_, {});
}

unsigned RoomMemories::CopyDiary(RetailSaveProfile& profile) {
    // 3CAC8 and 3CBC0 leave the list open. 18790 checks the write flag
    // after the list closes, even if a subsequent overwrite was declined.
    const unsigned bank = state_.selection + 1;
    profile.ArchiveCurrentDiary(bank);
    state_.banks[state_.selection] = Describe(Bank(profile, state_.selection));
    changed_ = true;
    return bank;
}

void RoomMemories::RequestTurn(Turn target, unsigned page) {
    turn_ = target;
    next_page_ = page;
    state_.ready = false;
    effects_.push_back(12);
}

void RoomMemories::FinishPageTurn(std::uint32_t buttons) {
    if (!turning_page()) return;
    // 3C430 / 3C534 switch the active controls only under the closed cover.
    state_.detail = turn_ == Turn::page;
    if (state_.detail) {
        state_.page = pages_.at(next_page_);
        state_.page_index = next_page_;
        state_.page_count = unsigned(pages_.size());
    } else {
        pages_.clear();
        state_.page = {};
        state_.page_index = state_.page_count = 0;
    }
    state_.frame = 0;
    turn_ = Turn::none;
    previous_ = buttons;
    effects_.push_back(12);
}

std::optional<unsigned> RoomMemories::Step(RetailSaveProfile& profile, std::uint32_t buttons, bool fade_complete) {
    const auto edge = buttons & ~previous_;
    previous_ = buttons;
    ++state_.frame;
    // BOOT 3C86C/3C940 checks 94F90(held,10,2). Only an initial press wraps the list.
    constexpr auto keys=DirectionRepeats::masks;
    const auto move=directions_.Tick(buttons);
    if (closing() || turning_page()) return {};
    if (confirming()) {
        prompt_.Step(buttons);
        for (unsigned cue : {4u,6u,10u,11u})
            if (prompt_.se_mask() & (1u << cue)) effects_.push_back(cue);
        if (prompt_.result()) {
            // 3CB78 only commits TRC result 1 after the prompt disappears.
            state_.confirming = false;
            state_.ready = true;
            if (*prompt_.result() == 1) return CopyDiary(profile);
        }
    } else if (!ready()) {
        if (fade_complete) state_.ready = true;
    } else if (detail()) {
        // 3D7C0 checks Right and Left before Cross. Pages stop at either end.
        if (move[2] || move[3]) {
            const int next = int(state_.page_index) + (move[2] ? 1 : -1);
            if (next >= 0 && unsigned(next) < state_.page_count) {
                effects_.push_back(6);
                RequestTurn(Turn::page, unsigned(next));
            }
        } else if (edge & 0x4000) {
            effects_.push_back(5);
            RequestTurn(Turn::list);
        }
    } else if (move[0] || move[1]) {
        const bool down = move[0];
        const int next = int(state_.selection) + (down ? 1 : -1);
        if ((next >= 0 && next < int(banks)) || (edge & keys[down ? 0 : 1])) {
            state_.selection = unsigned(next + int(banks)) % banks;
            // 3C8AC / 3C9C0 move the scroll target by one 60-pixel entry.
            const float top = float(state_.selection * 60);
            target_scroll_ = std::clamp(target_scroll_, top - 60.f, top);
            // Circle can act on the next tick. Keep the whole selected row in
            // the 180-pixel list even when a wrap or repeat outruns the easing.
            state_.scroll = std::clamp(state_.scroll, top - 120.f, top);
            effects_.push_back(6);
        }
    } else if (edge & 0x2000) {
        const bool occupied = state_.banks[state_.selection].actor >= 0;
        if (archive_mode()) {
            effects_.push_back(4);
            if (!occupied) return CopyDiary(profile);
            // The archive list already sampled this frame. Keep the repeat
            // ahead of a simultaneous Circle in the overwrite question.
            const auto& held=directions_.samples();
            prompt_.Open(buttons,true,{held[2],held[3]}); // 3CAD8, DBC30
            state_.confirming = true;
            state_.ready = false;
        } else if (occupied) {
            // 3CA1C ignores an empty row without a confirmation sound.
            effects_.push_back(4);
            pages_ = Pages(Bank(profile, state_.selection));
            RequestTurn(Turn::page);
        }
    } else if (edge & 0x4000) {
        state_.ready = false;
        state_.closing = true;
        effects_.push_back(5);
        effects_.push_back(12);
    }
    if (!detail()) state_.scroll += (target_scroll_ - state_.scroll) * .125f; // 3CC40
    return {};
}

} // namespace dokodemo::gameplay
