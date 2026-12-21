#include "gameplay/display_win32.h"

#include <iostream>
#include <stdexcept>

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
}

int main() try {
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
