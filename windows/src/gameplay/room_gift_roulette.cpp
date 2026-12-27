#include "room_gift_roulette.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include "recovered/game_primitives.h"
#include "recovered/package_storage_native.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {
namespace {
constexpr float pi=3.14159265358979323846f;
constexpr Cb2aMedia present_media{
    "PRESENT.CB2A",14241,"952bbcd9d9e8561a41e400a91047b0a643f798e5c3930230e8cc9282e120ab90",
    "present-textures.bin",2211216,"c52c0d0e41badf63546eb54309967caac6d186aafd093c9dae4a3401955799c2"
};
using Bytes=std::vector<std::uint8_t>;
using Ink=std::array<unsigned,3>;

float Travel(int step) {
    // 43860 and 43948 use single precision both for the actual advance
    // and the look-ahead. Only the former drops the fractional part.
    return std::sin(float(step)*pi/180.f)*20.f;
}

void GiftLabel(std::string_view text,int x,int y,const recovered::PackageView& font,
               Bytes& vram,std::size_t offset,Ink ink) {
    // 440C8 -> 14AD0 wraps the gift name at 128 pixels. 4473C then
    // draws it at 15/16 width with no extra space between characters.
    for(unsigned line=0;line<2 && !text.empty();++line) {
        std::size_t end=0;
        unsigned width=0;
        while(end<text.size()) {
            recovered::Glyph glyph;
            if(!recovered::read_glyph(reinterpret_cast<const std::uint8_t*>(text.data()+end),
                                      text.size()-end,glyph) || glyph.index<32 || glyph.index>=8224) break;
            const auto next=width+font.ReadU8(0x3c+glyph.index-32);
            if(next>128) break;
            width=next;
            end+=glyph.consumed;
        }
        if(!end) break;
        DrawUiTextRegion(text.substr(0,end),x,y+18*int(line),font,vram,offset,ink,0.9375f,1.f,{0,0,480,272},0);
        text.remove_prefix(end);
    }
}

// 4484C repeats the player's name once per matching sector. Use the same
// FONT.XFT glyph opacity as the room labels and rotate about the wheel hub.
void SectorNames(const RoomGiftRoulette& wheel,int cx,int cy,const recovered::PackageView& font,
                 Bytes& vram,std::size_t offset,Ink ink) {
    const auto& player=wheel.player();
    const int width=int(MeasureUiText(player,font,1.f,0));
    if(width<=0 || width>480) return;
    Bytes mask(4*512*16);
    DrawUiTextRegion(player,0,0,font,mask,0,{255,255,255},1,1,{0,0,width,16},0);
    const auto sample=[&](int u,int v) {
        return u>=0 && u<width && v>=0 && v<16 ? int(mask[4*(v*512+u)]) : 0;
    };
    for(unsigned index=wheel.local();index<8;index+=2) {
        const auto angle=(float(wheel.degrees())-45.f*index)*pi/180.f;
        const float cs=std::cos(angle),sn=std::sin(angle);
        const float x0=cx-86.f*cs+8.f*sn, y0=cy-86.f*sn-8.f*cs;
        const float dx=width*cs,dy=width*sn,ex=-16.f*sn,ey=16.f*cs;
        const int left=std::max(0,int(x0+std::min(dx,0.f)+std::min(ex,0.f))-1);
        const int top=std::max(0,int(y0+std::min(dy,0.f)+std::min(ey,0.f))-1);
        const int right=std::min(480,int(x0+std::max(dx,0.f)+std::max(ex,0.f))+2);
        const int bottom=std::min(272,int(y0+std::max(dy,0.f)+std::max(ey,0.f))+2);
        for(int y=top;y<bottom;++y) for(int x=left;x<right;++x) {
            const float u=cs*(x+.5f-x0)+sn*(y+.5f-y0)-.5f;
            const float v=cs*(y+.5f-y0)-sn*(x+.5f-x0)-.5f;
            const int a=int(std::floor(u)),b=int(std::floor(v));
            const auto row=[&](int j) {return (1-(u-a))*sample(a,j)+(u-a)*sample(a+1,j);};
            const unsigned alpha=unsigned((1-(v-b))*row(b)+(v-b)*row(b+1)+.5f);
            if(!alpha) continue;
            auto* out=vram.data()+offset+4*(512*y+x);
            for(unsigned k=0;k<3;++k)
                out[k]=std::uint8_t((ink[k]*alpha+out[k]*(255-alpha)+127)/255);
        }
    }
}
} // namespace

RoomGiftRoulette::RoomGiftRoulette(Labels labels,unsigned local,unsigned actor,
                                   std::string player,std::string nickname)
    : labels_(std::move(labels)),local_(local),actor_(actor),
      player_(std::move(player)),nickname_(std::move(nickname)) {
    if(local>1 || actor>=5 || labels_[0].empty() || labels_[1].empty() ||
       std::any_of(labels_.begin()+2,labels_.end(),[](const auto& text){return !text.empty();}))
        throw std::invalid_argument("Invalid two-party gift labels");
}

void RoomGiftRoulette::Start(unsigned target) {
    if(target_!=-1 || target!=1-local_) throw std::logic_error("Unexpected gift result seat");
    // 1CBAC -> 44250(target,3). The target is G9965[2].
    target_=int(target);
    turns_=3;
}

