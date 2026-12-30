#include "room_inventory.h"
#include "recovered/calendar_native.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr std::uint32_t integer = 0x20000000u, truth = 0x10000000u;
constexpr std::uint32_t string_tag = 0x60000000u;
int NumberFromBcd(unsigned n) { return int(n / 16 * 10 + n % 16); }

void RefreshView(RoomInventoryItem& item) {
    item.id = int(item.fields[0] & 0x0fffffffu);
    const auto date = item.fields[4] & 0x0fffffffu;
    item.year = NumberFromBcd(date >> 16);
    item.month = NumberFromBcd((date >> 8) & 255);
    item.day = NumberFromBcd(date & 255);
    item.category = item.fields[7] ? 0 : (item.fields[5] & 0x0fffffffu) ? 2 : 1;
}

bool ReadWord(std::istream& in, unsigned& value) {
    unsigned char b[2];
    if (!in.read(reinterpret_cast<char*>(b), 2)) return false;
    value = b[0] | (unsigned(b[1]) << 8);
    return true;
}
bool ReadString(std::istream& in, std::string& text) {
    unsigned length;
    if (!ReadWord(in,length) || length>1024) return false;
    text.resize(length);
    return bool(in.read(text.data(),length)) && text.find('\0')==text.npos;
}

std::string WithGiver(std::string_view format, std::string_view giver) {
    std::string out;
    constexpr std::string_view variable="$_WORD";
    for (;;) {
        const auto at=format.find(variable);
        out.append(format.substr(0,at));
        if (at==format.npos) return out;
        out.append(giver);
        format.remove_prefix(at+variable.size());
    }
}
}

bool RoomInventory::Load(const std::filesystem::path& game_directory,std::string& error) {
    std::ifstream in(game_directory/"post-profile/gift-templates.bin",std::ios::binary);
    std::array<char,4> magic{};
    decltype(gifts_) data{};
    if (!in.read(magic.data(),magic.size()) || std::string_view(magic.data(),4)!="RIG2") {
        error="Missing or invalid KSC gift templates";
        return false;
    }
    for (auto& actor:data) for (auto& gift:actor) {
        unsigned low, high;
        if (!ReadWord(in,gift.id) || gift.id>=208 || !ReadWord(in,low) || !ReadWord(in,high) ||
            (high >> 12) != 2 || !ReadString(in,gift.name) ||
            !ReadString(in,gift.description)) {
            error="Malformed KSC gift record";
            return false;
        }
        gift.property = low | (high << 16);
    }
    if (in.peek()!=std::istream::traits_type::eof()) {
        error="Unexpected trailing KSC gift data";
        return false;
    }
    gifts_=std::move(data);
    loaded_=true;
    return true;
}

int RoomInventory::AwardGift(unsigned actor,unsigned choice,std::string_view nickname,int year,int month,int day) {
    const auto record=recovered::CalendarRecord689B8({year,month,day,0,0});
    const int payload=int(recovered::CalendarScalar7C660(record)&0x0fffffffu);
    const int minute=payload&0x08000000 ? payload-0x10000000 : payload;
    return AwardGiftOnDate(actor,choice,nickname,recovered::CalendarBcdDate68FE0(minute));
}

int RoomInventory::AwardGiftOnDate(unsigned actor,unsigned choice,std::string_view nickname,std::uint32_t date) {
    if (!loaded_ || actor>=gifts_.size() || choice>=gifts_[actor].size()) return -1;
    const auto empty=std::find_if(slots_.begin(),slots_.end(),[](const auto& item){return item.id<0;});
    if (empty==slots_.end()) return -1;
    const auto& gift=gifts_[actor][choice];
    const int row=int(empty-slots_.begin());
    // 3161 reads the catalogue property, 31B5 substitutes both strings and
    // 304E copies the constructed row into the first vacancy and stamps its date.
    StoreOutingGift(row,gift.id,gift.property & 0x0fffffffu,date,
                    WithGiver(gift.name,nickname),WithGiver(gift.description,nickname));
    return row;
}

void RoomInventory::StoreOutingGift(int slot,unsigned id,unsigned property,std::uint32_t date,
                                    std::string name,std::string description) {
    if(!loaded_ || slot<0 || slot>=slot_count || slots_[slot].id>=0 || id>=208 || property>2)
        throw std::logic_error("Invalid gift delivery");
    RoomInventoryItem item;
    item.slot=slot;
    item.fields={integer | id, string_tag, string_tag, integer | property,
                 integer | (date & 0x0fffffffu), integer, 0, 0, 0, integer};
    item.name=std::move(name);
    item.description=std::move(description);
    RefreshView(item);
    slots_[slot]=std::move(item);
    Rebuild();
}

