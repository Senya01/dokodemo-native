#include "room_record_exchange.h"
#include "profile_adoption.h"
#include "recovered/game_primitives.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
bool ValidMeetingText(std::string_view name,std::size_t limit) {
    if (name.empty()) return false;
    // The title editor admits printable ASCII and complete two-byte
    // CP932 glyphs. read_glyph alone substitutes several malformed pairs.
    bool visible=false;
    for (std::size_t p=0;p<name.size();) {
        if(!limit) return false;
        --limit;
        const auto* bytes=reinterpret_cast<const std::uint8_t*>(name.data()+p);
        const auto lead=bytes[0];
        if (lead<0x80) {
            if (lead<0x20 || lead==0x7f) return false;
            visible|=lead!=' ';
            ++p;
            continue;
        }
        if (name.size()-p<2 || !((lead>=0x81 && lead<=0x9f) || (lead>=0xe0 && lead<=0xfc)) ||
            bytes[1]<0x40 || bytes[1]==0x7f || bytes[1]>0xfc) return false;
        recovered::Glyph glyph;
        if (MultiByteToWideChar(932,MB_ERR_INVALID_CHARS,name.data()+p,2,nullptr,0)!=1 ||
            !recovered::read_glyph(bytes,2,glyph) || glyph.index<32 || glyph.index>=8224) return false;
        visible|=lead!=0x81 || bytes[1]!=0x40;
        p+=2;
    }
    return visible;
}

bool ValidName(std::string_view name) {
    return name.size()<ProfileText{}.bytes.size() && ValidMeetingText(name,name.size());
}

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

bool ValidCardStory(std::string_view text) {
    return text.size()<=128 && ValidMeetingText(text,64);
}

KscSaveValue VisitingCardNote::Record() const {
    if(question.word!=0x90000007u || !question.text.empty() || question.children.size()!=7)
        throw std::invalid_argument("Invalid card question layout");
    // Preserve the question-only format exactly when sharing is off.
    if(story.empty()) return question;
    if(!ValidCardStory(story)) throw std::invalid_argument("Invalid story on visiting card");
    auto record=question;
    record.children.push_back({0x60000000u,story,{}});
    record.word=0x90000008u;
    return record;
}

VisitingCardNote VisitingCardNote::Read(const KscSaveValue& record) {
    const bool extended=record.word==0x90000008u;
    if(!record.text.empty() || (!extended && record.word!=0x90000007u) ||
       record.children.size()!=(extended?8u:7u))
        throw std::invalid_argument("Invalid visiting card note");
    if(!extended) return {record,{}};
    const auto& last=record.children.back();
    if(last.word!=0x60000000u || !last.children.empty() || !ValidCardStory(last.text))
        throw std::invalid_argument("Invalid incoming card story");
    // ReceiveCardQuestion still checks all seven fields against the receiving owner.
    VisitingCardNote result{record,last.text};
    result.question.word=0x90000007u;
    result.question.children.pop_back();
    return result;
}

bool MeetingPlayer::valid() const {
    return actor<5 && ValidName(player) && ValidName(nickname);
}

std::optional<MeetingPlayer> MeetingPlayer::FromCard(const KscSaveValue& card) {
    // NEKO 8C432 reads row 600, fields 1, 21 and 22 in that order.
    const auto& fields=card.children;
    if (card.word!=0x9000001eu || !card.text.empty() || fields.size()!=30) return {};
    for (unsigned index:{1u,21u}) {
        const auto tag=fields[index].word>>28;
        if ((tag!=5 && tag!=6) || !fields[index].children.empty()) return {};
    }
    const auto& actor=fields[22];
    if ((actor.word>>28)!=2 || !actor.text.empty() || !actor.children.empty()) return {};
    MeetingPlayer result{actor.word&0x0fffffffu,fields[1].text,fields[21].text};
    if (!result.valid()) return {};
    return result;
}

MeetingSeat RoomCardSeats::Member(const KscSaveValue& card) {
    const auto player=MeetingPlayer::FromCard(card);
    if (!player) throw std::invalid_argument("Invalid participant name or companion");
    const auto& id=card.children[19];
    if ((id.word>>28)!=2 || !id.text.empty() || !id.children.empty())
        throw std::invalid_argument("Missing participant ID");
    // All seats in this transport have an active connection on admission.
    return {*player,id.word&0x0fffffffu,1};
}

RoomCardSeats::RoomCardSeats(const KscSaveValue& local) : self_(Member(local)) {}

void RoomCardSeats::Pair(const KscSaveValue& peer,bool first) {
    if (participants_[0].flags) throw std::logic_error("Duplicate participant list");
    auto guest=Member(peer);
    if (guest.id==self_.id) throw std::invalid_argument("Meeting would register the local ID");
    participants_[first?0:1]=self_;
    participants_[first?1:0]=std::move(guest);
}

void RoomCardSeats::Read(unsigned index,Cells& target) const {
    // GAME51 selects the current row. GAME52 fills all five cells,
    // including four NILs and integer zero for an absent participant.
    if (index>=8) throw std::out_of_range("Meeting seat index");
    target={};
    target[4].word=0x20000000u;
    if (index>=participants_.size() || !participants_[index].flags) return;
    const auto& seat=participants_[index];
    target[0]={0x50000000u,seat.player.player,{}};
    target[1]={0x50000000u,seat.player.nickname,{}};
    target[2].word=0x20000000u|seat.player.actor;
    target[3].word=0x20000000u|seat.id;
    target[4].word|=seat.flags&1u;
}

