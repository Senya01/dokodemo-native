#include "room_shadows.h"
#include "post_profile_mesh.h"
#include "model_formats.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace dokodemo::gameplay {
namespace {
using Point = RoomShadows::Point;
using Vector = std::array<float,3>;
constexpr std::size_t pitch = 512, height = 272, surface = pitch * height;
Point Project(const RoomShadows::Matrix& view, const Point& p) {
    Point out{};
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col)
            out[row] += view[col * 4 + row] * p[col];
    return out;
}
bool Valid(const Point& p) {
    for (auto v : p)
        if (!std::isfinite(v) || std::abs(v) > 1e12f) return false;
    return true;
}
bool Lit(const Point& p, const Point& q, const Point& r, const Vector& light) {
    const Vector u{q[0]-p[0], q[1]-p[1], q[2]-p[2]};
    const Vector v{r[0]-p[0], r[1]-p[1], r[2]-p[2]};
    return (u[1]*v[2]-u[2]*v[1])*(light[0]-p[0]) +
           (u[2]*v[0]-u[0]*v[2])*(light[1]-p[1]) +
           (u[0]*v[1]-u[1]*v[0])*(light[2]-p[2]) > 0;
}
Point Extrude(Point p, const Vector& light) {
    const Vector d{p[0]-light[0],p[1]-light[1],p[2]-light[2]};
    const float length = std::sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
    if (length > 0)
        for (unsigned j = 0; j < 3; ++j) p[j] += d[j] * (3000.f / length);
    return p;
}

// A silhouette edge and its two extruded endpoints are coplanar. Clip
// their boundary before projection so the near plane cannot flip a side.
struct Polygon {
    std::array<Point,12> points;
    unsigned count = 0;
    bool Push(const Point& p) {
        if (count == points.size()) return false;
        points[count++] = p;
        return true;
    }
};
bool Clip(const std::array<Point,4>& side, Polygon& polygon) {
    for (const auto& p : side) polygon.Push(p);
    Polygon scratch;
    auto* input = &polygon;
    auto* output = &scratch;
    for (int plane = -1; plane < 6; ++plane) {
        const auto distance = [plane](const Point& p) {
            if (plane < 0) return p[3] - .00001f;
            return p[3] + ((plane & 1) ? -p[plane/2] : p[plane/2]);
        };
        bool inside = true;
        for (unsigned j = 0; j < input->count && inside; ++j)
            inside = distance(input->points[j]) >= 0;
        if (inside) continue;
        output->count = 0;
        Point a = input->points[input->count-1];
        float da = distance(a);
        for (unsigned j = 0; j < input->count; ++j) {
            const Point& b = input->points[j];
            const float db = distance(b);
            if ((da >= 0) != (db >= 0)) {
                Point cut;
                // Pick the same endpoint order for a shared edge in either winding.
                for (unsigned k = 0; k < 4; ++k)
                    cut[k] = (da*b[k] - db*a[k]) / (da-db);
                if (!output->Push(cut)) return false;
            }
            if (db >= 0 && !output->Push(b)) return false;
            a = b;
            da = db;
        }
        if (output->count < 3) return false;
        std::swap(input, output);
    }
    if (input != &polygon) {
        polygon.count = input->count;
        std::copy_n(input->points.begin(), input->count, polygon.points.begin());
    }
    return true;
}

void DrawSide(const std::array<Point,4>& side, const std::uint8_t* depths, bool increment,
              RoomShadowMask& mask) {
    Polygon poly;
    if (!Clip(side,poly)) return;
    auto& p = poly.points;
    float ymin = 272, ymax = 0;
    for (unsigned i = 0; i < poly.count; ++i) {
        auto& v = p[i];
        if (v[3] <= 0) return;
        const float inv = 1 / v[3];
        v[0] = (1 + v[0]*inv)*240;
        v[1] = (1 - v[1]*inv)*136;
        v[2] *= inv;
        ymin = (std::min)(ymin,v[1]);
        ymax = (std::max)(ymax,v[1]);
    }
    float area = 0;
    for (unsigned k = 2; k < poly.count; ++k)
        area += (p[k-1][0]-p[0][0])*(p[k][1]-p[0][1]) -
                (p[k-1][1]-p[0][1])*(p[k][0]-p[0][0]);
    if (std::abs(area) < .00001f || (area < 0) != increment) return;
    const auto boundary = [](float x, float limit) {
        return int(std::ceil((std::clamp)(x,0.f,limit) - .5f));
    };
    const int top = boundary(ymin,272), bottom = boundary(ymax,272);
    for (int y = top; y < bottom; ++y) {
        const float py = y + .5f;
        float lx = 481, rx = -1, lz = 0, rz = 0;
        for (unsigned i = 0, j = poly.count-1; i < poly.count; j = i++) {
            const Point& a = p[j][1] <= p[i][1] ? p[j] : p[i];
            const Point& b = p[j][1] <= p[i][1] ? p[i] : p[j];
            if (py < a[1] || py >= b[1]) continue;
            const auto t = (py - a[1]) / (b[1] - a[1]);
            const auto x = a[0] + (b[0]-a[0])*t;
            const auto z = a[2] + (b[2]-a[2])*t;
            if (x < lx) { lx = x; lz = z; }
            if (x > rx) { rx = x; rz = z; }
        }
        const int left = boundary(lx,480), right = boundary(rx,480);
        if (left >= right) continue;
        const float dz = (rz-lz)/(rx-lx);
        auto& span = mask.rows[y];
        for (int x = left; x < right; ++x) {
            const auto pixel = y*pitch + x;
            std::uint16_t depth;
            std::memcpy(&depth, depths + 2*pixel, 2);
            if (!depth) continue;
            const auto z = (std::clamp)(lz + (x+.5f-lx)*dz,-1.f,1.f);
            if ((1-z) * 32767.5f < float(depth) - .5f) continue;
            auto& stencil = mask.stencil[pixel];
            if (increment) {
                if (stencil < 255) ++stencil;
                span.left = (std::min)(span.left,x);
                span.right = (std::max)(span.right,x+1);
            } else if (stencil) --stencil;
        }
    }
}
} // namespace

