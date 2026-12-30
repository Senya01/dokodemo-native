#include "room_memories_renderer.h"
#include "room_memories.h"
#include "room_notebook_diary.h"
#include "room_item_actions_renderer.h"
#include "core_hash.h"
#include "recovered/game_primitives.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <string_view>

namespace dokodemo::gameplay {
namespace {
using Bytes=std::vector<std::uint8_t>;
using Ink=std::array<unsigned,3>;
constexpr Ink brown{85,47,13}, white{253,253,253};
constexpr Cb2aMedia media{
    "ENIKKI_OMOIDE.CB2A",21424,"5d2e8e38b68a807c2353055c939c277dc822ceb64dcc0b083c45f84ac9c730e4",
    "memories-textures.bin",428656,"cd7f5cfd8ed232ace831ebcd38abe61bf25149ad30f81f9567a216229be85430"};

std::uint16_t Read16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (unsigned(p[1])<<8));
}

bool NextGlyph(std::string_view text, recovered::Glyph& glyph) {
    return recovered::read_glyph(reinterpret_cast<const std::uint8_t*>(text.data()),text.size(),glyph);
}

// 3E274 splits off two explicit lines for the large picture's caption.
// 14AD0 wraps the remaining column using the two BOOT punctuation classes.
bool PageLines(std::string_view text, int layout, const recovered::PackageView& font,
               const std::array<std::vector<unsigned>,2>& classes,
               std::vector<std::string>& caption, std::vector<std::string>& body) {
    const auto member=[&](unsigned group,unsigned index) {
        const auto& set=classes[group];
        return std::find(set.begin(),set.end(),index)!=set.end();
    };
    const float limit=layout==3?136.f:170.f;
    std::string line;
    while(!text.empty()) {
        recovered::Glyph glyph{};
        if(!NextGlyph(text,glyph)) return false;
        const bool heading=layout==3 && caption.size()<2;
        if(glyph.index<32 || (line.empty() && glyph.index==' ')) {
            if(glyph.index=='\n') {
                (heading?caption:body).push_back(line);
                line.clear();
            }
            text.remove_prefix(glyph.consumed);
            continue;
        }
        std::size_t end=glyph.consumed;
        const bool opening=member(1,glyph.index);
        while(!heading && end<text.size() && static_cast<unsigned char>(text[end])>=32) {
            recovered::Glyph next{};
            if(!NextGlyph(text.substr(end),next)) return false;
            if(!opening && !member(0,next.index)) break;
            end+=next.consumed;
            if(opening) break;
        }
        const auto start=line.size();
        line.append(text.substr(0,end));
        // 14BE0 measures an opening mark before 14C14 reads its partner.
        // Both glyphs move together if the mark already crossed the edge.
        const auto measured=std::string_view(line).substr(0,opening?start+glyph.consumed:line.size());
        if(!heading && start && MeasureUiText(measured,font,1.f,1.f)>limit) {
            body.push_back(line.substr(0,start));
            line.erase(0,start);
        }
        text.remove_prefix(end);
    }
    if(!line.empty()) (layout==3 && caption.size()<2?caption:body).push_back(line);
    return true;
}
}

bool RoomMemoriesRenderer::Load(const std::filesystem::path& game, std::string& error) {
    const auto directory=game/"assets/game/notebook";
    if(!scene_.Load(directory,media,error) ||
       !question_.Load(game/"assets/game/title",item_question_media,error)) return false;
    std::array<std::uint8_t,27416> index{};
    std::ifstream input(directory/"memories.bin",std::ios::binary);
    if(!input.read(reinterpret_cast<char*>(index.data()),index.size()) || input.peek()!=EOF ||
       std::memcmp(index.data(),"OMD1",4) ||
       core::sha256_hex(index.data(),index.size())!=
           "df32c21388581b9f37dd9c6d925d3124b7102da1d6a0edf4c29b7e6098f4eea7") {
        error="Missing or incorrect memory index";
        return false;
    }

    // OMD1 has five counts and seal frames, six BOOT labels and the two
    // line-break dictionaries used by 14AD0. The image records follow.
    const auto* at=index.data()+19;
    const auto text=[&]() {
        const auto size=Read16(at);
        at+=2;
        const std::string_view value(reinterpret_cast<const char*>(at),size);
        at+=size;
        return value;
    };
    for(auto* label : {&overwrite_,&number_,&empty_,&list_date_,&separator_,&page_date_})
        *label=text();
    for(auto& set : break_classes_) {
        set.clear();
        auto glyphs=text();
        while(!glyphs.empty()) {
            recovered::Glyph glyph{};
            if(!NextGlyph(glyphs,glyph)) {
                error="Invalid memory line-break dictionary";
                return false;
            }
            set.push_back(glyph.index);
            glyphs.remove_prefix(glyph.consumed);
        }
    }
    for(unsigned actor=0;actor<pictures_.size();++actor) {
        seals_[actor]=index[14+actor];
        pictures_[actor].resize(Read16(index.data()+4+actor*2));
        for(auto& entry : pictures_[actor]) {
            entry.offset=Read16(at) | (std::uint32_t(Read16(at+2))<<16);
            entry.size=Read16(at+4);
            entry.layout=Read16(at+6);
            std::copy_n(at+8,entry.digest.size(),entry.digest.begin());
            at+=40;
        }
    }
    archive_=game/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP";
    pixels_.clear();
    error.clear();
    return true;
}

