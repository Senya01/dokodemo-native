#pragma once

#include "cb2a_scene.h"
#include "core_hash.h"
#include "ksc_save_graph.h"
#include "nickname_owner.h"
#include "radial_wipe.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace dokodemo::gameplay {

// BOOT 41E48 opens the title and background. Only 42064 supplies the
// received card. Neither a local profile nor an uncommitted packet is drawn.
class RoomCardView {
public:
    explicit RoomCardView(const std::filesystem::path& directory,unsigned actor) {
        constexpr Cb2aMedia media{
            "MEISHI.CB2A",4703,"ca66d34d6dfc328333f32f9dc63c3a7c80501f1921a8aff89982608d1f818363",
            "meishi-textures.bin",227012,"3ebde9ed17d22a421e008ec3f1e7bfe2102622002dc0f1aeaefd5ccfabb1ce36"};
        std::string error;
        if(!scene_.Load(directory,media,error)) throw std::runtime_error(error);
        std::array<std::uint8_t,105> data{};
        std::ifstream input(directory/"meishi-controls.bin",std::ios::binary);
        if(actor>=5 || !input.read(reinterpret_cast<char*>(data.data()),data.size()) ||
           input.peek()!=std::char_traits<char>::eof() || core::sha256_hex(data.data(),data.size())!=
               "d0bef419cfe4fd5679280fa6d4e1123791353e9c1dbbc12f0d00633f583213ea")
            throw std::runtime_error("Missing or invalid MEISHI controls");
        std::copy_n(data.begin(),5,seals_.begin());
        std::memcpy(eye_.data(),data.data()+5+12*actor,12);
        std::memcpy(&fov_,data.data()+65,4);
        std::memcpy(pose_.data(),data.data()+69,12);
        const auto* labels=reinterpret_cast<const char*>(data.data()+81);
        for(unsigned n=0;n<2;++n) date_units_[n].assign(labels+2*n,2);
        for(unsigned n=0;n<5;++n) blood_[n].assign(labels+4+4*n,n==4 ? 2 : 4);
    }

    void Receive(const KscSaveValue& card) {
        // 42064 loads the owner, nickname, actor, birthday and blood group.
        // Phone disclosure only affects the registered notebook card.
        if(frame_ || card.children.size()!=30) throw std::logic_error("Invalid CComCard input");
        const auto& fields=card.children;
        seal_=seals_.at(fields[22].word&0x0fffffffu);
        lines_[0]=fields[21].text;
        lines_[1]=fields[1].text;
        const auto date=fields[23].word;
        const auto pair=[](unsigned value) {
            const unsigned tens=(value>>4)&15;
            return std::string{tens ? char('0'+tens) : ' ',char('0'+(value&15))};
        };
        lines_[2]=pair(date>>8)+date_units_[0]+pair(date)+date_units_[1];
        lines_[3]=blood_.at(fields[24].word&0x0fffffffu);
        frame_=2; // 42048 starts control 1 at frame 2, reaching rest at 9.
    }

    const auto& eye() const { return eye_; }
    const auto& pose() const { return pose_; }
    float fov() const { return fov_; }
    bool covered() const { return radius_==-50.f; }

    bool DrawBackground(std::vector<std::uint8_t>& vram,std::size_t offset) const {
        return scene_.Draw(3,{{3,1}},vram,offset);
    }

    bool Draw(const recovered::PackageView& font,std::vector<std::uint8_t>& vram,std::size_t offset) const {
        if(!scene_.Draw(0,{{0,1}},vram,offset)) return false;
        if(!frame_) return true;
        // 41998..419D4 register the four centered XFT callbacks on nodes
        // 23..26. Their positions move with the original entrance clip.
        return scene_.Draw(1,{{1,frame_},{2,seal_}},vram,offset,{},[&](unsigned node,int x,int y) {
            if(node<23 || node>26) return;
            const auto& text=lines_[node-23];
            const float width=MeasureUiText(text,font);
            const float scale=node<=24 && width>96 ? 96.f/width : 1.f;
            const auto left=int(x-.5f*MeasureUiText(text,font,scale));
            DrawUiTextRegion(text,left,y,font,vram,offset,{85,47,13},scale,1.f,{0,0,480,272},2.f);
        });
    }

    void AdvanceCover(bool closing,std::vector<std::uint8_t>& vram,std::size_t offset) {
        // 41F1C / 41F4C use the same radial cover, with the D528 step.
        const float full=std::hypot(240.5f,136.5f);
        if(radius_!=full) ApplyRadialWipe(radius_,vram,offset);
        radius_=closing ? std::max(-50.f,radius_-full/30.f) : std::min(full,radius_+full/30.f);
        if(frame_ && frame_<9) ++frame_;
    }

private:
    Cb2aScene scene_;
    std::array<std::uint8_t,5> seals_{};
    std::array<float,3> eye_{},pose_{};
    std::array<std::string,2> date_units_;
    std::array<std::string,5> blood_;
    std::array<std::string,4> lines_;
    float fov_=0,radius_=-50.f;
    int frame_=0,seal_=0;
};

} // namespace dokodemo::gameplay
