#include "room_shiritori.h"
#include "room_exchange_save.h"
#include "room_learned_word.h"
#include "room_scene_models.h"
#include "room_vocabulary.h"
#include "recovered/game_primitives.h"
#include <algorithm>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr std::uint8_t play=1, pass=2, pass_received=3;
constexpr unsigned word_ticks=36, reply_wait=30, seat_wait=30;

bool ValidText(std::string_view text) {
    if (text.empty() || text.size()>60) return false;
    for (std::size_t cursor=0;cursor<text.size();) {
        recovered::Glyph glyph;
        if (!recovered::read_glyph(reinterpret_cast<const std::uint8_t*>(text.data()+cursor),
                text.size()-cursor,glyph) || glyph.index<32 || glyph.index>=8224) return false;
        cursor+=glyph.consumed;
    }
    return true;
}

std::optional<RoomShiritori::Word> ReadWord(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size()<3 || bytes.front()!=play || !bytes[1] || bytes[1]>=bytes.size()-2) return {};
    const auto* text=reinterpret_cast<const char*>(bytes.data()+2);
    RoomShiritori::Word word{std::string(text,bytes[1]),std::string(text+bytes[1],bytes.size()-2-bytes[1])};
    const auto kana=ShiritoriKana(word.reading);
    if (!kana || !ValidText(word.text)) return {};
    word.kana=*kana;
    return word;
}
} // namespace

void ShiritoriSeatCues::Eliminate(unsigned actor,std::vector<RoomSound>& effects) {
    // GAME76: 464A8 checks +664 and +624 before calling 46660. The caller
    // at 1D2D4 then calls 46660 unconditionally. Both read the local actor.
    const RoomSound cue{actor,4,10,128,false};
    if (!eliminating_ && participants_>=2) {
        effects.push_back(cue);
        eliminating_=true;
    }
    effects.push_back(cue);
}

void ShiritoriSeatCues::Select(unsigned seat,std::vector<RoomSound>& effects) {
    // GAME77: 46138 skips a pending elimination, one remaining participant,
    // and a seat not found in the active roster. Only a change of +628 sounds.
    if (eliminating_ || participants_<2 || seat>=participants_ || seat==current_) return;
    current_=seat;
    effects.push_back({5,0,6,128,false}); // 46214
}

RoomShiritori::RoomShiritori(std::unique_ptr<RoomMeetingChannel> channel,const RoomVocabulary& vocabulary,unsigned actor)
    : channel_(std::move(channel)), actor_(actor) {
    for (unsigned row=0;row<vocabulary.row_count();++row) {
        if (!(vocabulary.FieldInt(row,0)&0x4000) || !vocabulary.HasField(row,1)) continue;
        const auto written=vocabulary.FieldText(row,1), reading=vocabulary.FieldText(row,2);
        const auto kana=ShiritoriKana(reading);
        if (kana && ValidText(written)) candidates_.push_back({std::string(written),std::string(reading),*kana,row});
    }
    // 8CCD3 and 8CCE0 allocate two 30-field word records. 8CFAF loops
    // after each accepted word. Alternation and unique local rows already
    // bound the history to two plays per candidate plus a peer opener.
    history_.reserve(2*candidates_.size()+1);
    used_rows_.reserve(candidates_.size());
}

bool RoomShiritori::Eligible(const Word& word) const {
    if (!history_.empty() && history_.back().kana[1]!=word.kana[0]) return false;
    return std::none_of(history_.begin(),history_.end(),[&](const Word& previous) {
        return previous.reading==word.reading || previous.text==word.text;
    });
}

void RoomShiritori::Accept(Word word,bool local) {
    if (local) used_rows_.push_back(word.row);
    history_.push_back(std::move(word));
    last_local_=local;
    turn_=!local;
    delay_=word_ticks;
}

bool RoomShiritori::CommitScore(RoomExchangeSave& progress, RoomSceneModels& models, std::uint32_t date) {
    // 8CE9A snapshots the accepted count at elimination. In a pair this is
    // also the survivor's final count. 8BCD8 adds 2 * (players - place).
    if (score_committed_ || (state_!=ShiritoriState::won && state_!=ShiritoriState::lost)) return false;
    auto next=progress.WithShiritoriAward(turns()+(state_==ShiritoriState::won ? 2u : 0u),date);
    const bool promoted=next.rank()>progress.rank();
    if (promoted) models.ReplaceShiritori(progress,next); // 8CFDB -> 8BE51 -> 3C45
    progress=next; // 8D01F -> 8BF70 -> 8BE98
    score_committed_=true;
    return promoted;
}