bool RoomMemoriesRenderer::LoadPicture(const Picture& picture) const {
    if(!pixels_.empty() && picture.offset==picture_offset_) return true;
    std::ifstream archive(archive_,std::ios::binary);
    Bytes gim(picture.size);
    if(!archive.seekg(picture.offset) || !archive.read(reinterpret_cast<char*>(gim.data()),gim.size()) ||
       core::sha256(gim.data(),gim.size())!=picture.digest) return false;
    // 38374 uses the original image bounds. The index covers linear INDEX8
    // images with 16-byte row alignment and a final RGBA8888 palette.
    const int width=Read16(gim.data()+72), height=Read16(gim.data()+74);
    const int stride=(width+15)&~15;
    const auto* palette=gim.data()+gim.size()-1024;
    pixels_.resize(std::size_t(width)*height*4);
    for(int y=0;y<height;++y) {
        const auto* source=gim.data()+128+stride*y;
        auto* row=pixels_.data()+4*width*y;
        for(int x=0;x<width;++x) std::memcpy(row+4*x,palette+4*source[x],4);
    }
    width_=width;
    height_=height;
    picture_offset_=picture.offset;
    return true;
}

bool RoomMemoriesRenderer::Draw(const RoomMemories& controller,const recovered::PackageView& font,
                               Bytes& vram,std::size_t offset) const {
    const auto& state=controller.snapshot();
    if(state.selection>=state.banks.size()) return false;
    if(state.detail) return DrawPage(state,font,vram,offset);
    if(!DrawList(state,font,vram,offset)) return false;
    const auto& prompt=controller.prompt();
    // 3CAF0..3CB14 opens TRC with the overwrite question at DBC30.
    return !prompt.visible() || DrawItemQuestion(question_,overwrite_,0.f,24.f,prompt.progress(),
                                                prompt.cursor(),font,vram,offset);
}

bool RoomMemoriesRenderer::DrawList(const RoomMemoriesSnapshot& state,const recovered::PackageView& font,
                                   Bytes& vram,std::size_t offset) const {
    // 3C6E4 selects the archive or browse title. Node 55 supplies both
    // the selection origin and the top edge of the 180-pixel scissor.
    std::vector<Cb2aClip> pose{{0,1},{1,1},{2,1},{3,6},{4,1},{5,1},{10,state.archive?2:1}};
    int left=0,top=0;
    if(!scene_.Draw(0,pose,vram,offset,{},[&](unsigned node,int x,int y) {
        if(node==55) { left=x; top=y; }
    })) return false;
    constexpr int step=60;
    Bytes rows(vram.begin()+offset,vram.begin()+offset+4*(512*271+480));
    if(!scene_.Draw(1,pose,rows,0,{float(left-240),float(top-136+step*int(state.selection))-state.scroll}))
        return false;

    // 3CE74 emits the row, its six text callbacks and the actor's seal.
    for(unsigned i=0;i<state.banks.size();++i) {
        const float y=float(step*i)-state.scroll;
        if(y<=-float(step) || y>180.f) continue;
        const auto& bank=state.banks[i];
        const bool selected=i==state.selection;
        pose[2].frame=selected?1:2;
        if(!scene_.Draw(2,pose,rows,0,{0,y})) return false;
        const Ink name_color=selected?white:brown;
        const Ink date_color=selected?Ink{253,225,203}:Ink{137,101,71};
        Cb2aPlacement seal;
        const auto labels=[&](unsigned node,int x,int py) {
            char buffer[32]{};
            const auto date=[&](const std::array<unsigned,3>& value,bool right) {
                if(!value[1] || !value[2]) return;
                std::snprintf(buffer,sizeof(buffer),list_date_.c_str(),int(value[1]),int(value[2]));
                if(right) x-=int(MeasureUiText(buffer,font));
                DrawUiText(buffer,x,py,font,rows,0,date_color);
            };
            switch(node) {
            case 75:
                std::snprintf(buffer,sizeof(buffer),number_.c_str(),int(i+1));
                DrawUiText(buffer,x,py,font,rows,0,date_color);
                break;
            case 76: DrawUiText(bank.actor<0?empty_:bank.nickname,x,py,font,rows,0,name_color); break;
            case 77: if(bank.actor>=0) DrawUiText(bank.player,x,py,font,rows,0,name_color); break;
            case 78: date(bank.first,false); break;
            case 79: if(bank.first[1]) DrawUiText(separator_,x,py,font,rows,0,date_color); break;
            case 80: date(bank.last,true); break;
            case 81: seal={float(x-240+4),float(py-136)}; break;
            }
        };
        if(!scene_.Draw(4,pose,rows,0,{0,y},labels)) return false;
        if(bank.actor>=0) {
            if(unsigned(bank.actor)>=seals_.size()) return false;
            pose[3].frame=int(seals_[bank.actor]);
            if(!scene_.Draw(3,pose,rows,0,seal)) return false;
        }
    }
    for(int y=std::max(0,top);y<std::min(272,top+180);++y)
        std::copy_n(rows.data()+y*2048,1920,vram.data()+offset+y*2048);
    // The third date reaches y=237. Keep the two background layers
    // below it without moving the button legends.
    static const std::vector<Cb2aNode> backing{
        {82,{},{},96.f+5.f,{},{}}, {83,{},{},97.f+5.f,{},{}}
    };
    return scene_.Draw(5,pose,vram,offset,{},{},backing);
}

