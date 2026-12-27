#pragma once

#include "room_word_history.h"
#include <string>
#include <string_view>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace dokodemo::gameplay {

class RoomWordConversion {
public:
    using Candidate=RoomNjCandidate;
    bool Load(const std::filesystem::path& directory,std::string& error);
    std::optional<std::vector<Candidate>> Lookup(std::string_view composition) const;
    bool FinishWord(std::string_view written,std::string& reading);
    std::vector<std::uint8_t> SaveHistory() const { return history_.Save(); }
    bool RestoreHistory(const std::vector<std::uint8_t>& bytes) { return history_.Restore(bytes); }
    std::optional<bool> CommitCandidate(const Candidate& candidate,std::string& written,
                                        std::string& reading,std::string& composition,unsigned max_units);
    // BOOT 20D3C maps the editor's native CP932 reading.
    static std::string Reading(std::string_view cp932);

    // BOOT 20850(1) commits unconverted input. The caller owns the cursor
    // and candidate-list reset (202B8), as well as the separate close action.
    static bool CommitRaw(std::string& written, std::string& reading,
                          std::string& composition, unsigned max_units);
private:
    RoomWordHistory history_;
    std::set<unsigned> cold_keys_;
    struct Group {
        std::vector<Candidate> predictions, forms;
        RoomNjSuffix suffix;
    };
    std::map<std::string,Group,std::less<>> dictionary_;
    struct Stem {
        Candidate form;
        unsigned grade;
        bool IsBase() const { return form.left_pos==190; }
        bool IsSuffix() const { return !IsBase() && form.left_pos!=186 && form.left_pos!=198; }
    };
    struct Lexicon {
        std::map<std::string,std::vector<Stem>,std::less<>> stems;
        std::vector<Candidate> predictions;
        std::vector<unsigned char> connections;
        unsigned left_count=0, right_count=0;
        unsigned initial_class=0, terminal_class=0, raw_left=0, raw_right=0;
        bool Allows(unsigned next, unsigned previous) const;
        const std::vector<Stem>& Entries(std::string_view key) const;
        const Candidate* Suffix(std::string_view key,unsigned previous,bool terminal=true) const;
        const Stem* FirstBase(std::string_view reading,std::string_view suffix={}) const;
        Candidate InitialKana(std::string_view reading) const;
        void FirstPair(std::string_view reading,std::vector<Candidate>& forms) const;
        std::vector<Candidate> ShortKanaForms(std::string_view reading) const;
    };
    static bool LoadLexicon(const std::filesystem::path& path, Lexicon& lexicon);
    std::optional<std::vector<Candidate>> KeyboardForms(std::string_view query) const;
    std::optional<std::vector<Candidate>> LookupMixed(std::string_view query) const;
    std::optional<std::vector<Candidate>> LookupKana(std::string_view query) const;
    Lexicon lexicon_;
};

} // namespace dokodemo::gameplay
