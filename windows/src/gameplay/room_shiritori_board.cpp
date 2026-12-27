#include "room_shiritori_board.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace dokodemo::gameplay {
namespace {
constexpr Cb2aMedia board_media{
    "SHIRITORI.CB2A",15831,"347914b6773d4697aa7bc4d47d5ebc153e429e094b2948d5f03cef0aaf458c76",
    "shiritori-textures.bin",147584,"14850f5c945ca16a8deae9419ded3223442a5a42013968ff227f099477427afb"};
constexpr unsigned repeats=8;
constexpr float step=90.f, ring=step*repeats;

// 45AD4 and 45B40 both ease by one eighth and snap after rounding.
bool Approach(float& value,float target) {
    value+=(target-value)*.125f;
    if (int(double(value)+.5)!=int(target)) return false;
    value=target;
    return true;
}
}

ShiritoriBoard::ShiritoriBoard(const std::filesystem::path& directory,const AcceptedProfile& profile,unsigned local)
    : actor_(profile.actor),local_(local),player_(profile.player.text()),nickname_(profile.nickname.text()) {
    if (local_>=2 || actor_>=5) throw std::invalid_argument("Invalid Shiritori participant");
    std::string error;
    if (!scene_.Load(directory,board_media,error)) throw std::runtime_error(error);
    std::ifstream in(directory/"shiritori-seats.bin",std::ios::binary|std::ios::ate);
    if (!in || in.tellg()!=std::streamoff(seats_.size()) ||
        !in.seekg(0).read(reinterpret_cast<char*>(seats_.data()),seats_.size()) ||
        core::sha256_hex(seats_.data(),seats_.size())!="f66bd5596a0529f8b87f3042f2fa9100312ba993c9bb32ab8020583a054afd99")
        throw std::runtime_error("Incorrect Shiritori seat tables");
}

void ShiritoriBoard::Observe(const RoomShiritori& match) {
    // GAME58 changes the counter after GAME70 fills the speaker's slot.
    // GAME77 moves the arrow immediately and starts a separate scroll.
    count_=match.displayed_count();
    if (!out_ && selected_!=match.selected_seat()) {
        selected_=match.selected_seat();
        preserve_word_=word_turns_[selected_]>count_;
        target_+=step;
    }
    if (turns_!=match.turns()) {
        turns_=match.turns();
        const unsigned seat=match.last_word_local() ? local_ : 1-local_;
        words_[seat]=last_=match.last_word().text;
        word_turns_[seat]=turns_;
        if (seat==selected_) preserve_word_=true;
    }
    if (!out_ && match.eliminated_seat()) {
        // 46508 removes this panel. Both 46660 calls restart the same
        // smoke control, so there is only one visual transition.
        out_=match.eliminated_seat();
        smoke_=1;
    }
}

void ShiritoriBoard::Advance(std::vector<RoomSound>& effects) {
    arrow_=(arrow_+1)%30;
    if (out_) {
        if (remaining_==1) return;
        // 96784 holds clip 3 at its final frame. 45C18 switches to the
        // collapse phase, 45AD4 finishes the slide, and 45A70 commits
        // the roster on the following update.
        if (smoke_<15) ++smoke_;
        else if (!collapsing_) collapsing_=true;
        else if (collapse_<step) Approach(collapse_,step);
        else {
            remaining_=1;
            selected_=1-*out_;
            position_=target_=0;
            effects.push_back({actor_,4,5,128,false}); // 45AC4
        }
        return;
    }
    if (position_!=target_ && Approach(position_,target_)) {
        position_=target_=std::fmod(target_,ring);
        // 45BF0/45C14 clears the arriving seat's old word unless the
        // next word has already occupied the slot in this interval.
        if (!preserve_word_) words_[selected_].clear();
    }
}

