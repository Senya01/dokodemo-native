#pragma once

#include "room_meeting_channel.h"
#include "ksc_save_graph.h"
#include <array>
#include <filesystem>
#include <string_view>

namespace dokodemo::gameplay {

// The gift reply uses only the public player name and, if already
// issued, the card ID. An absent ID is distinct from tagged integer zero.
struct GiftSender {
    std::string name;
    std::optional<std::uint32_t> id;
    KscSaveValue Record() const;
    static GiftSender Read(const KscSaveValue& record);
};

// The first seven fields always belong to the addressed question.
// A player may explicitly include one reviewed story as an eighth field.
struct VisitingCardNote {
    KscSaveValue question;
    std::string story;
    KscSaveValue Record() const;
    static VisitingCardNote Read(const KscSaveValue& record);
};

bool ValidCardStory(std::string_view text);

std::optional<std::uint32_t> ExistingCardId(const std::filesystem::path& directory);
std::uint32_t LocalCardId(const std::filesystem::path& directory);

// The matching service has eight destinations. Windows currently
// connects two people. A missing seat is different from ID or actor zero.
struct MeetingSeat {
    MeetingPlayer player;
    std::uint32_t id=0;
    std::uint8_t flags=0;
};

class RoomCardSeats {
public:
    using Cells=std::array<KscSaveValue,5>;
    explicit RoomCardSeats(const KscSaveValue& local);
    void Pair(const KscSaveValue& peer,bool first);
    void Read(unsigned index,Cells& target) const;
    unsigned local() const;
    unsigned other() const { return local()^1u; }
    std::uint32_t peer_id() const;
    bool matches(const KscSaveValue& record) const;
private:
    MeetingSeat self_;
    std::array<MeetingSeat,2> participants_{};
    static MeetingSeat Member(const KscSaveValue&);
};

enum class RecordExchangeState { waiting, exchanging, complete, failed };

class RoomRecordExchange {
public:
    using Prepare = std::function<bool(const KscSaveValue&)>;
    using Commit = std::function<unsigned(const KscSaveValue&)>;

    // Both callbacks run once per validated input. Prepare and accept
    // may stage private data. Only Commit publishes changes to the room.
    struct Supplement {
        std::function<KscSaveValue(const KscSaveValue& peer,bool first)> offer;
        std::function<bool(const KscSaveValue& peer,const KscSaveValue& supplement)> accept;
    };

    RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                       Prepare prepare,Commit commit);
    RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                       Prepare prepare,Commit commit,Supplement supplement);
    RecordExchangeState Poll(bool cancel=false);
    RecordExchangeState state() const { return state_; }
    std::optional<unsigned> received_row() const { return row_; }
    std::optional<bool> first_participant() const {
        if(state_!=RecordExchangeState::complete) return {};
        return first_;
    }
private:
    // Each direction advances independently when the channel is busy.
    enum class Phase { primary, supplement, receipt, ready, complete };
    Phase sending_=Phase::primary, receiving_=Phase::primary;
    std::unique_ptr<RoomMeetingChannel> channel_;
    std::optional<bool> first_;
    Prepare prepare_;
    Commit commit_;
    Supplement supplement_;
    RecordExchangeState state_=RecordExchangeState::waiting;
    std::vector<std::uint8_t> offer_,extra_;
    std::optional<KscSaveValue> received_;
    std::optional<unsigned> row_;
};

RoomRecordExchange::Supplement GiftNameExchange(const GiftSender& local, std::optional<GiftSender>& peer);

} // namespace dokodemo::gameplay
