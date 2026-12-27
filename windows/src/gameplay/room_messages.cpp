#include "room_messages.h"
#include "room_vocabulary.h"
#include "core_hash.h"
#include "recovered/rng_native.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr std::uint32_t integer = 0x20000000u;
constexpr std::uint32_t string = 0x60000000u;
constexpr std::uint32_t mask = 0x0fffffffu;
constexpr unsigned priority_mask = 0xf00000;

void Replace(std::string& value, std::string_view token, std::string_view replacement) {
    for (std::size_t at=0; (at=value.find(token,at))!=value.npos; at+=replacement.size())
        value.replace(at,token.size(),replacement);
}
}

bool RoomMessages::LoadDiary(const std::filesystem::path& directory, unsigned actor,
                             std::uint32_t packed_birthday, const RoomVocabulary& words, std::string& error) try {
    struct Source { const char* filename; unsigned count, length; const char* digest; };
    constexpr Source sources[]{
        {"neko-diary.bin",135,19117,"ee420ca5d96410d4991a88292595815737a530fac1f202d46db6e44b13cb5952"},
        {"robo-diary.bin",136,17603,"432153d7f478e09e7894ed41f47807ab264ef0b01349bb78a83e04694514a957"},
        {"usagi-diary.bin",136,18297,"ccdb0b348c2e3e692cd5b31843bf90811af83eba913bef37d0e6033b9818109c"},
        {"inu-diary.bin",138,19712,"85345b1cc806d12c895b4041fe5b008c7c9e03128ac9e834a9cc05cf2af014d7"},
        {"kaeru-diary.bin",135,18900,"d4021c1c1ce7e02d0bb5685ab98280df07069e14e1fffe9b190d9ce9b9d92792"}
    };
    if (actor>=std::size(sources)) throw std::invalid_argument("Invalid diary actor");
    const auto& source=sources[actor];
    std::ifstream input(directory/source.filename,std::ios::binary);
    std::vector<std::uint8_t> bytes(source.length);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),source.length) || input.peek()!=std::char_traits<char>::eof() ||
        core::sha256_hex(bytes.data(),bytes.size())!=source.digest)
        throw std::runtime_error(std::string("Missing or incorrect diary table: ")+source.filename);
    std::size_t at=0;
    const auto read=[&](unsigned width) {
        unsigned value=0;
        for(unsigned i=0;i<width;++i) value|=unsigned(bytes.at(at++))<<(8*i);
        return value;
    };
    const auto text=[&]() {
        const auto size=read(2);
        if (size>bytes.size()-at) throw std::runtime_error("Truncated diary string");
        const auto* start=reinterpret_cast<const char*>(bytes.data()+at);
        at+=size;
        return std::string(start,size);
    };
    const auto filter=[&]() {
        const auto value=read(2);
        if (value && !words.HasPredicate(value)) throw std::runtime_error("Missing diary dictionary predicate");
        return value;
    };
    if(read(4)!=0x314d4452 || read(2)!=actor || read(2)!=source.count)
        throw std::runtime_error("Invalid diary table header");
    const std::array<unsigned,2> preferred{filter(),filter()};
    std::vector<Descriptor> rows;
    rows.reserve(source.count);
    for(unsigned i=0;i<source.count;++i)
        rows.push_back({read(4),{filter(),filter()},{text(),text()},text()});
    if(at!=bytes.size()) throw std::runtime_error("Trailing diary data");
    // 1A27 -> 18E6 -> A129 adds the profile's BCD month and day to row 6.
    rows[6].key|=packed_birthday & 0xffff;
    actor_=actor;
    descriptors_=std::move(rows);
    secondary_=preferred;
    error.clear();
    return true;
} catch(const std::exception& e) {
    error=e.what();
    return false;
}

std::optional<unsigned> RoomMessages::SelectDescriptor(unsigned key, recovered::RngNativeOwner& rng) const {
    // A366 uses equality on column zero. A0BD and A19F exclude used rows
    // by setting bit 24 of the key. BI60 retains physical descriptor order.
    std::array<unsigned,descriptor_limit> matches{};
    unsigned count=0;
    for(unsigned id=0;id<descriptors_.size();++id)
        if(!used_[id] && descriptors_[id].key==key) matches[count++]=id;
    if(!count) return {};
    return matches[rng.NextC3234()%count]; // A391 also draws for a single match.
}

