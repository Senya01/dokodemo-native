#include "room_notebook_extra.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include "profile_date.h"
#include "room_item_actions_renderer.h"
#include "room_vocabulary.h"
#include "recovered/rng_native.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr Cb2aMedia note{"NOTE.CB2A",23129,"bb08a19dc8f597f2fdc2421ba8697b2622a7201923fd6111e16b5c0680461958",
    "note-textures.bin",477800,"2d84b736adc9cc93f2ad45007e396f14e6dd336d75612cbfb708407f9ad90d3c"};
int Bcd(unsigned n) { return int((n&15)+10*((n>>4)&15)+100*((n>>8)&15)); }
}
bool RoomFriendNotebook::Load(const std::filesystem::path& dir,std::string& error) {
    std::array<std::uint8_t,52> text{};
    std::ifstream input(dir/"friend-labels.bin",std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(text.data()),text.size()) || input.peek()!=EOF ||
        core::sha256_hex(text.data(),text.size())!=
            "3b961394a81df88e74b0b55ed7e22946f014a9c7a894b9888d27172b6f7b4d74") {
        error="Missing or incorrect friend notebook labels";
        return false;
    }
    // D9CF0, D9D08, D9CFC and D9D28 in display order, without terminators.
    const auto* bytes=reinterpret_cast<const char*>(text.data());
    labels_[0].assign(bytes,10);
    labels_[1].assign(bytes+10,14);
    labels_[2].assign(bytes+24,10);
    labels_[3].assign(bytes+34,18);
    const auto common=dir.parent_path()/"title";
    return scene_.Load(dir,note,error) && select_.Load(common,item_select_media,error) &&
           prompt_.Load(common,item_question_media,error);
}
void RoomFriendNotebook::Open(std::uint32_t buttons,const RoomVocabulary* vocabulary,Purpose purpose,
                              const DirectionRepeats::Samples& samples) {
    purpose_=purpose;
    chosen_guest_=-1;
    phase_=Phase::opening;
    vocabulary_=vocabulary;
    tab_=action_=action_count_=frame_=0;
    own_card_=true;
    ReadContacts();
    previous_=buttons;
    directions_.Open(buttons,samples);
    effects_={12};
}
void RoomFriendNotebook::ReadContacts() {
    contacts_.clear();
    // 2CF10 scans GAME11's relative slots 1..99, skipping only NIL flags.
    if (vocabulary_) {
        for (unsigned i=601;i<vocabulary_->row_count();++i)
            if (vocabulary_->HasField(i,0)) contacts_.push_back(i);
    }
    SortContacts();
}
int RoomFriendNotebook::ChosenGuest() const {
    if(purpose_!=Purpose::choose_guest || !closing())
        throw std::logic_error("No visitor selection to return");
    return chosen_guest_;
}
void RoomFriendNotebook::SortContacts() {
    const unsigned column=tab_==0 ? 2 : 1;
    std::sort(contacts_.begin(),contacts_.end(),[&](unsigned a,unsigned b) {
        if (tab_>=2) return tab_==2 ? a<b : a>b;
        const auto x=vocabulary_->FieldText(a,column), y=vocabulary_->FieldText(b,column);
        return x==y ? a<b : x<y;
    });
    selected_=0;
}

void RoomFriendNotebook::OpenActions(unsigned cursor) {
    // 2B028 omits Delete when the friend has the protected flag in column 11.
    action_count_=(vocabulary_->FieldInt(contacts_.at(selected_),11)&4) ? 2u : 3u;
    action_=cursor;
    frame_=0;
    phase_=Phase::action_open;
    effects_.push_back(10);
}
void RoomFriendNotebook::FinishDeletion() {
    if (!deletion_pending()) return;
    // 2B57C invalidates the sort after the owner's event has cleared the card.
    const unsigned cursor=selected_;
    ReadContacts();
    selected_=count() ? std::min(cursor,count()-1) : 0;
    phase_=Phase::list;
}

