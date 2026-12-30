#include "room_notebook_extra.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include "profile_date.h"
#include "room_item_actions_renderer.h"
#include "room_vocabulary.h"
#include "recovered/calendar_native.h"
#include "recovered/rng_native.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr Cb2aMedia note{"NOTE.CB2A",23129,"bb08a19dc8f597f2fdc2421ba8697b2622a7201923fd6111e16b5c0680461958",
    "note-textures.bin",477800,"2d84b736adc9cc93f2ad45007e396f14e6dd336d75612cbfb708407f9ad90d3c"};
int Bcd(unsigned n) { return int((n&15)+10*((n>>4)&15)+100*((n>>8)&15)); }

FriendCardAnswers FormatAnswers(unsigned date,unsigned group,bool guest) {
    // 144E8 has a separate unknown label at index four.
    constexpr std::string_view blood[]{"\x82\x60\x8c\x5e","\x82\x61\x8c\x5e","AB\x8c\x5e","\x82\x6e\x8c\x5e","\x81\x48"};
    FriendCardAnswers result{};
    if(group<5) result.blood=blood[group];
    if(date==UINT32_MAX) return result;
    const int month=Bcd((date>>8)&255), day=Bcd(date&255);
    // NEKO EDD3+72 supplies 1999 for a month/day reply. 1CE0 skips
    // the subtraction of 1900, leaving the three BCD year digits 999.
    const int year=guest && (date>>16)==0x999 ? -1 : 1900+Bcd(date>>16);
    result.birthday=ProfileDateText({year,month,day,-1});
    result.zodiac=ProfileZodiacText(ProfileZodiac(month,day));
    return result;
}

// BOOT 2CFA8 and 2D120 exchange equal keys while partitioning around
// the middle key. The order of ties matters because the selected row is
// used directly for invitation, card details, and removal.
template<class Key,class Before>
void SortCards(std::vector<unsigned>& rows,int lo,int hi,Key key,Before before) {
    if (lo>=hi) return;
    const auto pivot=key(rows[(lo+hi)/2]);
    int first=lo,last=hi;
    for (;;) {
        while (before(key(rows[first]),pivot)) ++first;
        while (before(pivot,key(rows[last]))) --last;
        if (first>=last) break;
        std::swap(rows[first++],rows[last--]);
    }
    SortCards(rows,lo,first-1,key,before);
    SortCards(rows,last+1,hi,key,before);
}
}
FriendCardAnswers FormatFriendCardAnswers(std::uint32_t birthday_word,std::uint32_t blood_word) {
    // On Windows a withheld answer stays blank. Tagged zero is blood type A.
    const auto value=[](std::uint32_t word) { return word ? word&0x0fffffffu : UINT32_MAX; };
    return FormatAnswers(value(birthday_word),value(blood_word),true);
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
    // Each tab starts from the original slot order. The species tab
    // first sorts by player name, then by companion type.
    const int last=int(count())-1;
    const auto text=[&](unsigned row) -> std::string_view {
        const unsigned field=tab_==2 ? 21 : 1;
        // 75778 uses the same fallback for a local guest without a nickname.
        return vocabulary_->HasField(row,field) ? vocabulary_->FieldText(row,field) : "\x83s\x81[";
    };
    const auto number=[&](unsigned row) {
        const unsigned field=tab_==1 ? 22 : 5;
        return vocabulary_->HasField(row,field) ? vocabulary_->FieldInt(row,field) : -1;
    };
    if (tab_!=3) SortCards(contacts_,0,last,text,std::less<>{});
    if (tab_==1) SortCards(contacts_,0,last,number,std::less<>{});
    if (tab_==3) SortCards(contacts_,0,last,number,std::greater<>{});
    selected_=0;
    scroll_=target_scroll_=0;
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
    const float scroll=scroll_,target=target_scroll_;
    ReadContacts();
    selected_=count() ? std::min(cursor,count()-1) : 0;
    scroll_=scroll;
    target_scroll_=cursor<count() ? target : count()>=6 ? float(22*(count()-6)) : 0.f;
    phase_=Phase::list;
}

std::vector<unsigned> RoomFriendNotebook::TakeEffects() {
    return std::exchange(effects_,{});
}
void RoomFriendNotebook::Step(std::uint32_t buttons,bool fade_complete,recovered::RngNativeOwner* rng) {
    HandleInput(buttons,fade_complete,rng);
    // 2A9E8 advances the paper even when a held key reaches the last row.
    scroll_+=(target_scroll_-scroll_)*.125f;
}