bool ShiritoriBoard::Draw(ShiritoriState result,bool cancel,const recovered::PackageView& font,
                          std::vector<std::uint8_t>& vram,std::size_t offset) const {
    using Ink=std::array<unsigned,3>;
    constexpr Ink white{253,253,253};
    const auto write=[&](std::string_view text,int x,int y,int width,Ink ink,int align=0,
                         float scale=1.f,float spacing=2.f) {
        const auto size=MeasureUiText(text,font,scale,spacing);
        if (size>width) scale*=width/size;
        const auto length=MeasureUiText(text,font,scale,spacing);
        DrawUiText(text,x-int(length*align*.5f),y,font,vram,offset,ink,scale,{0,0,480,272},spacing);
    };
    const auto ink=[&](unsigned seat) {
        const auto* p=seats_.data()+10+4*seat;
        return Ink{p[0]*255u/128,p[1]*255u/128,p[2]*255u/128};
    };
    // 47538 draws the backdrop. The four counters at nodes 59..62 are
    // BOOT callbacks 469A8, 46ACC, 46BBC and 46CE0.
    const auto labels=reinterpret_cast<const char*>(seats_.data()+18);
    if (!scene_.Draw(10,{{10,1}},vram,offset) ||
        !scene_.Draw(0,{{0,1}},vram,offset,{},[&](unsigned node,int x,int y) {
            if (node==59 || node==61) write({labels+(node==59 ? 0 : 16),6},x,y,65,white);
            if (node==60 || node==62) {
                const auto digits=std::to_string(node==60 ? remaining_ : count_);
                write(digits+std::string(labels+(node==60 ? 10 : 26),2),x,y,49,white,2);
            }
        })) return false;

    // GAME79 writes the local slot once. 46794 highlights it independently
    // of the current participant arrow at 4689C.
    const float dx=std::sin(float(arrow_)*3.14159265f/30.f)*6.f-3.f;
    if (!scene_.Draw(3,{{3,int(smoke_)}},vram,offset) ||
        !scene_.Draw(4,{{4,1}},vram,offset) ||
        !scene_.Draw(5,{{5,int(local_+1)}},vram,offset) ||
        !scene_.Draw(6,{{6,int(selected_+1)}},vram,offset,{dx,0})) return false;

    // 46DF0 indexes a repeating strip modulo the active roster. At rest
    // the same neighboring player can appear above and below the center.
    float top=step-position_;
    while (top<=-step) top+=ring;
    for (unsigned i=0;i<repeats;++i,top+=step) {
        if (top>=4*step) top-=ring;
        const unsigned seat=remaining_==1 ? selected_ : i%2;
        if (out_==seat) continue; // 470D4 excludes the eliminated panel
        float y=top;
        if (collapsing_ && remaining_==2) {
            if (y<-step || y>3*step) y=3*step;
            if (y>=step) y-=collapse_;
        }
        if (y<=-step || y>=3*step) continue;
        // 8C432 submits player and Pokepi names. 4622C reverses the two
        // buffers, so 455E8/45614 bind nickname to 96 and player to 95.
        // The native word channel conveys neither the remote name nor
        // actor. Use the unknown seal (146C0) and a role label.
        const bool mine=seat==local_;
        const int seal=mine ? seats_[2*actor_] : 7;
        const auto color=ink(seat);
        if (!scene_.Draw(2,{{2,int(seat+1)},{1,seal},{7,int(seat+1)},{9,2}},vram,offset,{0,y},
                [&](unsigned node,int x,int line) {
                    if (node==95) write(mine ? std::string_view(player_) : "Peer",x,line,86,color,1);
                    if (node==96 && mine) write(nickname_,x,line,86,color,1);
                    if (node==97 && y<=step && !(y==step && collapsing_)) {
                        const auto& text=words_[seat];
                        const bool tight=MeasureUiText(text,font,.9375f,-3.f)>=118.f;
                        write(text,x-int(tight),line,118,color,0,.9375f,tight ? 0.f : 2.f);
                    }
                })) return false;
    }
    if (out_ && !scene_.Draw(8,{{8,int(*out_+1)}},vram,offset)) return false;

    // Keep the native room's message and cancellation hint in the free
    // center area. Results use the existing meeting lifetime.
    const auto line=result==ShiritoriState::won ? "Your Pokepi won" :
                    result==ShiritoriState::lost ? "Your Pokepi lost" :
                    result==ShiritoriState::draw ? "Draw" :
                    out_ ? "Waiting for acknowledgement" :
                    local_==selected_ ? "Your Pokepi's turn" : "Peer's turn";
    write(line,316,91,246,ink(selected_),1);
    write(last_,316,119,246,ink(selected_),1);
    if (cancel) write("Esc: return to room",316,162,246,ink(local_),1);
    return true;
}

} // namespace dokodemo::gameplay