std::vector<unsigned> RoomFriendNotebook::TakeEffects() {
    return std::exchange(effects_,{});
}
void RoomFriendNotebook::Step(std::uint32_t buttons,bool fade_complete,recovered::RngNativeOwner* rng) {
    const auto edges=buttons & ~previous_;
    previous_=buttons;
    constexpr auto dirs=DirectionRepeats::masks;
    const auto move=directions_.Tick(buttons);
    if (phase_==Phase::opening) {
        if (fade_complete) phase_=Phase::list;
        return;
    }
    if (closing() || deletion_pending()) return;
    if (detail()) {
        if (edges&0x4000) { phase_=Phase::list; effects_.push_back(5); }
        return;
    }
    if (phase_==Phase::confirm_delete) {
        question_.Step(buttons);
        for (unsigned cue:{4u,6u,10u,11u})
            if (question_.se_mask()&(1u<<cue)) effects_.push_back(cue);
        if (question_.result()) {
            // 2B484 waits for TRC to retire. Declining reopens SELECT on row two.
            if (*question_.result()!=1) OpenActions(1);
            else phase_=vocabulary_->HasField(contacts_.at(selected_),0) ?
                Phase::delete_contact : Phase::list;
        }
        return;
    }
    if (phase_==Phase::action_open || phase_==Phase::action_close) {
        if (++frame_<10) return;
        if (phase_==Phase::action_open) phase_=Phase::actions;
        else if (!action_) {
            own_card_=false;
            phase_=Phase::detail;
        } else if (action_==1 && action_count_==3 &&
                   !(vocabulary_->FieldInt(contacts_.at(selected_),11)&4)) {
            // 2B388 checks protection again before opening the question.
            question_.Open(buttons);
            phase_=Phase::confirm_delete;
        } else phase_=Phase::list;
        return;
    }
    if (actions_ready()) {
        if (move[0]) {
            if (action_+1<action_count_ || (edges&dirs[0])) {
                action_=(action_+1)%action_count_;
                effects_.push_back(6);
            }
        } else if (move[1] && (action_ || (edges&dirs[1]))) {
            action_=(action_+action_count_-1)%action_count_;
            effects_.push_back(6);
        }
        // 2B068 passes zero to FFFC. The final row is the cancel action.
        if (edges&0x2000) {
            effects_.push_back(4);
            effects_.push_back(11);
            frame_=0;
            phase_=Phase::action_close;
        }
        return;
    }
    // BOOT 2AD44..2AF74 checks rows before tabs. A held key stops at
    // either end and only a fresh press wraps the selection.
    if (move[0] || move[1]) {
        if (contacts_.empty()) return;
        const unsigned n=count();
        if (move[0]) {
            if (selected_+1==n && !(edges&dirs[0])) return;
            selected_=(selected_+1)%n;
        } else {
            if (!selected_ && !(edges&dirs[1])) return;
            selected_=(selected_+n-1)%n;
        }
        effects_.push_back(6);
    } else if (move[2] || move[3]) {
        const unsigned old=tab_;
        if (move[2] && (tab_<3 || (edges&dirs[2]))) tab_=(tab_+1)%4;
        else if (!move[2] && (tab_ || (edges&dirs[3]))) tab_=(tab_+3)%4;
        if (old!=tab_) {
            SortContacts();
            effects_.push_back(6);
        }
    } else if (!contacts_.empty() && (edges&0x2000)) {
        if (purpose_==Purpose::choose_guest) {
            chosen_guest_=selected_row();
            effects_={4,12};
            phase_=Phase::closing;
            return;
        }
        effects_.push_back(4); // 2AFBC precedes SELECT's open cue.
        OpenActions(0);
    } else if (purpose_==Purpose::browse && (edges&0x1000)) {
        own_card_=true;
        // 2B238 populates the self fields; 2B240 selects one of three seals.
        if (!rng) throw std::runtime_error("Missing room RNG for friend notebook seal");
        stamp_=1+rng->NextC3234()%3;
        phase_=Phase::detail;
        effects_.push_back(4);
    } else if (edges&0x4000) {
        effects_={5,12};
        phase_=Phase::closing;
    }
}
bool RoomFriendNotebook::Draw(const AcceptedProfile& profile,std::string_view saying,
                              const recovered::PackageView& font,std::vector<std::uint8_t>& vram,
                              std::size_t offset) const {
    std::vector<Cb2aClip> pose;
    for (unsigned i=0;i<10;++i) pose.push_back({i,0});
    if (!detail()) {
        pose.insert(pose.end(),{{0,1,true},{1,int(tab_+1),true},{5,1,true}});
        if (!scene_.Draw(0,pose,vram,offset)) return false;
        constexpr unsigned page=8;
        const unsigned start=(selected_/page)*page;
        for (unsigned i=start;i<std::min(start+page,count());++i) {
            const auto name=vocabulary_->FieldText(contacts_.at(i),1);
            const auto color=i==selected_ ? std::array<unsigned,3>{78,45,156} : std::array<unsigned,3>{85,47,13};
            DrawUiText(name,112,69+int(20*(i-start)),font,vram,offset,color,1.f,{112,64,415,242});
        }
        // 2B058 and 2B3E0 position SELECT and TRC relative to the screen center.
        if (actions_visible()) {
            const auto label=[&](unsigned row) -> std::string_view {
                return labels_[row+1==action_count_ ? 2 : row];
            };
            const unsigned clip=phase_==Phase::action_close ? 14 : 13;
            return DrawItemActions(select_,clip,frame_,action_count_,action_,80.f,label,font,vram,offset);
        }
        if (delete_visible())
            return DrawItemQuestion(prompt_,labels_[3],128.f,24.f,question_.progress(),question_.cursor(),
                                    font,vram,offset);
        return true;
    }
    constexpr int actor_stamp[]{5,4,1,2,3}; // D84F4 -> 1466C
    if (profile.actor>=5) return false;
    const int seal=own_card_ ? 3*(actor_stamp[profile.actor]-1)+int(stamp_) : 0;
    pose.insert(pose.end(),{{6,1,true},{7,1,true},{8,seal,true},{9,1,true}});
    KscSaveValue card;
    if (!own_card_) card=vocabulary_->FriendCard(contacts_.at(selected_));
    const auto field=[&](unsigned i) -> std::string_view { return card.children.at(i).text; };
    const auto numeric=[&](unsigned i) { return card.children.at(i).word & 0x0fffffffu; };
    const unsigned date=own_card_ ? profile.packed_birthday : numeric(23);
    const int month=Bcd((date>>8)&255), day=Bcd(date&255);
    const std::string birthday=date==UINT32_MAX ? std::string{} :
        ProfileDateText({1900+Bcd(date>>16),month,day,-1});
    // 144C0/144E8 read the CP932 names from the BOOT profile tables.
    constexpr std::string_view genders[]{"\x81\x48","\x92\x6a","\x8f\x97"};
    constexpr std::string_view blood[]{"\x82\x60\x8c\x5e","\x82\x61\x8c\x5e","AB\x8c\x5e","\x82\x6e\x8c\x5e","\x81\x48"};
    const unsigned gender=own_card_ ? unsigned(profile.gender) : numeric(9)&3;
    const unsigned blood_group=own_card_ ? unsigned(profile.blood) : numeric(24);
    const std::array<std::string_view,8> fields{
        own_card_ ? profile.player.text() : field(1), own_card_ ? profile.nickname.text() : field(21),
        gender<3 ? genders[gender] : std::string_view{},
        blood_group<5 ? blood[blood_group] : std::string_view{},birthday,
        ProfileZodiacText(ProfileZodiac(month,day)),
        own_card_ ? profile.phone.text() : field(25), own_card_ ? saying : field(26)};
    const auto draw_field=[&](unsigned node,int x,int y){
        if (node<211 || node>218) return;
        const auto text=fields[node-211];
        if (node==211 || node==212 || node==218) x=int(x-MeasureUiText(text,font)*.5f); // 93E9C..93EB4 centers before the vertex is truncated
        DrawUiText(text,x,y,font,vram,offset,{85,47,13});
    };
    return scene_.Draw(6,pose,vram,offset,{},draw_field);
}
}