namespace {
KscSaveValue Reference(KscSaveValue array) {
    KscSaveValue result{0xb0000000u,{},{}};
    result.children.push_back(std::move(array));
    return result;
}

const std::vector<KscSaveValue>& RowElements(const KscSaveValue& ref, unsigned length) {
    if (ref.word >> 28 != 11 || !ref.text.empty() || ref.children.size()!=1)
        throw std::invalid_argument("Missing inventory array reference");
    const auto& list=ref.children.front();
    if (list.word!=(0x90000000u|length) || !list.text.empty() || list.children.size()!=length)
        throw std::invalid_argument("Unexpected inventory array dimensions");
    return list.children;
}
}

KscSaveValue RoomInventory::SaveRow(unsigned slot) const {
    if (!loaded_) throw std::logic_error("Inventory definitions not loaded");
    const auto& item=slots_.at(slot);
    KscSaveValue array{0x9000000au,{},{}};
    array.children.resize(10);
    for (unsigned i=0;i<10;++i) array.children[i].word=item.fields[i];
    array.children[1].text=item.name;
    array.children[2].text=item.description;
    return Reference(std::move(array));
}

std::vector<unsigned> RoomInventory::ExchangeableGifts() const {
    std::vector<unsigned> gifts;
    for (const auto& item : slots_)
        if (item.id>=0 && !item.fields[7]) gifts.push_back(unsigned(item.slot));
    std::stable_sort(gifts.begin(),gifts.end(),[&](unsigned a,unsigned b) {
        return slots_[a].category>slots_[b].category;
    });
    return gifts;
}

KscSaveValue RoomInventory::OfferGift(unsigned slot) const {
    const auto* item=slot_item(int(slot));
    if (!item || item->fields[7]) throw std::invalid_argument("Gift is absent or placed in the room");
    auto gift=std::move(SaveRow(slot).children.front());
    // Model handles, placement, and exchange-category marks are local.
    for (unsigned i=4;i<gift.children.size();++i) gift.children[i]={};
    return gift;
}

unsigned RoomInventory::GiftDestination(unsigned offered) const {
    const auto* item=slot_item(int(offered));
    if (!item || item->fields[7]) throw std::invalid_argument("Gift is absent or placed in the room");
    // NEKO 8C9F4 releases the outgoing item before 304E takes the first
    // vacancy found by 2FFD. An earlier gap wins over the offered slot.
    for (unsigned i=0;i<offered;++i) if (!slot_item(int(i))) return i;
    return offered;
}

RoomInventory RoomInventory::WithGiftSwap(unsigned slot,const KscSaveValue& gift,std::uint32_t date) const {
    const auto destination=GiftDestination(slot);
    if (gift.word!=0x9000000au || gift.children.size()!=10 ||
        !gift.text.empty() || !gift.children[0].word || gift.children[1].text.empty())
        throw std::invalid_argument("Invalid gift exchange record");
    const auto& fields=gift.children;
    for (unsigned i=0;i<fields.size();++i) {
        const auto& field=fields[i];
        if (!field.children.empty() || field.text.size()>1024 ||
            (i>=4 && (field.word || !field.text.empty())))
            throw std::invalid_argument("Gift includes unsupported data from the sending room");
    }
    auto next=*this;
    auto table=SaveTable();
    auto received=gift;
    // 304E gives the new owner a storage row and stamps the acquisition date.
    received.children[4].word=integer|(date&0x0fffffffu);
    received.children[5].word=integer;
    received.children[9].word=integer;
    auto& rows=table.children.front().children;
    if (destination!=slot) rows.at(slot)=std::move(rows.at(destination));
    rows.at(destination)=Reference(std::move(received));
    next.RestoreSaveTable(table);
    return next;
}

KscSaveValue RoomInventory::SaveTable() const {
    KscSaveValue table{0x90000000u|slot_count,{},{}};
    table.children.reserve(slot_count);
    for (unsigned i=0;i<slot_count;++i) table.children.push_back(SaveRow(i));
    return Reference(std::move(table));
}