bool RoomGiftRoulette::Advance(std::vector<RoomSound>& sounds) {
    if(target_<0) return false;
    if(complete()) {
        if(celebration_<24) ++celebration_;
        return false;
    }
    ++ticks_;
    // 43820 and 43B04. Braking holds the speed at ten until the
    // current sector belongs to the predicted participant.
    if(!braking_) speed_=std::min(90u,speed_+2);
    else if(speed_>10) --speed_;
    else if(settle_<0 && int(position_/90.f)%2==target_)
        settle_=float(int(position_/90.f)*90);

    if(settle_>=0) {
        position_+=(settle_-position_)*.125f;
        if(int(position_)==int(settle_+.5f)) {
            position_=settle_;
            celebration_=1;
            // 44134 starts clip 5, issues the actor cue and posts event 36.
            sounds.push_back({actor_,4,12,128,false});
        }
    } else {
        const int advance=int(position_+Travel(int(speed_)));
        if(advance>=720 && turns_) --turns_;
        position_=float(advance%720);
        if(!turns_ && !braking_) {
            float stop=position_;
            for(int i=90;i>=0;--i) stop+=Travel(i);
            if(int(stop/90.f)%8%2==target_) braking_=true;
        }
    }

    // 439F4 advances the tick sound on a 40-unit interval, separately
    // from the 90-unit steps used by the scrolling labels.
    const int tick=int(position_/40.f);
    if(tick!=last_tick_) {
        last_tick_=tick;
        sounds.push_back({5,1,4,128,false});
    }
    return complete();
}

bool RoomGiftRouletteRenderer::Load(const std::filesystem::path& directory,std::string& error) {
    std::array<std::uint8_t,89> controls{};
    std::ifstream input(directory/"present-controls.bin",std::ios::binary);
    if(!input.read(reinterpret_cast<char*>(controls.data()),controls.size()) ||
       input.peek()!=std::char_traits<char>::eof() ||
       core::sha256_hex(controls.data(),controls.size())!=
           "81c7fdbe297e7d9b9c0f44a83339f6772761985f6ec944be5d0b152156f9dde2") {
        error="Missing or invalid PRESENT controls";
        return false;
    }
    std::copy_n(controls.begin(),5,seals_.begin());
    for(unsigned i=0;i<2;++i) std::copy_n(controls.begin()+5+4*i,3,ink_[i].begin());
    for(unsigned i=0;i<5;++i) std::memcpy(cameras_[i].data(),controls.data()+13+12*i,12);
    std::memcpy(&fov_,controls.data()+73,4);
    std::memcpy(pose_.data(),controls.data()+77,12);
    return scene_.Load(directory,present_media,error);
}

bool RoomGiftRouletteRenderer::Draw(const RoomGiftRoulette& wheel,const recovered::PackageView& font,
                                   Bytes& vram,std::size_t offset) const {
    // 44C3C draws control 9. 43C10 places the eight-sector control at
    // node 30, before the hub, pointer and completion stars.
    if(!scene_.Draw(9,{{9,1}},vram,offset)) return false;
    const auto angle=-float(wheel.degrees())*pi/180.f;
    std::vector<Cb2aNode> overrides{
        {30,~1,{},{},{},{},angle},
        {33,0,{},{},{},{}} // 44290 supplies the scrolling instances of control 2.
    };
    if(!wheel.celebration() || wheel.celebration()>23) overrides.push_back({38,0,{},{},{},{}});
    const auto names=[&](unsigned node,int x,int y) {
        if(node==30) SectorNames(wheel,x,y,font,vram,offset,ink_[wheel.local()]);
    };
    if(!scene_.Draw(0,{{0,1},{1,1},{5,int(wheel.celebration())},{6,1}},
                    vram,offset,{},names,overrides)) return false;

    // 44290 and 444E0 place the same eight participants on a vertical
    // strip, with a matching row centered on the selection frame.
    float y=90.f-wheel.position();
    if(y<=-90.f) y+=720.f;
    for(unsigned i=0;i<8;++i,y+=90.f) {
        if(y>=270.f) y-=720.f;
        if(y<=-90.f || y>=270.f) continue;
        const auto seat=i%2;
        const auto ink=ink_[seat];
        const bool local=seat==wheel.local();
        const auto text=[&](unsigned node,int left,int top) {
            if(node==72) GiftLabel(wheel.labels()[seat],left,top,font,vram,offset,ink);
            if(!local || (node!=70 && node!=71)) return;
            const auto& name=node==70?wheel.player():wheel.nickname();
            DrawUiText(name,left-int(MeasureUiText(name,font)/2),top,font,vram,offset,ink);
        };
        // The channel carries the other gift, without its owner's profile.
        // Control 3 frame 8 hides the unknown seal and the text stays blank.
        const int row=int(seat)+1;
        if(!scene_.Draw(2,{{2,row},{3,local?int(seals_[wheel.actor()]):8},{4,row},{7,2}},
                        vram,offset,{0,y},text)) return false;
    }
    return true;
}
} // namespace dokodemo::gameplay
