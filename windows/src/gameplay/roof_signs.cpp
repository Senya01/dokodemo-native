#include "roof_signs.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace dokodemo::gameplay {
namespace {
void Require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
unsigned Byte(std::istream& in) {
    const int c = in.get();
    Require(c != std::char_traits<char>::eof(), "Incomplete destination sign resource");
    return static_cast<unsigned>(c);
}
uint32_t Word(std::istream& in) {
    uint32_t value = 0;
    for (unsigned i=0; i<4; ++i) value |= uint32_t(Byte(in)) << (8*i);
    return value;
}
std::string Field(std::istream& in) {
    const auto size = Byte(in);
    std::string result(size, '\0');
    Require(bool(in.read(result.data(), size)), "Incomplete destination sign text field");
    return result;
}
std::vector<unsigned> TextUnits(const std::string& src, const std::array<std::string,128>& mapping) {
    std::string text;
    for (size_t i=0; i<src.size();) {
        const auto c = static_cast<unsigned char>(src[i]);
        if (c < 128) {
            text += mapping[c];
            ++i;
        } else {
            Require(i+1 < src.size() && src[i+1], "Truncated destination sign character");
            text.append(src,i,2);
            i+=2;
        }
    }
    std::vector<unsigned> result;
    for (size_t i=0; i<text.size() && result.size()<8;) {
        unsigned c = static_cast<unsigned char>(text[i++]);
        if (c>=128) {
            Require(i<text.size(), "Truncated normalized destination sign character");
            c = (c<<8) | static_cast<unsigned char>(text[i++]);
        }
        result.push_back(c);
    }
    return result;
}

// Each font has the same code-to-slot permutation. The index names the
// original GIM records inside DATA.BP, including reverse-order GIM blocks.
class SignFonts {
    struct Face { unsigned style, start, side; };
    std::vector<std::pair<unsigned,unsigned>> codes_;
    std::vector<Face> faces_;
    std::ifstream archive_;

public:
    explicit SignFonts(const std::filesystem::path& dir)
        : archive_(dir.parent_path().parent_path()/"iso/PSP_GAME/USRDIR/data/DATA.BP",
                   std::ios::binary|std::ios::ate) {
        std::ifstream input(dir/"destination-fonts.bin",std::ios::binary);
        Require(Word(input)==0x31464753,"Invalid destination font index");
        const auto size=Word(input), count=Word(input), faces=Word(input);
        Require(archive_ && archive_.tellg()==std::streamoff(size) && count>0 && count<=32768 &&
                faces>0 && faces<=1000,"Invalid destination font directory");
        std::vector<bool> used(count);
        for (unsigned i=0;i<count;++i) {
            const auto v=Word(input), code=v&65535, slot=(v>>16)&32767;
            Require(slot<count && !used[slot] && (codes_.empty() || codes_.back().first<code),
                    "Invalid destination glyph directory");
            used[slot]=true;
            codes_.emplace_back(code,v>>16);
        }
        for (unsigned i=0;i<faces;++i) {
            const auto style=Word(input), start=Word(input), side=Word(input);
            Require((faces_.empty() || faces_.back().style<style) && (side==16 || side==32) &&
                    start<size && (272+16*side)*count<=size-start,"Invalid destination font range");
            faces_.push_back({style,start,side});
        }
        Require(input.peek()==std::char_traits<char>::eof(),"Trailing destination font entries");
    }

