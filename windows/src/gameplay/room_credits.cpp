#include "room_credits.h"
#include "core_hash.h"
#include "nickname_owner.h"
#include "radial_wipe.h"
#include "recovered/game_primitives.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace dokodemo::gameplay {

namespace {
constexpr unsigned duration = 0x1a22; // 51A48, 1001/30000 second updates
const float full = std::hypot(240.5f,136.5f);
constexpr auto background = [] {
    std::array<std::uint8_t,480*4> line{};
    for (unsigned i=0;i<line.size();++i) line[i]=(i%4==3 ? 255 : 16);
    return line;
}();
}

RoomCredits::RoomCredits(const std::filesystem::path& directory) {
    std::ifstream input(directory / "staff.bin", std::ios::binary);
    std::array<std::uint8_t,2342> data{};
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size()) || input.peek()!=EOF ||
        core::sha256_hex(data.data(), data.size()) !=
            "16e0d8d74de43515854f9da2e0995e5063bc82163aab5e39cbbccecfbfdf5daa")
        throw std::runtime_error("Missing or incorrect staff table");

    auto word = [&](size_t i) { return data[i] | unsigned(data[i+1]) << 8; };
    if (std::memcmp(data.data(),"ECR1",4) || word(4)!=166 || word(6)!=duration)
        throw std::runtime_error("Invalid staff header");
    std::memcpy(&step_,data.data()+8,sizeof(step_));
    size_t cursor=12;
    for (unsigned i=0;i<word(4);++i) {
        if (cursor+4>data.size()) throw std::runtime_error("Missing staff row");
        const auto length=word(cursor+2);
        const unsigned kind=data[cursor], size=unsigned(data[cursor+1])*2;
        cursor+=4;
        if (cursor+length>data.size() || (kind==5)!=(length==0))
            throw std::runtime_error("Invalid staff row");
        for (size_t j=0;j<length;) {
            recovered::Glyph glyph;
            if (!recovered::read_glyph(data.data()+cursor+j,length-j,glyph) ||
                glyph.index<32 || glyph.index>=8224)
                throw std::runtime_error("Invalid staff glyph");
            j+=glyph.consumed;
        }
        rows_.push_back({kind,size,std::string(reinterpret_cast<const char*>(data.data()+cursor),length)});
        cursor+=length;
    }
    if (cursor!=data.size()) throw std::runtime_error("Trailing staff data");
}

void RoomCredits::Begin() {
    if (active_) throw std::logic_error("Staff roll restarted");
    active_=true;
    radius_=full;
}

void RoomCredits::Scroll(const recovered::PackageView& font,
                         std::vector<std::uint8_t>& vram, std::size_t offset) {
    // 51E58 advances one single-precision step per update. A role label
    // shares a baseline with its first name and consumes no vertical space.
    y_-=step_;
    while (y_<-176.f && first_<rows_.size()) {
        const auto& row=rows_[first_++];
        if (!row.label()) y_+=row.size+4.f;
    }
    float pen=y_;
    unsigned i=first_;
    for (;i<rows_.size() && pen<136.f;++i) {
        const auto& row=rows_[i];
        if (row.kind!=5) {
            unsigned next=i;
            while (rows_.at(next).label()) ++next;
            const auto y=136.f+(pen+(float(rows_[next].size)-float(row.size)));
            if (y<272.f && y+row.size>0.f)
                DrawStaffText(row.text,row.kind,row.size,y,font,vram,offset);
        }
        if (!row.label()) pen+=row.size+4.f;
    }
    // The sentinel is a positioning record, never a printable string.
    if (i==rows_.size() && pen-13.f*.5f<112.f) {
        y_+=step_;
        if (!hold_) hold_=tick_;
    }
}

void RoomCredits::Draw(const recovered::PackageView& font,
                       std::vector<std::uint8_t>& vram, std::size_t offset) {
    if (!active_ || closed_ || offset>vram.size() || vram.size()-offset<512*272*4)
        throw std::runtime_error("Invalid staff display");
    ++tick_;
    for (size_t row=0;row<272;++row)
        std::copy(background.begin(),background.end(),vram.data()+offset+row*512*4);
    Scroll(font,vram,offset);
    if (tick_>duration) {
        radius_=std::max(-50.f,radius_-full/30.f);
        ApplyRadialWipe(radius_,vram,offset);
        if (radius_==-50.f) closed_=true;
    }
}

} // namespace dokodemo::gameplay
