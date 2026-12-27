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
constexpr std::uint8_t offer=1, receipt=2, ready=3, extended_offer=4, supplement_record=5;

std::vector<std::uint8_t> Packet(std::uint8_t type,const KscSaveValue& record) {
    auto packet=EncodeKscSaveGraph(record);
    if (packet.size()>=RoomMeetingChannel::max_message) return {};
    packet.insert(packet.begin(),type);
    return packet;
}

KscSaveValue ReadPacket(const std::vector<std::uint8_t>& packet,std::uint8_t type) {
    if (packet.size()<=1 || packet.size()>RoomMeetingChannel::max_message || packet.front()!=type)
        throw std::invalid_argument("Invalid record exchange packet");
    std::size_t used=0;
    auto record=DecodeKscSaveGraph(packet.data()+1,packet.size()-1,used);
    if (used!=packet.size()-1) throw std::invalid_argument("Trailing record exchange data");
    return record;
}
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
      offer_(Packet(offer,record)) {
    if (!channel_ || !prepare_ || !commit_ || offer_.empty())
        state_=RecordExchangeState::failed;
}

RoomRecordExchange::RoomRecordExchange(std::unique_ptr<RoomMeetingChannel> channel,const KscSaveValue& record,
                                       Prepare prepare,Commit commit,Supplement supplement)
    : RoomRecordExchange(std::move(channel),record,std::move(prepare),std::move(commit)) {
    if (state_==RecordExchangeState::failed || !supplement.offer || !supplement.accept) {
        state_=RecordExchangeState::failed;
        return;
    }
    // An older participant must reject this offer before either participant
    // sends a record selected from the other participant's identity.
    offer_.front()=extended_offer;
    supplement_=std::move(supplement);
}

RecordExchangeState RoomRecordExchange::Poll() try {
    if (state_==RecordExchangeState::complete || state_==RecordExchangeState::failed) return state_;
    const auto connection=channel_->Poll();
    if (connection==MeetingConnection::looking) return state_;
    if (connection!=MeetingConnection::connected) return state_=RecordExchangeState::failed;
    state_=RecordExchangeState::exchanging;

    const auto next=supplement_.offer ? Phase::supplement : Phase::receipt;
    if (sending_==Phase::primary && channel_->Send(offer_)) sending_=next;
    if (const auto message=channel_->Receive()) {
        switch (receiving_) {
        case Phase::primary:
            received_=ReadPacket(*message,offer_.front());
            if (!prepare_(*received_)) return state_=RecordExchangeState::failed;
            if (supplement_.offer) {
                extra_=Packet(supplement_record,supplement_.offer(*received_));
                if (extra_.empty()) return state_=RecordExchangeState::failed;
            }
            receiving_=next;
            break;
        case Phase::supplement:
            if (sending_==Phase::primary ||
                !supplement_.accept(*received_,ReadPacket(*message,supplement_record)))
                return state_=RecordExchangeState::failed;
            receiving_=Phase::receipt;
            break;
        case Phase::receipt:
            if (sending_<Phase::receipt || message->size()!=1 || message->front()!=receipt)
                return state_=RecordExchangeState::failed;
            receiving_=Phase::ready;
            break;
        case Phase::ready:
            if (sending_<Phase::ready || message->size()!=1 || message->front()!=ready)
                return state_=RecordExchangeState::failed;
            receiving_=Phase::complete;
            break;
        case Phase::complete:
            return state_=RecordExchangeState::failed;
        }
    }
    if (sending_==Phase::supplement && received_ && channel_->Send(extra_))
        sending_=Phase::receipt;
    if (sending_==Phase::receipt && receiving_>=Phase::receipt && channel_->Send({receipt}))
        sending_=Phase::ready;
    if (sending_==Phase::ready && receiving_>=Phase::ready && channel_->Send({ready}))
        sending_=Phase::complete;
    // Exchange approval follows validation in both directions. The live
    // owner changes only once, after both readiness messages have crossed.
    if (receiving_==Phase::complete && sending_==Phase::complete && !channel_->HasPendingOutput()) {
        if (channel_->Receive()) return state_=RecordExchangeState::failed;
        row_=commit_(*received_);
        return state_=RecordExchangeState::complete;
    }
    return state_;
} catch (const std::logic_error&) {
    return state_=RecordExchangeState::failed;
} catch (const std::runtime_error&) {
    return state_=RecordExchangeState::failed;
}
} // namespace dokodemo::gameplay