unsigned RoomCardSeats::local() const {
    // NEKO 8C380 searches field 3 for the local GAME69 ID. 8C5D1
    // selects the opposite position. The host can occupy either seat.
    Cells row;
    for (unsigned i=0;i<8;i++) {
        Read(i,row);
        if (!row[0].word) break;
        if (row[3].word==(0x20000000u|self_.id)) return i;
    }
    throw std::logic_error("No local participant in the card meeting");
}

std::uint32_t RoomCardSeats::peer_id() const {
    Cells row;
    Read(other(),row);
    if (!row[0].word || row[4].word!=0x20000001u) throw std::logic_error("Peer has left the meeting");
    return row[3].word&0x0fffffffu;
}

bool RoomCardSeats::matches(const KscSaveValue& record) const {
    const auto guest=Member(record);
    const auto& expected=participants_[other()];
    return guest.id==expected.id && guest.player.actor==expected.player.actor &&
           guest.player.player==expected.player.player && guest.player.nickname==expected.player.nickname;
}

KscSaveValue GiftSender::Record() const {
    if (!ValidName(name) || (id && *id>0x0fffffffu))
        throw std::invalid_argument("Invalid gift sender");
    return {0x90000002u,{},{{0x60000000u,name,{}},{id ? (0x20000000u|*id) : 0u,{},{}}}};
}

GiftSender GiftSender::Read(const KscSaveValue& record) {
    if (record.word!=0x90000002u || !record.text.empty() || record.children.size()!=2)
        throw std::invalid_argument("Wrong gift sender record");
    const auto& player=record.children[0];
    const auto& number=record.children[1];
    if ((player.word>>28)!=6 || !player.children.empty() || !ValidName(player.text) ||
        (number.word && (number.word>>28)!=2) || !number.text.empty() || !number.children.empty())
        throw std::invalid_argument("Invalid gift sender name or ID");
    GiftSender sender{player.text,{}};
    if (number.word) sender.id=number.word&0x0fffffffu;
    return sender;
}

RoomRecordExchange::Supplement GiftNameExchange(const GiftSender& local, std::optional<GiftSender>& peer) {
    if (peer) throw std::logic_error("Previous gift sender still active");
    return {
        [offer=local.Record()](const KscSaveValue&,bool) { return offer; },
        [id=local.id,&peer](const KscSaveValue&,const KscSaveValue& record) {
            auto sender=GiftSender::Read(record);
            if (peer || (id && id==sender.id)) return false;
            peer=std::move(sender);
            return true;
        }
    };
}

namespace {
constexpr std::array<unsigned char,4> tag{'D','I','D',1};
std::uint32_t ReadCardId(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);
    std::array<unsigned char,8> record{};
    if (!input.read(reinterpret_cast<char*>(record.data()),record.size()) ||
        input.peek()!=std::char_traits<char>::eof() || input.bad() ||
        !std::equal(tag.begin(),tag.end(),record.begin()) || record[4]>15)
        throw std::runtime_error("Invalid local friend card identity");
    return std::uint32_t(record[4])<<24 | std::uint32_t(record[5])<<16 |
           std::uint32_t(record[6])<<8 | record[7];
}
}

std::optional<std::uint32_t> ExistingCardId(const std::filesystem::path& directory) {
    const auto path=directory/"dokodemo-card-id.bin";
    if (!std::filesystem::exists(path)) return {};
    return ReadCardId(path);
}

// The handheld derives its 28-bit DOKO-ID from the local network
// address. A Windows installation owns a random replacement. It outlives
// a connection and stays outside the six files in a transferable slot.
std::uint32_t LocalCardId(const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    const auto path=directory/"dokodemo-card-id.bin";
    if (std::filesystem::exists(path)) return ReadCardId(path);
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
    if (!out) return ReadCardId(path);
    const auto written=std::fwrite(record.data(),1,record.size(),out);
    if (std::fclose(out)!=0 || written!=record.size() || ReadCardId(path)!=id)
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

RecordExchangeState RoomRecordExchange::Poll(bool cancel) try {
    if (state_==RecordExchangeState::complete || state_==RecordExchangeState::failed) return state_;
    // Back must never flush a queued offer or readiness message. Once our
    // readiness has drained, the peer can already have committed. Allow one
    // receive-only poll for its reply before abandoning this exchange.
    if (cancel && (sending_!=Phase::complete || channel_->HasPendingOutput()))
        return state_=RecordExchangeState::failed;
    const auto connection=channel_->Poll();
    if (connection==MeetingConnection::looking && !first_) return state_;
    if (connection!=MeetingConnection::connected) return state_=RecordExchangeState::failed;
    if (!first_) first_=channel_->FirstParticipant();
    if (*first_!=channel_->FirstParticipant()) return state_=RecordExchangeState::failed;
    state_=RecordExchangeState::exchanging;

    const auto next=supplement_.offer ? Phase::supplement : Phase::receipt;
    if (sending_==Phase::primary && channel_->Send(offer_)) sending_=next;
    if (const auto message=channel_->Receive()) {
        switch (receiving_) {
        case Phase::primary:
            received_=ReadPacket(*message,offer_.front());
            if (!prepare_(*received_)) return state_=RecordExchangeState::failed;
            if (supplement_.offer) {
                extra_=Packet(supplement_record,supplement_.offer(*received_,*first_));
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
    if (cancel) return state_=RecordExchangeState::failed;
    return state_;
} catch (const std::logic_error&) {
    return state_=RecordExchangeState::failed;
} catch (const std::runtime_error&) {
    return state_=RecordExchangeState::failed;
}
} // namespace dokodemo::gameplay
