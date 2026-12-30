#include "room_talk_renderer.h"
#include "post_profile_mesh.h"
#include <algorithm>
#include <cmath>

namespace dokodemo::gameplay {
namespace {
constexpr float left_panel_offset=280.f;
constexpr Cb2aMedia prompt{"SYOUKAI.CB2A",1516,
    "c3c396f03d500d3628f1e7265d8a9b4878ad3344fb32bea45d85ebf1867eb240",
    "syoukai-textures.bin",95004,"1ac2027a4583ffbb4f4905e315529a6389d7600cb8095cb40613cdc95a9f3d16"};
constexpr Cb2aMedia dialog{"DIALOG.CB2A",8499,
    "6223b5468c53196ed375403bb1c4d99270c8660e521210ae6d5f01c79cae75aa",
    "dialog-textures.bin",7584,"4a094ae46295c2b8e31687c1de29270bc98554e7aa77865c353d5e51bc8b6c19"};
}

bool RoomTalkRenderer::Load(const std::filesystem::path& dir,std::string& error) {
    return prompt_.Load(dir/"room-talk",prompt,error) && dialog_.Load(dir/"room-talk",dialog,error);
}
bool RoomTalkRenderer::DrawPrompt(std::vector<std::uint8_t>& vram,size_t offset,unsigned frame) const {
    return prompt_.Draw(1,{{1,int(std::clamp(frame,1u,8u))}},vram,offset);
}
bool RoomTalkRenderer::Project(const std::array<float,16>& m,float fov,const std::array<float,3>& body,
                               const std::array<float,3>& speaker,RoomSpeechPlacement& placement,unsigned rows,bool edge_greeting) {
    auto project=[&](const std::array<float,3>& point,float& x,float& y) {
        auto component=[&](unsigned row) {
            return m[row]*point[0]+m[row+4]*point[1]+m[row+8]*point[2]+m[row+12];
        };
        // BOOT 44A8 projects the speech anchor independently of GE geometry.
        // 44C0 multiplies matrix[7] by source Z; 44D8 uses Z again for
        // matrix[11]. 4564 supplies 1 for zero W.
        const float w=m[3]*point[0]+m[7]*point[2]+m[11]*point[2]+m[15];
        const float reciprocal=w!=0.f ? 1.f/w : 1.f;
        x=(component(0)*reciprocal+1.f)*240.f;
        y=(1.f-component(1)*reciprocal)*136.f;
        return std::isfinite(x) && std::isfinite(y);
    };
    auto p=body;
    p[0]+=750.f*std::min(fov/18.f,1.3f);
    p[2]+=280.f;
    float tail_y;
    if (!project(p,placement.center_x,placement.center_y) ||
        !project(speaker,placement.tail_x,tail_y)) return false;
    placement.center_y-=9.f*rows+16.f+15.f;
    if(edge_greeting && placement.style==0 && placement.center_x>448.f-40.f) {
        // Windows only. At the right stop the original five-column panel
        // can cover the speaker or disappear. Project a point to the left
        // of the walk pose using its real ground depth. The 448 world units
        // clear the ears in both views. Keep 12 screen pixels for the gap.
        const float w=m[3]*speaker[0]+m[7]*speaker[1]+m[15];
        const float clip=m[0]*(speaker[0]-448.f)+m[4]*speaker[1]+m[12];
        if(w>0.f) {
            const float right=240.f*(1.f+clip/w)-12.f;
            constexpr float half_width=5.f*8.f, frame_width=28.f;
            if(right>=2.f*half_width+frame_width && right<=448.f) {
                // Pick the existing yellow material with a right-facing tail.
                placement.style=3;
                placement.center_x=left_panel_offset+right-frame_width-half_width;
            }
        }
    }
    return true;
}
namespace {
constexpr float greeting_half=40.f, greeting_border=28.f, greeting_gap=3.f;
constexpr float greeting_right=448.f-greeting_half, greeting_tail=58.f;
}
RoomDrawBand RoomGreetingLayout::Band(const RoomSpeechPlacement& p) {
    // The full-size CB2A panel is two lines high. Include the separate
    // tail and the two-pixel border in the vertical exclusion band.
    const float y=std::clamp(p.center_y,18.f,254.f);
    return {y-20.f,y+greeting_tail,2*greeting_half+greeting_border+greeting_gap,
            greeting_right-greeting_half-greeting_gap};
}
void RoomGreetingLayout::Place(const RoomDrawBand& band,RoomSpeechPlacement& p) {
    // Windows, five-column attention panel. Try to keep the current
    // side over the whole gesture. Let a raised ear lift the panel
    // instead of moving it across the speaker's face.
    if (p.style!=0 && p.style!=3) return;
    const auto from=std::clamp(p.center_x-(p.style==3?left_panel_offset:0.f),greeting_half,greeting_right);
    const auto right_min=band.right+greeting_gap+greeting_half;
    const auto left_max=band.left-greeting_gap-greeting_border-greeting_half;
    const bool fits_left=band.left>=band.left_limit;
    const bool fits_right=band.right<=band.right_limit;
    if(!active) left=p.style==3 || (fits_left && (p.center_x>greeting_right || !fits_right));
    const auto ceiling=(left?band.left_top:band.right_top)-greeting_tail;
    const bool blocked=left?!fits_left:!fits_right;
    if(blocked) {
        if(active && ceiling>=18.f) p.center_y=std::min(p.center_y,ceiling);
        else if(fits_left || fits_right) left=fits_left;
    }
    float cx=from;
    if(left && p.style==0)
        cx=band.left<=band.right?left_max:p.tail_x-greeting_half-greeting_border-45.f;
    if(!left && p.style==3) cx=right_min;
    if(active) cx=std::clamp(cx,previous-6.f,previous+6.f);
    if(band.left<=band.right) cx=left?std::min(cx,left_max):std::max(cx,right_min);
    cx=std::clamp(cx,greeting_half,greeting_right);
    previous=cx;
    active=true;
    p.style=left?3:0;
    p.center_x=cx+(left?left_panel_offset:0.f);
}
bool RoomTalkRenderer::DrawMessage(const RoomSpeechPlacement& p,float appearance,
                                   const std::vector<RoomTextLine>& lines,std::vector<std::uint8_t>& vram,
                                   size_t offset,const DrawRoomLine& draw,unsigned columns,unsigned rows) const {
    if (!columns || columns>10 || !rows || rows>4 || !(appearance>=0.f && appearance<=1.f)) return false;
    if (appearance==0.f) return true;
    // 153D4 default config is 9 columns x 4 rows. 16668 sizes the inner text
    // region, 16D40 keeps it inside the room's UI viewport (right edge 448).
    const int width=16*int(columns),height=18*int(rows);
    const float half_w=.5f*width*appearance,half_h=.5f*height*appearance;
    // 166C0..166FC and D88C4 choose the left panel independently of
    // the actor. 168A4 and 169E4 select the two DIALOG material keys.
    // Seat zero of the card handoff uses style 3 (167C0 and
    // 16B10). It offsets the bubble further and keeps material 1.
    if(p.style!=0 && p.style!=1 && p.style!=3) return false;
    const float cx=p.center_x-(p.style==3 ? left_panel_offset : p.style==1 ? 248.f : 0.f);
    if (cx< -half_w || cx>480.f+half_w ||
        p.center_y< -half_h || p.center_y>272.f+half_h) return true;
    const float left=std::clamp(cx,half_w,448.f-half_w)-half_w;
    const float top=std::clamp(p.center_y,half_h,272.f-half_h)-half_h;
    float tail_anchor_x=0,tail_anchor_y=0;
    auto visit=[&](unsigned node,int x,int y) {
        if (node==25) { tail_anchor_x=float(x); tail_anchor_y=float(y); }
        if (node==26 && appearance==1.f && draw)
            for (const auto& line:lines) draw(line,x,y,width,height);
    };
    // 168EC selects clip 1 frame (rows-1)*10+columns. Clip 0 selects
    // this mode's yellow panel materials, while 26 owns the text callback.
    // 97B18 writes root 0's actual position, replacing its (-14,-14)
    // template key. Its child 26 supplies the text inset after scaling.
    if (!dialog_.Draw(0,{{0,p.style==1 ? 2 : 1},{1,int((rows-1)*10+columns),true}},vram,offset,
                      {left-240,top-136,appearance,appearance},visit,{{0,{},0.f,0.f}})) return false;
    if (appearance!=1.f) return true;
    // 169D8..16ADC clamps the tail to the bubble's original node 25 and
    // draws the separately bound HIGE (root 2, clip 3).
    const float anchor=tail_anchor_x-240.f+(p.style ? 8.f : 0.f);
    const float tail_x=std::clamp(p.tail_x-240.f+(p.style==3 ? -90.f : p.style==1 ? -80.f : 50.f),anchor,anchor+float(width-16));
    return dialog_.Draw(2,{{3,p.style==3 ? 2 : p.style==1 ? 4 : 1}},vram,offset,{tail_x,tail_anchor_y-136.f+float(height-18)});
}
}
