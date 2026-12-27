#pragma once

#include "profile_adoption.h"
#include <cstddef>
#include <optional>
#include <string>

namespace dokodemo::gameplay {
class RoomNotebookDiary;

// The live profile copied by BOOT 4DA28, before the packed KSC stream.
// These operations do not create a PSP utility file.
class RetailSaveProfile {
public:
    static constexpr std::size_t kSize = 0x10b50;
    using Calendar = std::array<std::uint32_t, 7>;

    RetailSaveProfile() noexcept;
    void Adopt(const AcceptedProfile& profile) noexcept;
    void AdoptReplacing(const AcceptedProfile& profile) noexcept;
    struct LetterSender {
        unsigned actor;
        std::string nickname, player;
    };
    void RememberLetterSender() noexcept;
    std::optional<LetterSender> ReadLetterSender() const;
    std::string PreviousPlayer() const;
    std::uint8_t FarewellFlag() const noexcept { return bytes_[0x0c]; }
    void SetOptions(const std::array<int, 3>& values) noexcept;
    void EnterFirstDayRoom(unsigned actor) noexcept;
    void SetFullMenuMode() noexcept;
    void RestrictRoomMenus() noexcept;
    unsigned RoomMenuMode() const noexcept;
    bool SetFirstDayDiary(std::string_view text, const std::array<unsigned, 3>& date,
                          bool revealed) noexcept;
    void StampForSave(const Calendar& now) noexcept;
    bool RestoreFromUtility(const std::uint8_t* data, std::size_t length) noexcept;
    AcceptedProfile ReadProfile() const noexcept;
    Calendar SavedAt() const noexcept;
    std::array<int,3> Options() const noexcept;
    struct DiaryPage {
        std::string text;
        std::array<unsigned,3> date;
        bool revealed;
    };
    std::optional<DiaryPage> FirstDayDiary() const;
    unsigned MainDiaryCount() const noexcept;
    bool StoreDiary(const RoomNotebookDiary& diary) noexcept;
    void BindDiaryOwner() noexcept;
    void ArchiveCurrentDiary(unsigned bank);
    const std::array<std::uint8_t, kSize>& bytes() const noexcept { return bytes_; }

private:
    std::array<std::uint8_t, kSize> bytes_{};
};

} // namespace dokodemo::gameplay
