#include "room_notebook_diary.h"
#include "profile_date.h"
#include "room_messages.h"
#include "recovered/rng_native.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr Cb2aMedia media{"ENIKKI.CB2A",11031,"448dd1de77376ed9707910b9124239b0aca2545ebf40c44296e3081c34f4eabd",
    "diary-textures.bin",141848,"59aea41db661cfe9f7bf752a3cf8eb74070495cb7a8d6cb95d119b03abfad1c3"};
constexpr std::array<unsigned,3> ink{85,47,13};
constexpr unsigned diary_base=0x114, bank_size=0x1834, row_size=0xdc, text_size=200;
constexpr std::array<unsigned,5> picture_counts{135,136,136,138,135}; // BOOT data+62D8
static_assert(diary_base+11*bank_size==RetailSaveProfile::kSize);

std::uint32_t ReadWord(const std::uint8_t* src) noexcept {
    return src[0] | (std::uint32_t(src[1])<<8) | (std::uint32_t(src[2])<<16) | (std::uint32_t(src[3])<<24);
}

void WriteWord(std::uint8_t* dst,std::uint32_t value) noexcept {
    for(unsigned i=0;i<4;++i) dst[i]=static_cast<std::uint8_t>(value>>(8*i));
}

bool ValidDate(const std::array<unsigned,3>& date) {
    return date[0]<=9999 && date[1]>=1 && date[1]<=12 &&
           date[2]>=1 && date[2]<=unsigned(ProfileMonthDays(int(date[0]),int(date[1])));
}

bool ValidText(std::string_view text) {
    return !text.empty() && text.size()<text_size && text.find('\0')==text.npos;
}
}
bool RoomNotebookDiary::Load(const std::filesystem::path& dir,std::string& error,unsigned actor) {
    constexpr std::array records{"first-diary.bin", "robo-first-diary.bin", "usagi-first-diary.bin",
                                 "inu-first-diary.bin", "kaeru-first-diary.bin"};
    constexpr std::array<std::string_view,5> markers{"$_YOU","$_ME","","$_ME","$_YOU"};
    if(actor>=records.size()) { error="Invalid diary actor"; return false; }
    if(!scene_.Load(dir,media,error)) return false;
    std::ifstream in(dir/records[actor],std::ios::binary|std::ios::ate);
    const auto size=in.tellg();
    constexpr unsigned photo_size=192*144*4;
    if(!in || size<=std::streamoff(10+photo_size) || size>std::streamoff(10+photo_size+1024)) {
        error="Invalid first-day diary size"; return false;
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(size));
    if(!in.seekg(0).read(reinterpret_cast<char*>(raw.data()),raw.size()) ||
       (actor==0 && core::sha256_hex(raw.data(),raw.size())!="aedc44e7bbf92b10002379f7a00426c054acedf5affd48196de08d9f437085b3")) {
        error="Invalid first-day diary record or photograph"; return false;
    }
    const unsigned length=raw[0]+256u*raw[1];
    if(raw.size()!=10+length+photo_size || raw[2]!=1 || raw[3]!=0) {
        error="Invalid first-day diary extent or layout"; return false;
    }
    descriptor_id_=raw[4] | (unsigned(raw[5])<<8);
    descriptor_kind_=raw[6] | (unsigned(raw[7])<<8) | (unsigned(raw[8])<<16) | (unsigned(raw[9])<<24);
    if(descriptor_id_!=12 || descriptor_kind_!=0x600000) {
        error="Invalid first-day diary descriptor"; return false;
    }
    template_.assign(reinterpret_cast<const char*>(raw.data()+10),length);
    marker_=markers[actor];
    if(!marker_.empty() && template_.find(marker_)==template_.npos) {
        error="Missing diary name marker"; return false;
    }
    photo_.assign(raw.begin()+10+length,raw.end());
    actor_=actor;
    return true;
}

void RoomNotebookDiary::Restore(const RetailSaveProfile& profile) {
    static_assert(row_count*row_size==0x1810);
    const unsigned actor=profile.ReadProfile().actor;
    if(actor>=picture_counts.size()) throw std::invalid_argument("Invalid diary actor");
    // 39758 reads the current bank. Hidden rows after a gap must survive as well.
    std::array<RoomMemoryPage,row_count> restored{};
    const auto* bank=profile.bytes().data()+diary_base;
    for(unsigned i=0;i<row_count;++i) {
        const auto* row=bank+i*row_size;
        const auto photo=ReadWord(row+4);
        if(photo==UINT32_MAX) continue;
        auto& entry=restored[i];
        entry.date={ReadWord(row+0xd0),ReadWord(row+0xd4),ReadWord(row+0xd8)};
        const auto* end=std::find(row+8,row+8+text_size,0);
        if(row[0]>1 || photo>=picture_counts[actor] || !ValidDate(entry.date) ||
           end==row+8 || end==row+8+text_size)
            throw std::invalid_argument("Invalid saved diary row");
        entry.photo=int(photo);
        entry.text.assign(reinterpret_cast<const char*>(row+8),std::size_t(end-(row+8)));
        entry.revealed=row[0]!=0;
    }
    actor_=actor;
    rows_=std::move(restored);
    visible_rows_={};
    pages_=1;
    selection_=current_=0;
    phase_=Phase::closed;
    effects_.clear();
}

