#include "gameplay/display_win32.h"
#include "gameplay/pokepi_raster.h"

#include <algorithm>
#include <array>

#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dokodemo::gameplay;
constexpr auto width = Display::width, height = Display::height;

struct Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = nullptr;
    HGDIOBJ previous = nullptr;
    void* pixels = nullptr;

    bool allocate() {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -static_cast<LONG>(height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        if (!dc) return false;
        image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!image || !pixels) return false;
        previous = SelectObject(dc, image);
        return previous != nullptr && previous != HGDI_ERROR;
    }
    ~Surface() {
        if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
        if (image) DeleteObject(image);
        if (dc) DeleteDC(dc);
    }
};

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// The room and character meshes share both scanout surfaces and one
// reversed 16-bit depth surface. Check all three before presenting a frame.
void CheckMeshSurfaces() {
    using Face = std::array<PokepiVertex, 3>;
    constexpr std::size_t pitch = 512, pixels = pitch * height, frame = 4 * pixels;
    constexpr std::size_t middle = pitch * (height / 2) + width / 2;
    const auto face = [](std::uint32_t color, float z) {
        Face f{};
        f[0].clip = {-.75f,-.75f,z,1};
        f[1].clip = { .75f,-.75f,z,1};
        f[2].clip = {    0, .75f,z,1};
        for (auto& vertex : f) vertex.color = color;
        return f;
    };
    const PokepiTexture tile{2, 2, {255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255}};
    for (const std::size_t front : {std::size_t{0}, frame}) {
        std::vector<std::uint8_t> vram(10*pixels);
        const auto back = vram.begin() + (frame-front);
        std::fill_n(back, frame, std::uint8_t{0x5a});
        const auto draw = [&](const Face& triangle, const PokepiTexture* image = nullptr,
                              unsigned repeat = 0, bool both = false) {
            check(DrawPokepiTriangle(triangle, image, repeat, both, vram, front), "Mesh draw failed");
        };
        const auto sample = [&](unsigned r, unsigned g, unsigned b, unsigned z) {
            const auto* rgb = vram.data() + front + 4*middle;
            const auto* depth = vram.data() + 2*frame + 2*middle;
            check(rgb[0]==r && rgb[1]==g && rgb[2]==b && !rgb[3], "Unexpected triangle colour");
            check((depth[0] | (unsigned(depth[1]) << 8)) == z, "Unexpected triangle depth");
        };
        draw(face(0xff0000ff, 0));
        sample(255,0,0,32768);
        const auto saved = vram;
        draw(face(0x0000ff00, -.5f));
        draw(face(0xffffffff, .5f), &tile);
        auto reversed = face(0xff00ff00, -.5f);
        std::swap(reversed[0], reversed[1]);
        draw(reversed);
        check(vram==saved, "Transparent, occluded or culled triangle changed a surface");
        draw(face(0x8000ff00, 0));
        sample(127,128,0,32768);
        draw(reversed, nullptr, 0, true);
        sample(0,255,0,49151);

        auto outside = face(0xffffffff, -2);
        draw(outside);
        sample(0,255,0,49151);
        auto clipped = face(0xffff0000, -1);
        clipped[0].clip[0] = -2;
        clipped[2].clip[1] = 2;
        draw(clipped);
        sample(0,0,255,65535);

        auto textured = face(0xffffffff, -1);
        for (auto& v : textured) v.u = v.v = 1.25f;
        draw(textured, &tile, 0);
        sample(255,255,255,65535);
        draw(textured, &tile, 1);
        sample(0,0,255,65535);
        draw(textured, &tile, 2);
        sample(0,255,0,65535);
        draw(textured, &tile, 3);
        sample(255,0,0,65535);
        for (auto& v : textured) v.u = v.v = .5f;
        draw(textured, &tile);
        sample(128,128,128,65535);
        // The tint rounds to nearest while specular highlights truncate.
        // RGB writes always preserve a byte owned by the display surface.
        auto highlighted = face(0xff800103, -1);
        for (auto& v : highlighted) v.specular = {64.75f,1.25f,230.5f};
        const PokepiTexture grey{1,1,{128,128,128,255}};
        auto& alpha = vram[front+4*middle+3];
        alpha = 179;
        draw(highlighted, &grey);
        check(alpha==179, "Opaque fragment changed destination alpha");
        alpha = 0;
        sample(66,2,255,65535);
        alpha = 179;
        draw(face(0x80000000, -1));
        check(alpha==179, "Blended fragment changed destination alpha");
        alpha = 0;
        sample(33,1,127,65535);

        const PokepiTexture half{2,1,{0,0,254,255,1,255,255,255}};
        draw(textured, &half);
        sample(1,128,255,65535);
        for (auto& v : textured) v.u = .4999f;
        draw(textured, &half);
        sample(0,127,254,65535);
        check(std::all_of(back, back+frame, [](auto byte){ return byte==0x5a; }),
              "Mesh overwrote the other frame");
        for (unsigned y=0;y<height;++y) {
            for (unsigned x=width;x<pitch;++x) {
                const auto n = y*pitch+x;
                const auto* color = vram.data()+front+4*n;
                const auto* depth = vram.data()+2*frame+2*n;
                check(!(color[0]|color[1]|color[2]|color[3]|depth[0]|depth[1]), "Mesh wrote into padding");
            }
        }
        // Keep invalid-input checks offscreen, so a failed precondition
        // cannot be hidden behind successful clipping.
        const auto intact = vram;
        const PokepiTexture short_tile{2,2,{0,0,0,255}};
        check(!DrawPokepiTriangle(outside, &short_tile, 0, false, vram, front), "Accepted a short texture");
        check(!DrawPokepiTriangle(outside, nullptr, 0, false, vram, frame+1), "Accepted a frame overlapping depth");
        check(intact==vram, "Rejected command changed the framebuffer");
        vram.pop_back();
        check(!DrawPokepiTriangle(outside, nullptr, 0, false, vram, front), "Accepted a short depth surface");
    }
    std::cout << "Checked both mesh surfaces, depth, clipping, alpha and four sampler modes\n";
}
#include "mesh_overlap_test.inc"
}