    PokepiTexture Glyph(unsigned style,unsigned code) {
        const auto face=std::find_if(faces_.begin(),faces_.end(),[&](const Face& f){return f.style==style;});
        const auto found=std::lower_bound(codes_.begin(),codes_.end(),std::make_pair(code,0u));
        Require(face!=faces_.end() && found!=codes_.end() && found->first==code,
                "Missing destination font or glyph");
        const auto size=face->side, bytes=272+16*size;
        const auto slot=found->second&32767;
        const bool reversed=(found->second&32768)!=0;
        std::array<unsigned char,784> raw;
        archive_.seekg(face->start+slot*bytes);
        Require(archive_.read(reinterpret_cast<char*>(raw.data()),bytes) &&
                std::equal(raw.begin(),raw.begin()+11,"MIG.00.1PSP") && raw[48]==(reversed?4:5),
                "Invalid destination glyph record");
        const auto* palette=raw.data()+(reversed?bytes-64:128);
        const auto* indices=raw.data()+(reversed?128:272);
        PokepiTexture texture{size,size,std::vector<uint8_t>(size*size*4)};
        for (unsigned y=0;y<size;++y) for (unsigned x=0;x<size;++x) {
            const auto index=(indices[y*16+x/2]>>(4*(x%2)))&15;
            std::copy_n(palette+index*4,4,texture.pixels.begin()+(y*size+x)*4);
        }
        return texture;
    }
};
}

bool DestinationSigns::Load(const std::filesystem::path& dir, unsigned resource,
                            const std::array<std::optional<std::string>,8>& labels, std::string& error) try {
    std::ifstream input(dir/"destination-signs.bin",std::ios::binary);
    Require(Word(input)==0x32444253,"Missing or invalid sign placement data");
    const auto fallback=Field(input);
    std::array<std::string,128> mapping;
    for (unsigned i=0;i<96;++i) {
        const auto c=Byte(input);
        Require(c<mapping.size(),"Invalid destination character map");
        mapping[c]=Field(input);
    }
    SignFonts fonts(dir);
    std::vector<unsigned> nodes;
    std::vector<Sign> next;
    Require(resource>=33 && resource<90,"Unknown destination sign resource");
    for (unsigned expected=33; expected<90; ++expected) {
        const unsigned reg=Word(input), count=Word(input);
        Require(reg==expected && count<=64,"Invalid destination sign placements");
        for (unsigned i=0;i<count;++i) {
            const unsigned node=Word(input), cell=Word(input), mode=Word(input);
            const unsigned style=Word(input), diffuse=Word(input), emission=Word(input);
            if (reg!=resource) continue;
            Require(cell<labels.size() && mode>=1 && mode<=10,"Unknown sign cell or layout");
            const auto units=TextUnits(labels[cell].value_or(fallback),mapping);
            if (units.empty()) continue;
            // 290C8 selects SBOARD by length and orientation. 292FC hides
            // an individual marker when its character is beyond the text.
            Sign sign{diffuse,emission,{},{}};
            unsigned panel=0;
            if (mode>=3) {
                if (mode-3>=units.size()) continue;
                sign.glyphs.push_back(fonts.Glyph(style,units[mode-3]));
            } else {
                panel=unsigned(units.size())+(mode==1?1:9);
                for (auto code : units) sign.glyphs.push_back(fonts.Glyph(style,code));
            }
            if (!sign.panel.Load(dir/("roof-sign-panel-"+std::to_string(panel)+".mesh"),error)) return false;
            nodes.push_back(node);
            next.push_back(std::move(sign));
        }
    }
    Require(input.peek()==std::char_traits<char>::eof(),"Trailing destination sign placements");
    markers_=std::move(nodes);
    signs_=std::move(next);
    return true;
} catch (const std::exception& ex) { error=ex.what(); return false; }

bool DestinationSigns::Draw(const RoomMesh& background,const std::vector<std::pair<unsigned,uint32_t>>& clips,
                            const std::array<float,16>& camera,const RoomLighting& lighting,
                            std::vector<uint8_t>& vram,size_t offset) const {
    if (signs_.empty()) return true;
    std::vector<std::array<float,16>> worlds;
    if (!background.SignWorlds(markers_,clips,worlds)) return false;
    for (std::size_t i=0;i<signs_.size();++i) {
        const auto& sign=signs_[i];
        if (!sign.panel.DrawSign(worlds[i],camera,sign.glyphs,sign.diffuse,sign.emission,
                                 lighting,vram,offset)) return false;
    }
    return true;
}
}