void RoomInventory::RestoreSaveTable(const KscSaveValue& table) {
    if (!loaded_) throw std::logic_error("Inventory definitions not loaded");
    const auto& rows=RowElements(table,slot_count);
    RoomInventory next;
    next.gifts_=gifts_;
    next.loaded_=true;
    for (unsigned i=0;i<slot_count;++i) {
        const auto& row=RowElements(rows[i],10);
        const bool vacant=row.front().word==0;
        auto& item=next.slots_[i];
        for (unsigned j=0;j<10;++j) {
            const auto& cell=row[j];
            const auto word=cell.word;
            const bool text_field=j==1 || j==2;
            if (!cell.children.empty() || (vacant && word) ||
                ((!text_field || !word) && !cell.text.empty()) ||
                cell.text.find(char(0))!=std::string::npos)
                throw std::invalid_argument("Invalid inventory cell");
            if (vacant) continue;
            bool valid=false;
            switch (j) {
            case 0: valid=word>=integer && word<integer+208; break;
            case 1: case 2: valid=!word || word==string_tag; break;
            case 3: case 4: case 9: valid=(word>>28)==2; break;
            case 5: valid=word==integer || word==truth || word==truth+1; break;
            case 6: case 7: case 8: valid=!word || (word>>28)==2; break;
            }
            if (!valid) throw std::invalid_argument("Unsupported first-day inventory field");
            item.fields[j]=word;
        }
        if (!vacant) {
            item.slot=int(i);
            item.name=row[1].text;
            item.description=row[2].text;
            RefreshView(item);
        }
    }
    next.Rebuild();
    *this=std::move(next);
}

std::uint32_t RoomInventory::PlacementWord(int slot,unsigned field) const {
    const auto* item=slot_item(slot);
    if (!item || field<6 || field>9) throw std::out_of_range("Invalid inventory placement field");
    return item->fields[field];
}

void RoomInventory::SetPlacementWord(int slot,unsigned field,std::uint32_t word) {
    if (!slot_item(slot) || field<6 || field>9) throw std::out_of_range("Invalid inventory placement field");
    if (word>>28!=2 && (word || field==9)) throw std::invalid_argument("Invalid KSC placement value");
    auto& item=slots_[slot];
    item.fields[field]=word;
    RefreshView(item);
}

void RoomInventory::Rebuild() {
    visible_rows_.clear();
    for (const auto& item:slots_) {
        // The Windows channel can exchange stored items only. An item in
        // the scene keeps its placement even when the offer tab changes.
        if (item.id>=0 && (!offering() || !item.fields[7]) &&
            (filter_==1 || filter_==5 || int(filter_)-2==item.category))
            visible_rows_.push_back(unsigned(item.slot));
    }
    if (filter_==5) {
        const auto date=[&](unsigned i){const auto& r=slots_[i];return std::tie(r.year,r.month,r.day);};
        std::stable_sort(visible_rows_.begin(),visible_rows_.end(),[&](unsigned a,unsigned b){return date(a)>date(b);});
    }
    selection_=visible_rows_.empty()?0:std::min(selection_,count()-1);
    gift_scroll_=gift_target_=0;
}

float RoomInventory::scroll_offset() const {
    if (mode_!=Mode::bag) return gift_scroll_;
    return selection_>2 ? float(62*(selection_-2)) : 0.f;
}

const RoomInventoryItem* RoomInventory::slot_item(int slot) const {
    return slot>=0 && unsigned(slot)<slots_.size() && slots_[slot].id>=0 ? &slots_[slot] : nullptr;
}
const RoomInventoryItem* RoomInventory::item_at(unsigned i) const {
    return i<count()? &slots_[visible_rows_[i]]:nullptr;
}

void RoomInventory::Open(int requested_slot,std::uint32_t held_buttons,bool away,
                         const DirectionRepeats::Samples& samples) {
    if (visible()) return;
    OpenList(Mode::bag,requested_slot,held_buttons,away,samples);
}

void RoomInventory::OpenGift(int requested_slot,std::uint32_t held_buttons,
                             const DirectionRepeats::Samples& samples) {
    if (visible() || requested_slot < -1 ||
        (requested_slot==-1 ? ExchangeableGifts().empty() : !slot_item(requested_slot)))
        throw std::logic_error("Invalid GAME67 inventory request");
    // 1A544 passes mode 1 to 362C8. 36514 changes it to mode 2 only
    // when the script supplied the receiver's actual storage index.
    OpenList(requested_slot<0?Mode::offer:Mode::received,requested_slot,held_buttons,false,samples);
}