bool RoomNotebookDiary::SaveRows(std::uint8_t* bank,std::size_t length) const noexcept {
    if(!bank || length!=bank_size) return false;
    for(unsigned i=0;i<row_count;++i) {
        auto* row=bank+i*row_size;
        const auto& entry=rows_[i];
        if(entry.photo<0) continue;
        // Keep padding, stale string tails and owner fields byte-for-byte on a reveal.
        // Archiving the bank may already have revealed this same entry.
        const auto size=entry.text.size();
        if(ReadWord(row+4)==unsigned(entry.photo) && ReadWord(row+0xd0)==entry.date[0] &&
           ReadWord(row+0xd4)==entry.date[1] && ReadWord(row+0xd8)==entry.date[2] &&
           row[8+size]==0 && !std::memcmp(row+8,entry.text.data(),size)) {
            if(entry.revealed) row[0]=1;
            continue;
        }
        row[0]=entry.revealed?1:0;
        WriteWord(row+4,unsigned(entry.photo));
        std::memset(row+8,0,text_size);
        std::memcpy(row+8,entry.text.data(),size);
        for(unsigned j=0;j<3;++j) WriteWord(row+0xd0+4*j,entry.date[j]);
    }
    return true;
}

unsigned RoomNotebookDiary::FindToday(const std::array<unsigned,3>& date) const {
    unsigned row=0;
    while(row<row_count && rows_[row].photo>=0 && rows_[row].date!=date) ++row;
    return row;
}

bool RoomNotebookDiary::RecordToday(unsigned descriptor,std::string_view text,unsigned year,unsigned month,unsigned day) {
    const std::array<unsigned,3> date{year,month,day};
    if(descriptor>=picture_counts[actor_] || !ValidText(text) || !ValidDate(date)) return false;
    // A19F ends every accepted descriptor with GAME71(nil). 1CF30 -> 3A074
    // replaces only the first matching or free row, and never a revealed page.
    const unsigned row=FindToday(date);
    if(row==row_count || rows_[row].revealed) return false;
    rows_[row]={int(descriptor),std::string(text),date,false};
    return true;
}

bool RoomNotebookDiary::RecordFirstDay(RoomMessages& staging,recovered::RngNativeOwner& rng,std::string_view player,unsigned year,unsigned month,unsigned day) {
    if(template_.empty() || staging.DescriptorUsed(descriptor_id_)) return false;
    // A366 found the sole first-day match. Builtin17 at A391 still draws for index modulo one.
    rng.NextC3234();
    auto text=template_;
    if (!marker_.empty()) {
        for(std::size_t at=0; (at=text.find(marker_,at))!=std::string::npos; at+=player.size())
            text.replace(at,marker_.size(),player);
    }
    // A202/A19F updates the script row before GAME71 copies the dated page.
    if(!staging.RecordDiary(descriptor_id_,text,descriptor_kind_)) return false;
    if(has_entry()) return false; // The dated bank already owns its first-day page.
    return RecordToday(descriptor_id_,text,year,month,day);
}