int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--overlap") {
        CheckMeshOverlap();
        return 0;
    }
    check(argc==1,"Unknown framebuffer check");
    CheckMeshSurfaces();
    using namespace dokodemo::gameplay;
    constexpr unsigned pitch = 512, origin = 64;
    using Bytes = std::vector<std::uint8_t>;
    auto memory = std::make_shared<Bytes>(origin + 4 * (pitch * (height - 1) + width), std::uint8_t{0x7d});
    std::vector<std::uint32_t> expected;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const auto rgb = ((x & 255) << 16) | ((y & 255) << 8) | ((x * 37 + y * 17) & 255);
            const auto pos = origin + 4 * (y * pitch + x);
            for (unsigned c = 0; c < 3; ++c)
                (*memory)[pos+c] = static_cast<std::uint8_t>(rgb >> (16 - 8*c));
            expected.push_back(0xff000000u | rgb);
        }
    }
    Display screen;
    Surface target;
    const Framebuffer valid{memory, origin, pitch, 3};
    constexpr auto h = DisplaySync::horizontal, v = DisplaySync::vertical;
    check(target.allocate() && !PresentDisplay(target.dc, screen), "Invalid initial surface");
    check(!screen.SetFrameBuf(valid, v) && !screen.SetMode(0, width - 1, height) &&
          screen.SetMode(0, width, height), "Unexpected startup mode");
    check(!screen.SetFrameBuf({memory, origin + 1, pitch, 3}, h) &&
          !screen.SetFrameBuf({memory, origin, width, 3}, v) &&
          !screen.SetFrameBuf({memory, origin, pitch, 2}, h), "Invalid extent, stride or format accepted");
    check(screen.SetFrameBuf(valid, h) && !screen.SetFrameBuf(valid, v) &&
          !screen.OnBlank(v) && screen.OnBlank(h), "Frame published outside the requested blank");
    std::vector<std::uint32_t> pixels;
    check(screen.CopyPixels(pixels) && pixels == expected, "Unexpected scanout");
    check(!PresentDisplay(nullptr, screen) && PresentDisplay(target.dc, screen) && GdiFlush(),
          "GDI memory presentation failed");
    const auto* rendered = static_cast<const std::uint32_t*>(target.pixels);
    for (std::size_t n = 0; n < pixels.size(); ++n)
        check((rendered[n] | 0xff000000u) == expected[n], "RGB mismatch on the memory DC");
    check(screen.SetFrameBuf({}, v) && screen.CopyPixels(pixels) && screen.OnBlank(v) &&
          !screen.CopyPixels(pixels) && !PresentDisplay(target.dc, screen), "Disable timing");
    std::cout << "Compared " << pixels.size() << " GDI pixels and frame timing in memory\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
