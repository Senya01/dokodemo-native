#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dokodemo::model { struct Geometry; }

namespace dokodemo::gameplay {
struct RoomLighting;

// Transient, per-view stencil. It never uses the colour buffer's alpha byte.
struct RoomShadowMask {
    struct Span { int left = 480, right = 0; };
    std::array<Span,272> rows;
    std::vector<std::uint8_t> stencil;
};

// Collect the moving silhouette in the normal colour pass, test the sides
// against the completed depth surface, then relight only surviving receivers.
class RoomShadows {
public:
    using Point = std::array<float,4>;
    using Matrix = std::array<float,16>;
    bool Begin(const RoomLighting& room);
    bool Cast(const model::Geometry& mesh, const std::vector<Point>& points, const Matrix& view);
    bool Resolve(const std::vector<std::uint8_t>& vram, RoomLighting& lighting);
    const RoomShadowMask* mask() const { return resolving_ ? &mask_ : nullptr; }
    std::size_t edges() const { return sides_.size(); }
private:
    struct Side { std::array<Point,4> corners; };
    std::array<float,3> light_{};
    std::size_t light_index_ = 0;
    bool collecting_ = false, resolving_ = false;
    std::vector<Side> sides_;
    std::vector<std::size_t> parts_;
    RoomShadowMask mask_;
};
}