bool RoomMessages::FormatDiary(unsigned id, const DiaryContext& context) {
    const auto& row=descriptors_.at(id);
    const unsigned priority=row.key & priority_mask;
    if(!AdmitsPriority(priority)) return false; // A202 checks before either dictionary call.
    auto text=row.text;
    for(unsigned i=0;i<2;++i) {
        if(!row.filter[i]) continue;
        // 128C drops the preferred group on 25 of the 100 outcomes. Both
        // lookups run when present, even if the script omitted a text marker.
        const unsigned preferred=context.rng.NextC3234()%100<25 ? 0 : secondary_[i];
        const unsigned count=context.words.Candidates(row.filter[i],preferred,true,context.outing_word);
        const int word=context.words.FinishLookup(count ? context.rng.NextC3234()%count : 0);
        const auto value=context.words.Word(word,row.fallback[i],0,true);
        Replace(text,i?"$_W2":"$_W1",value);
    }
    // A2A9 reads G15 and G16. G9[1] owns the actor nickname, G9[0] the player.
    Replace(text,"$_ME",context.nickname);
    Replace(text,"$_YOU",context.player);
    if(priority==0x500000) {
        Replace(text,"$_OME",context.sender_nickname);
        Replace(text,"$_OYOU",context.sender_player);
    }
    if(priority==0x300000) {
        Replace(text,"$_FME",fields_[6].text);
        Replace(text,"$_FYOU",fields_[5].text);
    }
    return RecordDiary(id,text,priority);
}

std::optional<unsigned> RoomMessages::SelectCalendarDiary(unsigned bcd_date, const DiaryContext& context) {
    if(!NeedsCalendarSelection()) return {};
    if(descriptors_.empty()) throw std::logic_error("Diary selector has no actor table");
    // A496 -> A39C. Higher-priority rows block all lower passes, including
    // random draws. A birthday can coincide with a fixed date in rows 0..5.
    const unsigned date=bcd_date & 0xffff;
    auto id=SelectDescriptor(0x400000 | date,context.rng);
    if(!id && AdmitsPriority(0x300000) && fields_[4].word) {
        // A356 combines the local actor and friend actor, including tagged zero.
        const unsigned other=fields_[4].word & mask;
        if(other<5) id=SelectDescriptor(0x300000 | (actor_<<4) | other,context.rng);
    }
    if(!id && AdmitsPriority(0x200000)) id=SelectDescriptor(0x200000 | (date>>8),context.rng);
    if(!id && AdmitsPriority(0x100000)) id=SelectDescriptor(0x100000,context.rng);
    if(!id || !FormatDiary(*id,context)) return {};
    return id;
}

bool RoomMessages::RememberCardMeeting(const KscSaveValue& peer, recovered::RngNativeOwner& rng) {
    // 8C401..8C432 submits the player, nickname and actor to GAME50. The
    // native card exchange already owns the same peer's fields 1, 21 and 22.
    if(peer.word!=0x9000001e || peer.children.size()!=30) return false;
    const auto& player=peer.children[1];
    const auto& nickname=peer.children[21];
    const unsigned actor=peer.children[22].word;
    if(actor<integer || actor>=integer+5 || player.text.empty() || nickname.text.empty()) return false;

    // 8D14F..8D179 draws a participant then advances past self. On a
    // two-participant link both results refer to the one other card.
    rng.NextC3234();
    // A083 preserves an earlier encounter on 0..6. Tagged actor zero is present.
    if(fields_[4].word && rng.NextC3234()%10<=6) return false;
    fields_[4]={actor,{},{}};
    fields_[5]={string,player.text,{}};
    fields_[6]={string,nickname.text,{}};
    return true;
}

bool RoomMessages::RecordScheduledDiary(unsigned descriptor, std::string_view source, unsigned priority,
                                        const DiaryContext& context) {
    // A519/A4D2 already selected this descriptor. Use A202 for substitutions
    // here too, including the first word of ROBO's extension entry (row 10).
    const auto& row=descriptors_.at(descriptor);
    if((row.key & priority_mask)!=priority || source!=row.text)
        throw std::invalid_argument("Scheduled diary descriptor does not match the actor table");
    return !DescriptorUsed(descriptor) && FormatDiary(descriptor,context);
}

void RoomMessages::Clear() { fields_ = {}; } // A145: assign NIL to every field.

void RoomMessages::ResetActor() {
    Clear();
    used_.reset();
    saved_used_.fill(0);
}

bool RoomMessages::DescriptorUsed(unsigned id) const { return used_.test(id); }