void RoomFriendNotebook::HandleInput(std::uint32_t buttons,bool fade_complete,recovered::RngNativeOwner* rng) {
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
            // The action list has already sampled the final closing frame.
            const auto& held=directions_.samples();
            question_.Open(buttons,true,{held[2],held[3]});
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
        const float row=float(selected_*22);
        target_scroll_=std::clamp(target_scroll_,std::max(0.f,row+22.f-132.f),row);
        effects_.push_back(6);
    } else if (move[2] || move[3]) {
        const unsigned old=tab_;
        if (move[2] && (tab_<3 || (edges&dirs[2]))) tab_=(tab_+1)%4;
        else if (!move[2] && (tab_ || (edges&dirs[3]))) tab_=(tab_+3)%4;
        if (old!=tab_) {
            ReadContacts();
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
    constexpr int actor_stamp[]{5,4,1,2,3}; // D84F4 -> 1466C
    if (!detail()) {
        // 2B5E8..2B898 clips the selection and moving rows below the tab strip.
        pose.insert(pose.end(),{{0,1,true},{1,int(tab_+1),true},{5,purpose_==Purpose::choose_guest?2:1,true}});
        Cb2aPlacement anchor{};
        if (!scene_.Draw(0,pose,vram,offset,{},[&](unsigned node,int x,int y) {
            if (node==76) anchor={float(x-240),float(y-136)};
        },{{78,0}})) return false;
        if (count()) {
            const int top=std::clamp(int(anchor.y)+136,0,272);
            const int bottom=std::min(272,top+160);
            std::vector<std::uint8_t> rows(vram.begin()+offset,vram.begin()+offset+4*(512*271+480));
            // Preserve the paper timer, but keep the actionable contact
            // in the six complete rows above the footer, including on wrap.
            const float selected_top=float(selected_*22);
            const float scroll=std::clamp(scroll_,selected_top-5.f*22.f,selected_top);
            const Cb2aPlacement cursor{anchor.x,anchor.y+selected_top-scroll};
            if (!scene_.Draw(2,pose,rows,0,cursor)) return false;
            const unsigned first=unsigned(scroll/22.f);
            for (unsigned i=first;i<count();++i) {
                const float y_offset=float(i*22)-scroll;
                if (y_offset>154.f) break;
                // 2C664 fetches fields 1, 21, 22 and 5 from the same sorted card.
                const unsigned row=contacts_[i];
                const bool dated=vocabulary_->HasField(row,5);
                const auto date=dated ? recovered::CalendarBcdDate68FE0(
                    int(unsigned(vocabulary_->FieldInt(row,5))&0x0fffffffu)) : 0u;
                const std::array<unsigned,3> ink=i==selected_ ? std::array<unsigned,3>{253,253,253}
                                                              : std::array<unsigned,3>{85,47,13};
                Cb2aPlacement badge{};
                const auto field=[&](unsigned node,int x,int y) {
                    if (node==93) badge={float(x-240),float(y-136)};
                    if (node==92 || node==94)
                        DrawUiText(vocabulary_->FieldText(row,node==92?1:21),x,y,font,rows,0,ink,
                                   1.f,{0,0,480,272},0.f);
                    if ((node==95 || node==96) && dated) {
                        const int value=Bcd((node==95 ? date>>8 : date)&255);
                        char text[16]{};
                        std::snprintf(text,sizeof(text),"%2d%s",value,node==95 ? "\x8c\x8e" : "\x93\xfa");
                        const int left=x-int(MeasureUiText(text,font,1.f,0.f));
                        DrawUiText(text,left,y,font,rows,0,ink,1.f,{0,0,480,272},0.f);
                    }
                };
                if (!scene_.Draw(3,pose,rows,0,{0,y_offset},field)) return false;
                const int actor=vocabulary_->HasField(row,22) ? vocabulary_->FieldInt(row,22) : -1;
                if (actor!=-1) {
                    pose.push_back({4,unsigned(actor)<5 ? actor_stamp[actor] : actor==8 ? 6 : 7,true});
                    if (!scene_.Draw(4,pose,rows,0,badge)) return false;
                    pose.pop_back();
                }
            }
            for (int y=top;y<bottom;++y) std::copy_n(rows.data()+y*2048,1920,vram.data()+offset+y*2048);
        }
        // Node 78 attaches root 5. Composite it once in the foreground so
        // the trailing row cannot paint over the current mode's button hints.
        if (!scene_.Draw(5,pose,vram,offset)) return false;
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

    if (profile.actor>=5) return false;
    const int seal=own_card_ ? 3*(actor_stamp[profile.actor]-1)+int(stamp_) : 0;
    pose.insert(pose.end(),{{6,1,true},{7,1,true},{8,seal,true},{9,1,true}});
    KscSaveValue card;
    if (!own_card_) card=vocabulary_->FriendCard(contacts_.at(selected_));
    const auto field=[&](unsigned i) -> std::string_view { return card.children.at(i).text; };
    const auto numeric=[&](unsigned i) { return card.children.at(i).word & 0x0fffffffu; };
    const auto answers=own_card_ ? FormatAnswers(profile.packed_birthday,unsigned(profile.blood),false) :
        FormatFriendCardAnswers(card.children.at(23).word,card.children.at(24).word);
    // 144C0 reads the CP932 names from the BOOT profile table.
    constexpr std::string_view genders[]{"\x81\x48","\x92\x6a","\x8f\x97"};
    const unsigned gender=own_card_ ? unsigned(profile.gender) : numeric(9)&3;
    const std::array<std::string_view,8> fields{
        own_card_ ? profile.player.text() : field(1), own_card_ ? profile.nickname.text() : field(21),
        gender<3 ? genders[gender] : std::string_view{},
        answers.blood,answers.birthday,answers.zodiac,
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