std::optional<RoomGiftEvent> RoomInventory::TakeGiftEvent() {
    return std::exchange(gift_event_,std::nullopt);
}

void RoomInventory::OpenList(Mode mode,int requested_slot,std::uint32_t held_buttons,bool away,
                             const DirectionRepeats::Samples& samples) {
    if (gift_event_) throw std::logic_error("Missing delivery of inventory event 35");
    mode_=mode;
    filter_=offering()?4:1; // 3652C starts at marked items, with all tabs accessible.
    selection_=event_=0; event_slot_=-1;
    // BOOT 3690C only adds the two room placement commands when 1B214 reports home.
    first_action_=away?2:0;
    action_cursor_=action_frame_=0;
    effects_.push_back(12); // 364CC
    previous_=held_buttons;
    directions_.Open(held_buttons,samples);
    Rebuild();
    const auto row=std::find(visible_rows_.begin(),visible_rows_.end(),unsigned(requested_slot));
    if (row!=visible_rows_.end()) selection_=unsigned(row-visible_rows_.begin());
    // 36370 maps slot to row. The last row opens with its predecessor.
    if (viewing_gift() && count()>=2)
        gift_scroll_=gift_target_=float(62*std::min(selection_,count()-2));
    phase_=Phase::opening;
}

std::string_view RoomInventory::ActionLabel(unsigned i) {
    // BOOT DA5F4/DA604/DA5D0/DA5E8/DA5C4, source mode 0 at home.
    static constexpr std::array<std::string_view,5> labels{
        "\x82\xa8\x95\x94\x89\xae\x82\xc9\x82\xa9\x82\xb4\x82\xe9",
        "\x82\xb5\x82\xdc\x82\xc1\x82\xc4\x82\xa8\x82\xad",
        "\x83\x76\x83\x8c\x83\x5b\x83\x93\x83\x67\x8c\xf0\x8a\xb7\x82\xc9\x8e\x67\x82\xa4",
        "\x82\xb7\x82\xc4\x82\xbf\x82\xe1\x82\xa4",
        "\x82\xe2\x82\xc1\x82\xcf\x83\x84\x83\x81"};
    return i<labels.size()?labels[i]:std::string_view{};
}

std::string_view RoomInventory::VisibleActionLabel(unsigned row) const {
    if (row>=action_count()) return {};
    if (!offering()) return ActionLabel(first_action_+row);
    // 368E4 selects DA5B8 (offer) and DA5C4 (back).
    return row==0 ? "\x8f\x6f\x95\x69\x82\xb7\x82\xe9" : ActionLabel(4);
}

std::vector<unsigned> RoomInventory::TakeEffects() {
    std::vector<unsigned> result;
    result.swap(effects_);
    return result;
}

void RoomInventory::OpenActions(unsigned cursor) {
    phase_=Phase::action_open;
    action_cursor_=cursor;
    action_frame_=0;
    effects_.push_back(10); // FFFC starts SELECT clip 13.
}

void RoomInventory::Queue(unsigned event) {
    if (const auto* item=selected_item()) {
        event_=event; event_slot_=item->slot; phase_=Phase::pending;
    }
}
void RoomInventory::CompleteAction() {
    if (phase_!=Phase::pending) return;
    auto& item=slots_.at(event_slot_);
    switch (event_) {
    case 13: case 14: case 15:
        // 8DBA9, 8DBC7 and 8DBE5 supply FALSE, FALSE and TRUE to 2FBC.
        item.fields[5] = truth | unsigned(event_ == 15);
        RefreshView(item);
        break;
    case 16: item={}; break;
    default: return;
    }
    event_=0; event_slot_=-1; Rebuild(); phase_=Phase::list;
}

