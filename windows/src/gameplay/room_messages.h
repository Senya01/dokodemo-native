#pragma once
#include "ksc_save_graph.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dokodemo::recovered { class RngNativeOwner; }
namespace dokodemo::gameplay {
class RoomVocabulary;

// G44C8, the current seven diary-script fields registered by GAME29.
// GAME71 consumes the current ID and text into a separate dated bank.
class RoomMessages {
public:
    struct DiaryContext {
        RoomVocabulary& words;
        recovered::RngNativeOwner& rng;
        std::string_view nickname, player;
        std::optional<unsigned> outing_word;
        std::string_view sender_nickname{}, sender_player{};
    };
    bool LoadDiary(const std::filesystem::path& directory, unsigned actor, std::uint32_t packed_birthday,
                   const RoomVocabulary& words, std::string& error);
    std::optional<unsigned> SelectCalendarDiary(unsigned bcd_date, const DiaryContext& context);
    bool RememberCardMeeting(const KscSaveValue& peer, recovered::RngNativeOwner& rng);
    bool RecordScheduledDiary(unsigned descriptor, std::string_view source, unsigned priority,
                              const DiaryContext& context);
    std::string_view DiaryText() const { return fields_[2].text; }
    void DiaryCommitted() { fields_[0].word &= ~0xffu; } // 39EE8, automatic GAME71
    void Clear();
    void ResetActor();
    bool DescriptorUsed(unsigned id) const;
    void PrepareUsedDescriptorsForSave();
    KscSaveValue UsedDescriptorsSaveTable() const;
    void RestoreUsedDescriptors(const KscSaveValue& ref);
    bool RecordDiary(unsigned descriptor_id, std::string_view text, unsigned priority);
    bool NeedsCalendarSelection() const;
    KscSaveValue SaveTable() const;
    static void ValidateSaveTable(const KscSaveValue& ref);
    void RestoreSaveTable(const KscSaveValue& ref);
private:
    static constexpr unsigned descriptor_limit=138; // INU's largest source table.
    struct Descriptor {
        unsigned key;
        std::array<unsigned,2> filter;
        std::array<std::string,2> fallback;
        std::string text;
    };
    std::optional<unsigned> SelectDescriptor(unsigned key, recovered::RngNativeOwner& rng) const;
    bool FormatDiary(unsigned descriptor, const DiaryContext& context);
    unsigned actor_=0;
    std::vector<Descriptor> descriptors_;
    std::array<unsigned,2> secondary_{};
    bool AdmitsPriority(unsigned candidate) const;
    std::array<KscSaveValue,7> fields_{};
    std::bitset<descriptor_limit> used_; // Bit 24 in each descriptor's first integer.
    std::array<std::uint32_t,5> saved_used_{}; // Persist the original NIL vs integer word tags.
};

} // namespace dokodemo::gameplay