ShiritoriState RoomShiritori::Poll(std::vector<RoomSound>& effects) {
    // NEKO 8CF83 waits 30 updates after GAME58 before selecting the next
    // participant at 8CFAC. A fast peer can already own the following word.
    if (seat_ticks_ && !--seat_ticks_)
        seat_cues_.Select(next_seat_,effects);
    // NEKO 8CF37 increments the count after the line. Finish the previous
    // word before a fast peer can fill the next slot in this same update.
    if (count_ticks_ && !--count_ticks_) {
        effects.push_back({5,1,3,128,false}); // GAME58(nonzero), BOOT 46128
        next_seat_=turns()%seats;
        seat_ticks_=seat_wait;
    }

    const auto previous=turns();
    const bool own_word=last_local_, already_passed=passed_ || peer_passed_;
    if (PollPeer()==ShiritoriState::failed) count_ticks_=seat_ticks_=0;
    const bool accepted=turns()!=previous;
    // No candidate (255) gives result 1 at 8B8AC. Its placeholder also goes through
    // GAME70 (8CC5E), but 8CE63 bypasses the count for a lost turn.
    const bool eliminated=!already_passed && (passed_ || peer_passed_);
    if (accepted || eliminated)
        effects.push_back({5,1,1,128,false}); // BOOT 4644C
    if (eliminated) {
        seat_ticks_=0;
        seat_cues_.Eliminate(actor_,effects); // 8CED5, before 8CEE9 exits the two-player loop
    }
    if (accepted) {
        // The Windows notice presents the whole word in one frame. Only
        // 8CF1E -> 8A9B2 waits another 30 ticks for a reply to our word.
        // Preserve the interval after the count (8CF83) on that path.
        const auto extra=own_word && !last_local_ ? reply_wait : 0u;
        count_ticks_=1+extra;
        delay_+=extra;
    }
    return state();
}

ShiritoriState RoomShiritori::PollPeer() {
    if (state_!=ShiritoriState::waiting && state_!=ShiritoriState::playing) return state_;
    if (!channel_) return state_=ShiritoriState::failed;
    const auto connection=channel_->Poll();
    if (connection==MeetingConnection::looking) return state_;
    if (connection!=MeetingConnection::connected) return state_=ShiritoriState::failed;
    if (state_==ShiritoriState::waiting) {
        state_=ShiritoriState::playing;
        turn_=channel_->FirstParticipant();
        local_seat_=turn_ ? 0u : 1u;
    }
    if (const auto payload=channel_->Receive()) {
        if (payload->size()==1 && payload->front()==pass_received && passed_)
            return state_=ShiritoriState::lost;
        if (passed_ || turn_ || peer_passed_) return state_=ShiritoriState::failed;
        if (payload->size()==1 && payload->front()==pass) {
            peer_passed_=true;
        } else {
            auto word=ReadWord(*payload);
            if (!word || !Eligible(*word)) return state_=ShiritoriState::failed;
            Accept(std::move(*word),false);
        }
    }
    if (peer_passed_) {
        if (!acknowledged_) acknowledged_=channel_->Send({pass_received});
        if (acknowledged_ && !channel_->HasPendingOutput()) state_=ShiritoriState::won;
        return state_;
    }
    if (!turn_ || passed_ || (delay_ && --delay_)) return state_;
    const auto next=std::find_if(candidates_.begin(),candidates_.end(),[&](const Word& word) {
        return Eligible(word);
    });
    if (next==candidates_.end()) {
        // 8B8AC eliminates the player with no matching word. In a pair
        // a single player remains at 8CEE3. Confirm the pass at both ends.
        passed_=channel_->Send({pass});
        return state_;
    }
    std::vector<std::uint8_t> payload{play,std::uint8_t(next->text.size())};
    payload.insert(payload.end(),next->text.begin(),next->text.end());
    payload.insert(payload.end(),next->reading.begin(),next->reading.end());
    if (channel_->Send(payload)) Accept(*next,true);
    return state_;
}

} // namespace dokodemo::gameplay