void RoomInventory::Step(std::uint32_t buttons,bool fade_complete) {
    // 3622C eases the list toward the target by 1/8 per update.
    if (mode_!=Mode::bag) gift_scroll_+=(gift_target_-gift_scroll_)*.125f;
    const auto edges=buttons & ~previous_;
    previous_=buttons;
    // BOOT 3663C, 366FC, 367B8 and 367FC all use 94F90(held,10,2).
    constexpr auto dirs=DirectionRepeats::masks;
    const auto move=directions_.Tick(buttons);
    const bool ok=(edges&0x2000)!=0, back=(edges&0x4000)!=0;
    if (phase_==Phase::opening || phase_==Phase::closing) {
        if (fade_complete) phase_=phase_==Phase::opening?Phase::list:Phase::closed;
    } else if (phase_==Phase::list) {
        bool wrapped=false;
        if (move[0]) {
            if (selection_+1<count()) ++selection_;
            else if (count() && (edges&dirs[0])) { selection_=0; wrapped=true; }
            else return;
            effects_.push_back(6);
        } else if (move[1]) {
            if (selection_) --selection_;
            else if (count() && (edges&dirs[1])) { selection_=count()-1; wrapped=true; }
            else return;
            effects_.push_back(6);
        } else if (move[2] || move[3]) {
            const unsigned prev=filter_;
            if (move[2]) { if (filter_<5) ++filter_; else if (edges&dirs[2]) filter_=1; }
            else { if (filter_>1) --filter_; else if (edges&dirs[3]) filter_=5; }
            if (prev!=filter_) { selection_=0; Rebuild(); effects_.push_back(6); }
        } else if (ok) {
            // 36844 blocks actions in the read-only list.
            if (count() && !viewing_gift()) { OpenActions(0); effects_.push_back(4); }
        } else if (back && !offering()) { // 3696C ignores Cross while selecting an offer.
            effects_.push_back(5); effects_.push_back(12); // 36990 then 365BC
            phase_=Phase::closing;
            if (viewing_gift()) gift_event_=RoomGiftEvent{35,-1}; // 369B4
        }
        if (mode_!=Mode::bag) {
            // 36684/3673C keep the cursor within the first 124 pixels
            // of the 186-pixel scissor. A wrapped selection moves to an end.
            const float y=float(62*selection_);
            gift_target_=std::clamp(gift_target_,y-62.f,y);
            // Keep wrapped rows visible on both screens. Offers also need
            // immediate focus during repeats because Circle can accept them.
            if ((offering() || wrapped) && (y<gift_scroll_ || y+62.f>gift_scroll_+186.f))
                gift_scroll_=gift_target_;
        }
    } else if (phase_==Phase::action_open || phase_==Phase::action_close) {
        if (++action_frame_<10) return;
        if (phase_==Phase::action_open) { phase_=Phase::actions; return; }
        // 36A4C offers a Yes/No question for the first of two commands.
        // 36A9C uses the full DA640 command table in the ordinary bag.
        if (action_cursor_+1==action_count()) phase_=Phase::list;
        else if (offering() || first_action_+action_cursor_==3) {
            // The final action-list frame has already counted this sample.
            const auto& held=directions_.samples();
            confirmation_.Open(buttons,true,{held[2],held[3]});
            phase_=Phase::confirm;
        } else Queue(13+first_action_+action_cursor_);
    } else if (phase_==Phase::actions) {
        const unsigned rows=action_count();
        if (move[0]) {
            if (action_cursor_+1<rows || (edges&dirs[0])) {
                action_cursor_=(action_cursor_+1)%rows;
                effects_.push_back(6);
            }
        } else if (move[1] && (action_cursor_ || (edges&dirs[1]))) {
            action_cursor_=(action_cursor_+rows-1)%rows;
            effects_.push_back(6);
        }
        // 368B4 gives FFFC a disabled Cross cancellation flag. Last list
        // entry returns to the inventory when the player accepts it.
        if (ok) {
            effects_.push_back(4); effects_.push_back(11);
            action_frame_=0;
            phase_=Phase::action_close;
        }
    } else if (phase_==Phase::confirm) {
        confirmation_.Step(buttons);
        const auto mask=confirmation_.se_mask();
        for (unsigned i:{4u,6u,10u,11u}) if (mask&(1u<<i)) effects_.push_back(i);
        if (!confirmation_.result()) return;
        if (confirmation_.result()!=1) OpenActions(action_count()-2); // 36C68, 36BA0, 36CD4
        else if (!offering()) Queue(16);
        else {
            // 36CF4 sends the mapped storage slot, never the filtered row.
            const auto* item=selected_item();
            if (!item || item->fields[7]) throw std::logic_error("Lost gift offer");
            gift_event_=RoomGiftEvent{35,item->slot};
            effects_.push_back(12);
            phase_=Phase::closing;
        }
    }
}
} // namespace dokodemo::gameplay
