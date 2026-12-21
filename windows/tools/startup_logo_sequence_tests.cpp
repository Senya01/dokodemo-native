#include "core_hash.h"
#include "gameplay/first_frame.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr unsigned width = 480, height = 272, stride = 512;
constexpr std::size_t offset = 0x88000, end = offset + height * stride * 4;
constexpr std::uint8_t sentinel = 0xa5;
// SHA-256 of the concatenated binary digests of the 319 reference RGB images.
constexpr auto reference = "11eb58db8aa3028a161138fb59546362c89d96b2157f5606fc685702ba27120d";

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "Supply the local title directory");
    dokodemo::gameplay::StartupLogos logos;
    std::string error;
    if (!logos.Load(argv[1], error)) throw std::runtime_error(error);
    std::vector<std::uint8_t> vram(end + 32, sentinel), rgb(width * height * 3);
    const auto untouched = [](auto c) { return c == sentinel; };
    check(!logos.Render(0, vram, offset) && !logos.Render(320, vram, offset) &&
          !logos.Render(1, vram, end) && std::all_of(vram.begin(), vram.end(), untouched),
          "Invalid frame or offset accepted");
    dokodemo::core::Sha256 sequence;
    for (unsigned frame = 1; frame <= 319; ++frame) {
        check(logos.Render(frame, vram, offset), "Animation stopped before frame 319");
        auto out = rgb.begin();
        for (unsigned y = 0; y < height; ++y) {
            const auto row = vram.begin() + offset + y * stride * 4;
            for (unsigned x = 0; x < width; ++x) {
                const auto pixel = row + x * 4;
                check(pixel[3] == sentinel, "Animation changed the stencil");
                out = std::copy_n(pixel, 3, out);
            }
            check(std::all_of(row + width * 4, row + stride * 4, untouched), "Pitch padding changed");
        }
        const auto digest = dokodemo::core::sha256(rgb.data(), rgb.size());
        sequence.update(digest.data(), digest.size());
    }
    check(std::all_of(vram.begin(), vram.begin() + offset, untouched) &&
          std::all_of(vram.begin() + end, vram.end(), untouched), "Drawing escaped the surface");
    const auto actual = dokodemo::core::hex_digest(sequence.digest());
    std::cout << "Opening frames=319 RGB=480x272 pitch=512 digest=" << actual << '\n';
    check(actual == reference, "Opening RGB sequence diverged from the recorded reference");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