bool RoomShadows::Begin(const RoomLighting& room) {
    collecting_ = resolving_ = false;
    sides_.clear();
    parts_.clear();
    // BOOT 83A4C selects the first enabled light with bit zero at +20C.
    for (std::size_t i = 0; i < 4 && i < room.points.size(); ++i) {
        const auto& light = room.points[i];
        if (!light.casts_shadow) continue;
        if (*std::max_element(light.color.begin(),light.color.end()) <= 0) break;
        light_ = light.position;
        light_index_ = i;
        collecting_ = true;
        break;
    }
    return collecting_;
}

bool RoomShadows::Cast(const model::Geometry& mesh, const std::vector<Point>& points, const Matrix& view) {
    if (!collecting_) return false;
    if (mesh.secondaryTriangleRecords.empty()) return true;
    const auto vertex = [&](int index) { return index >= 0 && std::size_t(index) < points.size(); };
    std::vector<std::uint8_t> lit;
    lit.reserve(mesh.triangleRecords.size());
    for (const auto& face : mesh.triangleRecords) {
        if (!vertex(face[0]) || !vertex(face[1]) || !vertex(face[2])) return false;
        lit.push_back(Lit(points[face[0]],points[face[1]],points[face[2]],light_));
    }
    const auto face = [&](int index) { return index == -1 || (index >= 0 && std::size_t(index) < lit.size()); };
    for (const auto& edge : mesh.secondaryTriangleRecords) {
        // Each edge names both incident faces. -1 is the exterior of an open mesh.
        auto [a,b,i,j] = edge;
        if (!vertex(a) || !vertex(b) || !face(i) || !face(j)) return false;
        const bool front = i >= 0 && lit[i];
        const bool back = j >= 0 && lit[j];
        if (front == back) continue;
        if (front) std::swap(a,b);
        const auto& p = points[a];
        const auto& q = points[b];
        Side side{{Project(view,p), Project(view,q),
                   Project(view,Extrude(q,light_)), Project(view,Extrude(p,light_))}};
        for (const auto& v : side.corners) if (!Valid(v)) return false;
        sides_.push_back(side);
    }
    if (!sides_.empty() && (parts_.empty() || parts_.back() != sides_.size()))
        parts_.push_back(sides_.size());
    return true;
}

bool RoomShadows::Resolve(const std::vector<std::uint8_t>& vram, RoomLighting& lighting) {
    if (!collecting_) return false;
    collecting_ = false;
    if (sides_.empty() || vram.size() < 10*surface || light_index_ >= lighting.points.size()) return false;
    mask_.stencil.assign(surface,0);
    mask_.rows.fill({});
    const auto* depths = vram.data() + 8*surface;
    std::size_t first = 0;
    for (auto last : parts_) {
        // Front and back strips use saturating increment and decrement per node.
        for (bool increment : {true,false})
            for (auto n = first; n < last; ++n)
                DrawSide(sides_[n].corners,depths,increment,mask_);
        first = last;
    }
    for (std::size_t y = 0; y < height; ++y) {
        auto& row = mask_.rows[y];
        const auto* line = mask_.stencil.data()+pitch*y;
        while (row.left < row.right && !line[row.left]) ++row.left;
        while (row.right > row.left && !line[row.right-1]) --row.right;
        if (row.left < row.right) resolving_ = true;
    }
    if (resolving_) lighting.points.erase(lighting.points.begin()+light_index_);
    return resolving_;
}
} // namespace dokodemo::gameplay
