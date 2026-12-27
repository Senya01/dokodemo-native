#include "room_record_exchange.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr std::uint8_t offer=1, receipt=2, ready=3;
}

// The handheld derives its 28-bit DOKO-ID from the local network
// address. A Windows installation owns a random replacement. It outlives
// a connection and stays outside the six files in a transferable slot.
std::uint32_t LocalCardId(const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    const auto path=directory/"dokodemo-card-id.bin";
    constexpr std::array<unsigned char,4> tag{'D','I','D',1};
    const auto read=[&] {
        std::ifstream input(path,std::ios::binary);
        std::array<unsigned char,8> record{};
        if (!input.read(reinterpret_cast<char*>(record.data()),record.size()) ||
            input.peek()!=std::char_traits<char>::eof() || input.bad() ||
            !std::equal(tag.begin(),tag.end(),record.begin()) || record[4]>15)
            throw std::runtime_error("Invalid local friend card identity");
        return std::uint32_t(record[4])<<24 | std::uint32_t(record[5])<<16 |
               std::uint32_t(record[6])<<8 | record[7];
    };
    if (std::filesystem::exists(path)) return read();
    std::random_device random;
    const auto id=std::uniform_int_distribution<std::uint32_t>(0,0x0fffffffu)(random);
    std::array<unsigned char,8> record{};
    std::copy(tag.begin(),tag.end(),record.begin());
    for (unsigned i=0;i<4;++i) record[4+i]=static_cast<unsigned char>(id>>(24-8*i));
    // Exclusive create. Never overwrite another instance's ID, even when
    // an earlier write was interrupted or the file is damaged.
    std::FILE* out=nullptr;
#ifdef _WIN32
    _wfopen_s(&out,path.c_str(),L"wbx");
#else
    out=std::fopen(path.c_str(),"wbx");
#endif
    if (!out) return read();
    const auto written=std::fwrite(record.data(),1,record.size(),out);
    if (std::fclose(out)!=0 || written!=record.size() || read()!=id)
        throw std::runtime_error("Could not save local friend card identity");
    return id;
}

RoomRecordExchange::RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                                       Prepare prepare,Commit commit)
    : channel_(std::move(channel)), prepare_(std::move(prepare)), commit_(std::move(commit)),
      offer_(EncodeKscSaveGraph(record)) {
    if (!channel_ || offer_.size()>=RoomMeetingChannel::max_message)
        state_=RecordExchangeState::failed;
    else
        offer_.insert(offer_.begin(),offer);
}

RecordExchangeState RoomRecordExchange::Poll() try {
    if (state_==RecordExchangeState::complete || state_==RecordExchangeState::failed) return state_;
    const auto connection=channel_->Poll();
    if (connection==MeetingConnection::looking) return state_;
    if (connection!=MeetingConnection::connected) return state_=RecordExchangeState::failed;
    state_=RecordExchangeState::exchanging;

    if (!offer_.empty() && channel_->Send(offer_)) offer_.clear();
    if (const auto message=channel_->Receive()) {
        if (message->size()>1 && message->front()==offer && !received_) {
            std::size_t used=0;
            auto peer=DecodeKscSaveGraph(message->data()+1,message->size()-1,used);
            if (used!=message->size()-1 || !prepare_(peer)) return state_=RecordExchangeState::failed;
            received_=std::move(peer);
        } else if (message->size()==1 && message->front()==receipt && received_ && !received_receipt_) {
            received_receipt_=true;
        } else if (message->size()==1 && message->front()==ready && received_receipt_ && !received_ready_) {
            received_ready_=true;
        } else {
            return state_=RecordExchangeState::failed;
        }
    }
    if (offer_.empty() && received_ && !sent_receipt_) sent_receipt_=channel_->Send({receipt});
    if (received_receipt_ && sent_receipt_ && !sent_ready_) sent_ready_=channel_->Send({ready});
    // Exchange approval follows validation in both directions. The live
    // owner changes only once, after both readiness messages have crossed.
    if (received_ready_ && sent_ready_ && !channel_->HasPendingOutput()) {
        row_=commit_(*received_);
        return state_=RecordExchangeState::complete;
    }
    return state_;
} catch (const std::invalid_argument&) {
    return state_=RecordExchangeState::failed;
} catch (const std::runtime_error&) {
    return state_=RecordExchangeState::failed;
}
} // namespace dokodemo::gameplay