void RoomNotebookDiary::RestoreFirstDay(std::string text,const std::array<unsigned,3>& saved_date,bool revealed) {
    if(!ValidText(text) || !ValidDate(saved_date)) throw std::invalid_argument("Invalid first-day diary entry");
    rows_[0]={12,std::move(text),saved_date,revealed};
}
void RoomNotebookDiary::Open(std::uint32_t buttons,unsigned year,unsigned month,unsigned day,unsigned hour,bool restricted) {
    if(visible()) return;
    // 39824 reveals every row passed during the search, even on a clock rollback.
    // A full bank opens on row 27. A blank selection never creates a record.
    const unsigned stop=FindToday({year,month,day});
    for(unsigned i=0;i<stop;++i) rows_[i].revealed=true;
    const unsigned selected=std::min(stop,row_count-1);
    if((restricted || hour>=19) && rows_[selected].photo>=0) rows_[selected].revealed=true;
    // 39798 stores visible physical rows and the selection's index in that list.
    pages_=0;
    for(unsigned i=0;i<row_count;++i) {
        if(i==selected) current_=selection_=pages_;
        else if(!rows_[i].revealed) continue;
        visible_rows_[pages_++]=i;
    }
    direction_ticks_={unsigned((buttons&0x20)!=0),unsigned((buttons&0x80)!=0)};
    previous_=buttons; phase_=Phase::opening; effects_.push_back(12);
}
void RoomNotebookDiary::Step(std::uint32_t buttons,bool fade_complete) {
    const unsigned edges=buttons&~previous_;
    previous_=buttons;
    int direction=0;
    for(unsigned i=0;i<direction_ticks_.size();++i) {
        const unsigned mask=i?0x80:0x20;
        unsigned& ticks=direction_ticks_[i];
        if(!(buttons&mask)) { ticks=0; continue; }
        // 390B0/39184 consult 94F90(held,10,2) before checking Back.
        if(!direction && (!ticks || (ticks>=10 && ticks%2==0))) direction=i?-1:1;
        ticks=ticks>=12?11:ticks+1;
    }
    if(phase_==Phase::opening && fade_complete) phase_=Phase::reading;
    else if(phase_==Phase::closing && fade_complete) phase_=Phase::closed;
    else if(ready() && direction) {
        const int next=int(selection_)+direction;
        if(next>=0 && unsigned(next)<pages_) {
            selection_=unsigned(next);
            phase_=Phase::turning;
            effects_.push_back(6); effects_.push_back(12);
        }
    }
    else if(ready() && (edges&0x4000)) {
        effects_.push_back(5); effects_.push_back(12); phase_=Phase::closing;
    }
}
void RoomNotebookDiary::FinishPageTurn(std::uint32_t buttons) {
    if(!turning_page()) return;
    // 38EF4..38F04 copies selection160 to current164 only under the cover.
    current_=selection_;
    previous_=buttons;
    phase_=Phase::opening;
    effects_.push_back(12);
}
std::vector<unsigned> RoomNotebookDiary::TakeEffects() {
    std::vector<unsigned> cues;
    cues.swap(effects_);
    return cues;
}
bool RoomNotebookDiary::Draw(const recovered::PackageView& font,std::vector<std::uint8_t>& ram,std::size_t offset) const {
    // The standalone first-day bundle contains only one landscape photograph.
    // The shared renderer uses scene() and page() for the complete picture table.
    const auto& record=page();
    if(page_has_content() && (record.photo!=int(descriptor_id_) || photo_.empty())) return false;
    const int navigation=pages_==1?1:current_==0?2:current_+1==pages_?4:3;
    const std::vector<Cb2aClip> pose{{0,1},{1,1},{2,1},{3,navigation}};
    const auto draw_record=[&](unsigned node,int x,int y) {
        if(!page_has_content()) return;
        if(node==78) { // 38790 -> 396A0
            for(int row=0;row<144;++row) {
                const int yy=y+row, left=std::max(0,-x),right=std::min(192,480-x);
                if(yy<0 || yy>=272 || left>=right) continue;
                std::copy_n(photo_.data()+4*(row*192+left),4*(right-left),
                            ram.data()+offset+4*(yy*512+x+left));
            }
        } else if(node==92) {
            char date[32]{};
            std::snprintf(date,sizeof(date),"%2u\x8c\x8e%2u\x93\xfa",record.date[1],record.date[2]);
            DrawUiText(date,x-int(MeasureUiText(date,font)),y,font,ram,offset,ink);
        } else if(node==93) {
            std::string_view rest=record.text;
            // The landscape page uses the 170px text column of 399CC..39A40.
            while(!rest.empty()) {
                std::size_t end=0;
                while(end<rest.size() && rest[end]!='\n') {
                    const auto next=std::min(rest.size(),end+(static_cast<unsigned char>(rest[end])<128?1u:2u));
                    if(end && MeasureUiText(rest.substr(0,next),font,1.f,1.f)>170.f) break;
                    end=next;
                }
                DrawUiText(rest.substr(0,end),x-5,y,font,ram,offset,ink,1.f,{0,0,480,272},1.f); // 394E8..39518: 1px horizontal spacing
                rest.remove_prefix(end); if(!rest.empty() && rest.front()=='\n') rest.remove_prefix(1);
                y+=18;
            }
        }
    };
    // 399E4 assigns a covered page's writing lines (root 2, referenced by
    // node 65) to a pass behind the opaque paper. The footer still draws.
    std::vector<Cb2aNode> overrides;
    if(!page_has_content()) overrides.push_back({65,0});
    return scene_.Draw(0,pose,ram,offset,{},draw_record,overrides) &&
           (!page_has_content() || scene_.Draw(1,pose,ram,offset,{},draw_record));
}
}
