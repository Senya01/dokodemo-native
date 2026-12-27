#pragma once

#include "room_meeting_channel.h"
#include "ksc_save_graph.h"
#include <filesystem>

namespace dokodemo::gameplay {

std::uint32_t LocalCardId(const std::filesystem::path& directory);

enum class RecordExchangeState { waiting, exchanging, complete, failed };

class RoomRecordExchange {
public:
    using Prepare = std::function<bool(const KscSaveValue&)>;
    using Commit = std::function<unsigned(const KscSaveValue&)>;

    // Both callbacks run once per validated input. Prepare and accept
    // may stage private data. Only Commit publishes changes to the room.
    struct Supplement {
        std::function<KscSaveValue(const KscSaveValue& peer)> offer;
        std::function<bool(const KscSaveValue& peer,const KscSaveValue& supplement)> accept;
    };

    RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                       Prepare prepare,Commit commit);
    RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                       Prepare prepare,Commit commit,Supplement supplement);
    RecordExchangeState Poll();
    RecordExchangeState state() const { return state_; }
    std::optional<unsigned> received_row() const { return row_; }
    std::optional<bool> first_participant() const {
        if(state_!=RecordExchangeState::complete) return {};
        return channel_->FirstParticipant();
    }
private:
    // Each direction advances independently when the channel is busy.
    enum class Phase { primary, supplement, receipt, ready, complete };
    Phase sending_=Phase::primary, receiving_=Phase::primary;
    std::unique_ptr<RoomMeetingChannel> channel_;
    Prepare prepare_;
    Commit commit_;
    Supplement supplement_;
    RecordExchangeState state_=RecordExchangeState::waiting;
    std::vector<std::uint8_t> offer_,extra_;
    std::optional<KscSaveValue> received_;
    std::optional<unsigned> row_;
};

} // namespace dokodemo::gameplay