void RoomMessages::PrepareUsedDescriptorsForSave() {
    // A0F3 calls 181A(true) for active entries; previously saved bits stay set.
    for (unsigned id=0; id<used_.size(); ++id)
        if (used_[id]) saved_used_[id/28] |= integer | (1u << (id%28));
}

KscSaveValue RoomMessages::UsedDescriptorsSaveTable() const {
    KscSaveValue body{0x90000005u, {}, {}};
    for (const auto word : saved_used_) body.children.push_back({word, {}, {}});
    return {0xb0000000u, {}, {std::move(body)}};
}

void RoomMessages::RestoreUsedDescriptors(const KscSaveValue& ref) {
    if (ref.word!=0xb0000000u || !ref.text.empty() || ref.children.size()!=1)
        throw std::invalid_argument("Expected G59CE reference");
    const auto& body=ref.children[0];
    if (body.word!=0x90000005u || !body.text.empty() || body.children.size()!=saved_used_.size())
        throw std::invalid_argument("Expected five G59CE words");
    std::array<std::uint32_t,5> saved;
    for (unsigned i=0; i<saved.size(); ++i) {
        const auto& field=body.children[i];
        if ((field.word && field.word>>28!=2) || !field.text.empty() || !field.children.empty())
            throw std::invalid_argument("Invalid G59CE word");
        saved[i]=field.word;
    }
    // The graph is loaded into a fresh actor whose compiled descriptor flags start clear.
    // Keep unused high bits in the saved owner.
    for (unsigned id=0; id<used_.size(); ++id)
        used_.set(id,(saved[id/28] & (1u << (id%28)))!=0);
    saved_used_=saved;
}

bool RoomMessages::AdmitsPriority(unsigned candidate) const {
    const auto prior = fields_[3].word;
    if (!prior) return true;
    const auto priority = prior & mask;
    return priority < 0x500000u && candidate > priority; // A168
}

bool RoomMessages::RecordDiary(unsigned descriptor_id, std::string_view text, unsigned priority) {
    if (!AdmitsPriority(priority)) return false;
    if (descriptor_id >= used_.size() || (priority & ~0xf00000u) || text.find('\0') != text.npos)
        throw std::invalid_argument("Invalid diary descriptor or formatted text");
    KscSaveValue copy{string, std::string(text), {}};
    if (fields_[1].word)
        used_.reset(fields_[1].word & mask);
    used_.set(descriptor_id);
    fields_[1] = {integer | descriptor_id, {}, {}};
    fields_[2] = std::move(copy);
    fields_[3] = {integer | priority, {}, {}};
    return true;
}

bool RoomMessages::NeedsCalendarSelection() const {
    // A496 tests [0] first. The normal first-day GAME71 flag is zero.
    if (fields_[0].word & mask) return false;
    // A39C asks A168 before examining G408F for a calendar match.
    return AdmitsPriority(0x400000);
}

KscSaveValue RoomMessages::SaveTable() const {
    KscSaveValue body{0x90000007u, {}, {fields_.begin(), fields_.end()}};
    return {0xb0000000u, {}, {std::move(body)}};
}

void RoomMessages::ValidateSaveTable(const KscSaveValue& ref) {
    if (ref.word != 0xb0000000u || !ref.text.empty() || ref.children.size() != 1)
        throw std::invalid_argument("Expected G44C8 reference");
    const auto& row = ref.children.front();
    if (row.word != 0x90000007u || !row.text.empty() || row.children.size() != 7)
        throw std::invalid_argument("Expected seven G44C8 fields");
    for (unsigned i = 0; i < row.children.size(); ++i) {
        const auto& field = row.children[i];
        const bool text_column = i == 2 || i == 5 || i == 6;
        const bool is_text = field.word == string;
        const auto tag = field.word >> 28;
        const bool value_ok = field.word == 0 || (text_column ? is_text :
            (i == 0 ? field.word == 1 || tag == 1 || tag == 2 : tag == 2));
        if ((i==1 && (field.word&mask)>=descriptor_limit) || !value_ok || !field.children.empty() || (!is_text && !field.text.empty()) ||
            field.text.find('\0') != field.text.npos)
            throw std::invalid_argument("Invalid G44C8 field");
    }
}

void RoomMessages::RestoreSaveTable(const KscSaveValue& ref) {
    ValidateSaveTable(ref);
    std::array<KscSaveValue,7> staged;
    const auto& cells = ref.children.front().children;
    std::copy(cells.begin(), cells.end(), staged.begin());
    fields_ = std::move(staged);
}
} // namespace dokodemo::gameplay