bool RoomMemoriesRenderer::DrawPage(const RoomMemoriesSnapshot& state,const recovered::PackageView& font,
                                   Bytes& vram,std::size_t offset) const {
    if(state.selection>=state.banks.size()) return false;
    return DrawRecord(scene_,false,unsigned(state.banks[state.selection].actor),state.page,
                      state.page_index,state.page_count,font,vram,offset);
}

bool RoomMemoriesRenderer::DrawDiary(const RoomNotebookDiary& diary,const recovered::PackageView& font,
                                    Bytes& vram,std::size_t offset) const {
    return DrawRecord(diary.scene(),true,diary.actor(),diary.page(),diary.current(),
                      diary.page_count(),font,vram,offset);
}

bool RoomMemoriesRenderer::DrawRecord(const Cb2aScene& scene,bool current,unsigned actor,
                                     const RoomMemoryPage& page,unsigned index,unsigned count,
                                     const recovered::PackageView& font,Bytes& vram,std::size_t offset) const {
    if(!count || index>=count || actor>=pictures_.size()) return false;
    const bool photo=page.revealed && page.photo>=0;
    int layout=1;
    if(photo) {
        if(unsigned(page.photo)>=pictures_[actor].size()) return false;
        const auto& picture=pictures_[actor][page.photo];
        if(!LoadPicture(picture)) return false;
        layout=picture.layout;
    }
    const int navigation=count==1?1:index==0?2:index+1==count?4:3;
    const unsigned root=current?0:6, image_node=current?78:173, date_node=current?92:187;
    const std::vector<Cb2aClip> pose{{root,1},{root+1,layout},{root+2,layout},{root+3,navigation}};
    std::vector<std::string> caption,body;
    if(page.revealed && !PageLines(page.text,layout,font,break_classes_,caption,body)) return false;
    const auto image=[&](unsigned node,int x,int y) {
        if(node!=image_node || !photo) return;
        const int left=std::max(0,-x), right=std::min(width_,480-x);
        if(left>=right) return;
        for(int row=std::max(0,-y);row<std::min(height_,272-y);++row)
            std::copy_n(pixels_.data()+4*(row*width_+left),4*(right-left),
                        vram.data()+offset+4*((y+row)*512+x+left));
    };
    const auto text=[&](unsigned node,int x,int y) {
        if(node==date_node && page.date[1] && page.date[2]) {
            char date[32]{};
            std::snprintf(date,sizeof(date),page_date_.c_str(),int(page.date[1]),int(page.date[2]));
            DrawUiText(date,x-int(MeasureUiText(date,font)),y,font,vram,offset,brown);
        } else if(node==date_node+1 || node==date_node+2) {
            // 3DC74 uses one-pixel letter spacing for the body, while
            // 3DDFC uses the default two pixels for the white caption.
            const bool main=node==date_node+1;
            for(const auto& line : main?body:caption) {
                DrawUiText(line,main?x-5:x,y,font,vram,offset,main?brown:white,
                           1.f,{0,0,480,272},main?1.f:2.f);
                y+=18;
            }
        }
    };
    if(current) {
        // ENIKKI embeds the photo and text controls. 399E4 hides the
        // writing lines behind the opaque sheet until the page is revealed.
        // Root 0 visits text node 94 before the picture in root 1. Keep the
        // original CB2A anchor and draw the two special-edition lines on top.
        std::optional<std::array<int,2>> caption_at;
        const auto draw_record=[&](unsigned node,int x,int y) {
            if(!page.revealed) return;
            image(node,x,y);
            if(node==94) caption_at=std::array{x,y};
            else text(node,x,y);
        };
        std::vector<Cb2aNode> overrides;
        if(!page.revealed) overrides.push_back({65,0});
        if(!scene.Draw(0,pose,vram,offset,{},draw_record,overrides)) return false;
        if(!page.revealed) return true;
        if(!scene.Draw(1,pose,vram,offset,{},draw_record)) return false;
        if(caption_at) text(94,(*caption_at)[0],(*caption_at)[1]);
        return true;
    }
    // ENIKKI_OMOIDE draws its four controls independently.
    return scene.Draw(6,pose,vram,offset) &&
           (!page.revealed || (scene.Draw(7,pose,vram,offset,{},image) &&
                              scene.Draw(8,pose,vram,offset,{},text))) &&
           scene.Draw(9,pose,vram,offset);
}
}
