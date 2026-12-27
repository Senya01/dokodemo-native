#pragma once

#include "room_meeting_channel.h"
#include "room_sound.h"
#include <array>
#include <string>

namespace dokodemo::gameplay {

class RoomVocabulary;
class RoomExchangeSave;
class RoomSceneModels;
struct KscSaveValue;
enum class ShiritoriState { waiting, playing, won, lost, failed };

// GAME50 submits just three fields of the current player's card. Neither
// the persistent card ID nor a transferable card belongs to a word match.
struct ShiritoriPlayer {
    unsigned actor=0;
    std::string player,nickname;
    static std::optional<ShiritoriPlayer> FromCard(const KscSaveValue& card);
};

class ShiritoriIntroduction {
public:
    enum class State { waiting, ready, incompatible, disconnected };
    ShiritoriIntroduction(std::unique_ptr<RoomMeetingChannel> channel,ShiritoriPlayer local);
    State Poll();
    unsigned local_seat() const { return local_seat_.value(); }
    const ShiritoriPlayer& local() const { return local_; }
    const ShiritoriPlayer& peer() const { return peer_.value(); }
    std::unique_ptr<RoomMeetingChannel> Release();
private:
    std::unique_ptr<RoomMeetingChannel> channel_;
    ShiritoriPlayer local_;
    std::optional<ShiritoriPlayer> peer_;
    std::optional<unsigned> local_seat_;
    bool sent_version_=false,received_version_=false,sent_player_=false;
    State state_=State::waiting;
};

// CComCap's displayed seat is independent of permission to send a packet.
// The native two-person session ends with the first elimination.
class ShiritoriSeatCues {
public:
    explicit ShiritoriSeatCues(unsigned participants) : participants_(participants) {}
    void Eliminate(unsigned actor,std::vector<RoomSound>& effects);
    void Select(unsigned seat,std::vector<RoomSound>& effects);
    unsigned current() const { return current_; }
private:
    unsigned participants_, current_=0;
    bool eliminating_=false;
};

class RoomShiritori {
public:
    struct Word {
        std::string text, reading;
        std::array<unsigned,2> kana{};
        unsigned row=0;
    };
    RoomShiritori(std::unique_ptr<RoomMeetingChannel> channel,const RoomVocabulary& vocabulary,unsigned actor);
    ShiritoriState Poll(std::vector<RoomSound>& effects);
    // Commit a resolved pair once. True requests the promotion action at home.
    bool CommitScore(RoomExchangeSave& progress, RoomSceneModels& models, std::uint32_t bcd_date);
    ShiritoriState state() const { return state_; }
    bool can_cancel() const { return state_==ShiritoriState::waiting || state_==ShiritoriState::playing; }
    unsigned turns() const { return unsigned(history_.size()); }
    const Word& last_word() const { return history_.back(); }
    bool last_word_local() const { return last_local_; }
    bool repeated_introduction() const { return repeated_introduction_; }
    // Available after connection. GAME79 is a persistent identity, whereas
    // GAME77 changes the selected seat after the word's count and wait.
    unsigned local_seat() const { return local_seat_; }
    unsigned selected_seat() const { return seat_cues_.current(); }
    unsigned displayed_count() const { return turns()-unsigned(count_ticks_!=0); }
    std::optional<unsigned> eliminated_seat() const {
        if (passed_) return local_seat_;
        if (peer_passed_) return 1u-local_seat_;
        return {};
    }
    const std::vector<unsigned>& used_rows() const { return used_rows_; }
private:
    ShiritoriState PollPeer();
    bool Eligible(const Word& word) const;
    void Accept(Word word,bool local);
    std::unique_ptr<RoomMeetingChannel> channel_;
    unsigned actor_, local_seat_=0;
    // RoomMeetingChannel admits exactly two participants, with seat 0 first.
    static constexpr unsigned seats=2;
    ShiritoriSeatCues seat_cues_{seats};
    unsigned seat_ticks_=0, next_seat_=0;
    std::vector<Word> candidates_, history_;
    std::vector<unsigned> used_rows_;
    ShiritoriState state_=ShiritoriState::waiting;
    unsigned delay_=36, count_ticks_=0;
    bool turn_=false, last_local_=false, passed_=false, peer_passed_=false, acknowledged_=false;
    bool score_committed_=false, repeated_introduction_=false;
};

} // namespace dokodemo::gameplay
