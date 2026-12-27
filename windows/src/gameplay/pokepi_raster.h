#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dokodemo::gameplay {
struct PokepiVertex {
    std::array<float, 4> clip{};
    float u = 0, v = 0;
    uint32_t color = 0xffffffff; // bytes RGBA (same order as EDRAM)
    std::array<float, 3> specular{};
};
struct PokepiTexture {
    unsigned width = 0, height = 0;
    std::vector<uint8_t> pixels;
};
struct RoomShadowMask;
// Optional fragment history for checking compositing across surfaces.
// Only visible fragments are recorded and the caller owns the list.
struct RoomBlendHistory {
    struct Fragment {
        std::uint32_t pixel,rgba;
        std::uint16_t depth;
        std::uint8_t addition; // zero for the usual source-alpha blend
        bool write_depth;
    };
    std::vector<Fragment> fragments;
};
// The nonzero DVS queues follow the immediate room meshes. Vertex data
// belongs to this draw. Textures are borrowed from meshes and signs that
// remain mounted until the end of the frame.
struct RoomDrawQueue {
    struct Batch {
        int layer;
        bool two_sided, blend, additive;
        unsigned repeat_axes, reflection_axes, gain;
        const PokepiTexture *texture, *environment;
        std::vector<std::array<std::uint16_t,3>> faces;
        std::vector<PokepiVertex> vertices, reflections;
    };
    std::vector<Batch> batches;
    bool Draw(std::vector<uint8_t>& vram, size_t offset, RoomBlendHistory* history, int through = 256,
              const RoomShadowMask* mask = nullptr);
};
bool DrawPokepiTriangle(const std::array<PokepiVertex, 3> &vertices, const PokepiTexture *texture,
                        unsigned repeat_axes, bool two_sided, std::vector<uint8_t> &vram, size_t offset,
                        const RoomShadowMask* mask = nullptr,RoomBlendHistory* history = nullptr);
bool DrawPokepiReflection(const std::array<PokepiVertex, 3> &vertices, const PokepiTexture &texture,
                          unsigned repeat_axes, unsigned gain, bool two_sided,
                          std::vector<uint8_t> &vram, size_t offset, const RoomShadowMask* mask = nullptr,
                          RoomBlendHistory* history = nullptr);
} // namespace dokodemo::gameplay
