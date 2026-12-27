// Title mesh subset of the retained GameGraphics homogeneous software
// rasterizer.
#include "pokepi_raster.h"
#include "room_shadows.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#if defined(_M_X64)
#include <emmintrin.h>
#endif
namespace dokodemo::gameplay {
namespace {
struct Screen {
    float x, y, z, invw, u, v;
    std::array<float, 4> color;
    std::array<float, 4> specular; // alpha stays zero
};

// The same sample can lie exactly on both triangles of a translucent quad.
// Resolve near-edge samples with the top-left rule. Both triangles take their
// edge vectors from the sample, so reversing the endpoints negates the cross
// product even when projected coordinates are fractional.
bool BoundaryWeights(const std::array<Screen,3>& p,int x,int y,bool reverse,float& a,float& b,float& c) {
    const double px=x+.5, py=y+.5;
    double sum=0;
    double weights[3];
    for(unsigned i=0;i<3;++i) {
        const auto& from=p[(i+(reverse?2:1))%3];
        const auto& to=p[(i+(reverse?1:2))%3];
        const auto cross=(from.x-px)*(to.y-py)-(from.y-py)*(to.x-px);
        if(cross<0 || (cross==0 && !(to.y<from.y || (to.y==from.y && to.x>from.x)))) return false;
        weights[i]=cross;
        sum+=cross;
    }
    if(sum<=0) return false;
    a=float(weights[0]/sum);
    b=float(weights[1]/sum);
    c=float(weights[2]/sum);
    return true;
}

// Title materials select linear filtering. Bilinear samples span adjacent
// texels across an edge only for the axes marked repeat in the DVS sampler.
struct FilterAxis {
    int a, b;
    float fraction;
};
FilterAxis Filter(float uv, unsigned size, bool repeat) {
    if (uv < 0.f || uv >= 1.f)
        uv = repeat ? uv - std::floor(uv) : std::clamp(uv, 0.f, 1.f);
    const float coord = uv * float(size) - .5f;
    // The only negative coordinates after normalization are in [-.5, 0).
    const int base = int(coord) - int(coord < 0.f);
    if (unsigned(base) < size - 1)
        return {base, base + 1, coord - float(base)};
    const auto index = [&](int i) {
        if (!repeat)
            return std::clamp(i, 0, int(size) - 1);
        if (i < 0)
            return int(size) - 1;
        return i == int(size) ? 0 : i;
    };
    return {index(base), index(base + 1), coord - float(base)};
}
#if defined(_M_X64)
// The four lanes stay in RGBA order. Use the same multiply and add order
// as the per-channel bilinear filter, including halfway cases.
__m128 Channels(int packed) {
    const auto zero = _mm_setzero_si128();
    const auto words = _mm_unpacklo_epi8(_mm_cvtsi32_si128(packed), zero);
    return _mm_cvtepi32_ps(_mm_unpacklo_epi16(words, zero));
}

__m128 Interpolate(__m128 a, __m128 b, float t) {
    return _mm_add_ps(a, _mm_mul_ps(_mm_set1_ps(t), _mm_sub_ps(b, a)));
}

// Each result is in [0,255]. Round as lround does, independent of the
// thread's rounding mode. Adding .5f first can change values just below .5.
__m128i RoundChannels(__m128 value) {
    const auto whole = _mm_cvttps_epi32(value);
    const auto fraction = _mm_sub_ps(value, _mm_cvtepi32_ps(whole));
    return _mm_sub_epi32(whole, _mm_castps_si128(_mm_cmpge_ps(fraction, _mm_set1_ps(.5f))));
}
#endif

uint32_t Sample(const PokepiTexture &texture, unsigned repeat_axes, float u, float v) {
    const auto x = Filter(u, texture.width, repeat_axes & 1);
    const auto y = Filter(v, texture.height, repeat_axes & 2);
    const auto ptr = [&](int row, int column) {
        return texture.pixels.data() + 4 * (size_t(row) * texture.width + column);
    };
    const auto a = ptr(y.a, x.a), b = ptr(y.a, x.b), c = ptr(y.b, x.a), d = ptr(y.b, x.b);
#if defined(_M_X64)
    const auto load = [](const uint8_t *pixel) {
        int packed;
        std::memcpy(&packed, pixel, sizeof(packed));
        return packed;
    };
    const int tl = load(a), tr = load(b), bl = load(c), br = load(d);
    if (((tl ^ tr) | (tl ^ bl) | (tl ^ br)) == 0) return uint32_t(tl);
    const auto top = Interpolate(Channels(tl), Channels(tr), x.fraction);
    const auto bottom = Interpolate(Channels(bl), Channels(br), x.fraction);
    const auto rgba = RoundChannels(Interpolate(top, bottom, y.fraction));
    const auto words = _mm_packs_epi32(rgba, rgba);
    return uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(words, words)));
#else
    uint32_t result = 0;
    for (unsigned j = 0; j < 4; ++j) {
        const float top = a[j] + x.fraction * (float(b[j]) - a[j]);
        const float bottom = c[j] + x.fraction * (float(d[j]) - c[j]);
        result |= uint32_t(std::lround(top + y.fraction * (bottom - top))) << (8 * j);
    }
    return result;
#endif
}

uint32_t Shade(const std::array<Screen, 3> &p, float a, float b, float c, float denominator,
               uint32_t texel, bool has_gloss) {
#if defined(_M_X64)
    const auto interpolate = [=](const auto &v0, const auto &v1, const auto &v2) {
        const auto x = _mm_mul_ps(_mm_set1_ps(a), _mm_loadu_ps(v0.data()));
        const auto y = _mm_mul_ps(_mm_set1_ps(b), _mm_loadu_ps(v1.data()));
        const auto z = _mm_mul_ps(_mm_set1_ps(c), _mm_loadu_ps(v2.data()));
        const auto sum = _mm_add_ps(_mm_add_ps(x, y), z);
        return _mm_min_ps(_mm_set1_ps(255.f), _mm_div_ps(sum, _mm_set1_ps(denominator)));
    };
    const auto base = RoundChannels(interpolate(p[0].color, p[1].color, p[2].color));
    const auto pixel = _mm_unpacklo_epi8(_mm_cvtsi32_si128(int(texel)), _mm_setzero_si128());
    // Divide the 8-bit product by 255 with rounding. At most 255*255 + 128
    // enters the shift and add, so even the intermediate sum fits in 16 bits.
    const auto product = _mm_mullo_epi16(_mm_packs_epi32(base, base), pixel);
    const auto biased = _mm_add_epi16(product, _mm_set1_epi16(128));
    const auto tint = _mm_srli_epi16(_mm_add_epi16(biased, _mm_srli_epi16(biased, 8)), 8);
    if (!has_gloss)
        return uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(tint, tint)));
    const auto gloss = _mm_cvttps_epi32(interpolate(p[0].specular, p[1].specular, p[2].specular));
    const auto lit = _mm_add_epi16(tint, _mm_packs_epi32(gloss, gloss));
    return uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(lit, lit)));
#else
    uint32_t color = 0;
    for (unsigned j = 0; j < 4; ++j) {
        const auto channel =
            (a * p[0].color[j] + b * p[1].color[j] + c * p[2].color[j]) / denominator;
        const auto value = uint32_t(std::lround((std::clamp)(channel, 0.0f, 255.0f)));

        const auto specular =
            j == 3 || !has_gloss
                ? 0u
                : uint32_t((std::min)(255.0f, (a * p[0].specular[j] + b * p[1].specular[j] +
                                             c * p[2].specular[j]) / denominator));
        color |= (std::min)(255u, (value * ((texel >> (8 * j)) & 255) + 127) / 255 + specular)
                 << (8 * j);
    }
    return color;
#endif
}
} // namespace
template<bool relight, bool reflection = false, bool depth_mask = false>
static bool RasterTriangle(const std::array<PokepiVertex, 3> &vertices, const PokepiTexture *texture,
                           unsigned repeat_axes, bool two_sided, std::vector<uint8_t> &vram, size_t offset,
                           const RoomShadowMask* mask, RoomBlendHistory* history, unsigned gain = 0, bool additive = false) {
    constexpr size_t surface = 512u * 272u * 4u;
    if (offset > surface || vram.size() < surface * 2 + surface / 2)
        return false;
    if (texture) {
        // Filter indexes the two adjacent texels with signed coordinates.
        constexpr float limit = float((std::numeric_limits<int>::max)());
        if (!texture->width || !texture->height || float(texture->width) >= limit ||
            float(texture->height) >= limit ||
            uint64_t(texture->width) * texture->height > texture->pixels.size() / 4)
            return false;
    }
    struct Vertex {
        std::array<float, 4> p, color;
        std::array<float, 3> specular;
        float u, v;
    };
    std::array<Vertex, 3> input;
    bool clipped = false, has_gloss = false;
    for (unsigned i = 0; i < vertices.size(); ++i) {
        const auto &v = vertices[i];
        for (auto x : v.clip)
            if (!std::isfinite(x) || std::abs(x) > 1e12f)
                return false;
        if (!std::isfinite(v.u) || !std::isfinite(v.v) || std::abs(v.u) > 1e8f || std::abs(v.v) > 1e8f)
            return false;
        for (auto channel : v.specular) {
            if (!std::isfinite(channel) || channel < 0.f)
                return false;
            has_gloss |= channel != 0.f;
        }
        const float w = v.clip[3];
        clipped |= w < .00001f || std::abs(v.clip[0]) > w || std::abs(v.clip[1]) > w || std::abs(v.clip[2]) > w;
        auto &p = input[i];
        p.p = v.clip;
        p.specular = v.specular;
        p.u = v.u;
        p.v = v.v;
        for (unsigned j = 0; j < 4; ++j)
            p.color[j] = float((v.color >> (8 * j)) & 255);
    }

    // A convex combination of transparent vertices cannot write depth. Keep
    // this after validation, including for faces entirely outside the viewport.
    if (((vertices[0].color | vertices[1].color | vertices[2].color) >> 24) == 0)
        return true;
    // Both clipping and perspective interpolation preserve a constant white
    // tint to the nearest byte. Nonzero gloss still requires interpolation.
    const bool untinted = !has_gloss &&
        (vertices[0].color & vertices[1].color & vertices[2].color) == 0xffffffffu;

    // Wholly visible faces need neither intersections nor temporary allocations.
    // For a cut face, preserve the original plane order and reuse both buffers.
    const Vertex *polygon = input.data();
    size_t count = input.size();
    std::vector<Vertex> work;
    if (clipped) {
        std::vector<Vertex> next;
        work.reserve(12);
        next.reserve(12);
        work.assign(input.begin(), input.end());
        for (unsigned plane = 0; plane < 7 && !work.empty(); ++plane) {
            const auto distance = [plane](const Vertex &v) {
                if (plane == 6)
                    return v.p[3] - 0.00001f;
                return v.p[3] + ((plane & 1) ? -v.p[plane / 2] : v.p[plane / 2]);
            };
            next.clear();
            auto a = work.back();
            float da = distance(a);
            for (const auto &b : work) {
                const auto db = distance(b);
                if ((da >= 0) != (db >= 0)) {
                    // Adjacent faces traverse their common edge in opposite
                    // directions. Always cut from the inside endpoint so both
                    // faces receive the same boundary vertex after rounding.
                    const Vertex& in  = da>=0 ? a : b;
                    const Vertex& out = da>=0 ? b : a;
                    const auto t = da>=0 ? da/(da-db) : db/(db-da);
                    Vertex cut{};
                    for (unsigned j = 0; j < 4; ++j) {
                        cut.p[j] = in.p[j] + (out.p[j] - in.p[j]) * t;
                        cut.color[j] = in.color[j] + (out.color[j] - in.color[j]) * t;
                    }
                    for (unsigned j = 0; j < 3; ++j)
                        cut.specular[j] = in.specular[j] + (out.specular[j] - in.specular[j]) * t;
                    cut.u = in.u + (out.u - in.u) * t;
                    cut.v = in.v + (out.v - in.v) * t;
                    next.push_back(cut);
                }
                if (db >= 0)
                    next.push_back(b);
                a = b;
                da = db;
            }
            work.swap(next);
        }
        if (work.size() < 3)
            return true;
        polygon = work.data();
        count = work.size();
    }
    const auto screen = [](const Vertex &v) {
        const auto inv = 1 / v.p[3];
        Screen s{};
        s.x = (v.p[0] * inv + 1) * float(480) * .5f;
        s.y = (1 - v.p[1] * inv) * float(272) * .5f;
        s.z = v.p[2] * inv;
        s.invw = inv;
        s.u = v.u * inv;
        s.v = v.v * inv;
        for (unsigned j = 0; j < 4; ++j)
            s.color[j] = v.color[j] * inv;
        for (unsigned j = 0; j < 3; ++j)
            s.specular[j] = v.specular[j] * inv;
        return s;
    };
    const auto edge = [](const Screen &a, const Screen &b, float x, float y) {
        return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
    };
    for (size_t fan = 2; fan < count; ++fan) {
        std::array<Screen, 3> p{{screen(polygon[0]), screen(polygon[fan - 1]), screen(polygon[fan])}};
        const auto area = edge(p[0], p[1], p[2].x, p[2].y);
        if (std::abs(area) < .00001f)
            continue;
        if (!two_sided && area >= 0)
            continue;

        const auto left = (std::max)(0, int(std::floor((std::min)({p[0].x, p[1].x, p[2].x}))));
        const auto top = (std::max)(0, int(std::floor((std::min)({p[0].y, p[1].y, p[2].y}))));
        const auto right = (std::min)(int(480), int(std::ceil((std::max)({p[0].x, p[1].x, p[2].x}))));
        const auto bottom = (std::min)(int(272), int(std::ceil((std::max)({p[0].y, p[1].y, p[2].y}))));
        // Bound rounding in the two edge products and the third weight
        // derived by subtraction. Only the fringe needs a precise edge test.
        const auto fringe=16.f*std::numeric_limits<float>::epsilon()*
                          float((right-left)*(bottom-top))/std::abs(area);
        for (int y = top; y < bottom; ++y) {
            int start = left, end = right;
            if constexpr (relight) {
                start = (std::max)(start,mask->rows[y].left);
                end = (std::min)(end,mask->rows[y].right);
            }
            if (start >= end) continue;
            const auto fragment = [&](int x, float a, float b, float c, float least) {
                if (least <= fringe && !BoundaryWeights(p,x,y,area<0,a,b,c)) return;
                const auto z = (std::clamp)(a * p[0].z + b * p[1].z + c * p[2].z, -1.0f, 1.0f);
                // The depth range is non-negative. Test the fractional part
                // directly so 0.49999997f cannot round up.
                const float exact = (1 - z) * .5f * 65535;
                const auto whole = int(exact);
                const auto depth = uint16_t(whole + (exact - float(whole) >= .5f));
                const size_t pixel = size_t(y) * 512 + x;
                auto *zp = vram.data() + 2 * 512 * 272 * 4 + 2 * pixel;
                uint16_t previous;
                std::memcpy(&previous, zp, sizeof(previous));
                // Rejected fragments never sample textures. A fully transparent
                // foreground still leaves the depth surface untouched.
                if constexpr ((relight || reflection) && !depth_mask) {
                    if (depth != previous || (relight && !previous)) return;
                } else if (depth < previous) return;
                const auto denominator = a * p[0].invw + b * p[1].invw + c * p[2].invw;
                if (denominator <= 0) return;
                uint32_t texel = 0xFFFFFFFF;
                if (texture) {
                    auto u = (a * p[0].u + b * p[1].u + c * p[2].u) / denominator;
                    auto v = (a * p[0].v + b * p[1].v + c * p[2].v) / denominator;
                    texel = Sample(*texture, repeat_axes, u, v);
                    if constexpr (!reflection) {
                        if constexpr (relight && !depth_mask) {
                            if ((texel >> 24) != 255) return;
                        } else if (!(texel >> 24)) return;
                    }
                }
                const auto color = untinted ? texel : Shade(p, a, b, c, denominator, texel, has_gloss);
                if constexpr (reflection) {
                    if (history) history->fragments.push_back({uint32_t(pixel),color,depth,uint8_t(gain),false});
                    // GE DF0000AA adds the fixed-weight reflection to the
                    // previous colour. The base pass owns depth and alpha.
                    auto *dst = vram.data() + offset + 4 * pixel;
                    for (unsigned j = 0; j < 3; ++j) {
                        const unsigned source = (color >> (8 * j)) & 255;
                        dst[j] = uint8_t((std::min)(255u, dst[j] + (source * gain + 127) / 255));
                    }
                    return;
                }
                const unsigned alpha = color >> 24;
                // A blended fragment has already been composited with the
                // background. Never blend that result with itself.
                if constexpr (relight && !depth_mask)
                    if (alpha != 255) return;
                if (alpha) {
                    // 8D308 selects SRC_ALPHA + FIX(1) for bit 0x20 in the
                    // blended pass. E7000001 masks writes only, not the Z test.
                    if constexpr (depth_mask) {
                        if (additive) {
                            if (history) history->fragments.push_back({uint32_t(pixel),color,depth,uint8_t(alpha),false});
                            auto *dst = vram.data() + offset + 4 * pixel;
                            for (unsigned j = 0; j < 3; ++j) {
                                const unsigned source = (color >> (8 * j)) & 255;
                                dst[j] = uint8_t((std::min)(255u, dst[j] + (source * alpha + 127) / 255));
                            }
                            return;
                        }
                    }
                    if (history) history->fragments.push_back({uint32_t(pixel),color,depth,0,!relight && !depth_mask});
                    auto *dst = vram.data() + offset + 4 * pixel;
                    // Keep the destination alpha for both opaque and blended fragments.
                    if (alpha == 255) {
                        dst[0] = uint8_t(color);
                        dst[1] = uint8_t(color >> 8);
                        dst[2] = uint8_t(color >> 16);
                    } else {
                        for (unsigned j = 0; j < 3; ++j) {
                            const unsigned source = (color >> (8 * j)) & 255;
                            dst[j] = uint8_t((source * alpha + dst[j] * (255 - alpha) + 127) / 255);
                        }
                    }
                    if constexpr (!relight && !depth_mask) std::memcpy(zp, &depth, sizeof(depth));
                }
            };
            const float py = float(y) + .5f;
            int x = start;
#if defined(_M_X64)
            // Evaluate four independent sample centers. Keep direct division and
            // the scalar operation order so a seam never drifts along the row.
            // A sparse shadow stencil is cheaper to test before doing any math.
            if constexpr (!relight) {
                const auto weights = [&](const Screen &from, const Screen &to, __m128 px) {
                    const auto row = _mm_set1_ps((to.x - from.x) * (py - from.y));
                    const auto dx = _mm_sub_ps(px, _mm_set1_ps(from.x));
                    const auto cross = _mm_sub_ps(row, _mm_mul_ps(_mm_set1_ps(to.y - from.y), dx));
                    return _mm_div_ps(cross, _mm_set1_ps(area));
                };
                for (; x + 4 <= end; x += 4) {
                    const auto px = _mm_add_ps(_mm_set1_ps(float(x)), _mm_setr_ps(.5f, 1.5f, 2.5f, 3.5f));
                    const auto a = weights(p[1], p[2], px);
                    const auto b = weights(p[2], p[0], px);
                    const auto c = _mm_sub_ps(_mm_sub_ps(_mm_set1_ps(1.f), a), b);
                    const auto least = _mm_min_ps(_mm_min_ps(a, b), c);
                    const int covered = _mm_movemask_ps(_mm_cmpge_ps(least, _mm_set1_ps(-fringe)));
                    if (!covered) continue;
                    alignas(16) float av[4], bv[4], cv[4], low[4];
                    _mm_store_ps(av, a);
                    _mm_store_ps(bv, b);
                    _mm_store_ps(cv, c);
                    _mm_store_ps(low, least);
                    for (int lane = 0; lane < 4; ++lane)
                        if (covered & (1 << lane))
                            fragment(x + lane, av[lane], bv[lane], cv[lane], low[lane]);
                }
            }
#endif
            for (; x < end; ++x) {
                if constexpr (relight)
                    if (!mask->stencil[y*512+x]) continue;
                const auto a = edge(p[1], p[2], float(x) + .5f, py) / area;
                const auto b = edge(p[2], p[0], float(x) + .5f, py) / area;
                const auto c = 1 - a - b;
                const auto least = (std::min)((std::min)(a,b),c);
                if (least >= -fringe) fragment(x,a,b,c,least);
            }
        }
    }
    return true;
}
// 8DE38 and 8F000 append to the selected list. Equal layers keep the
// submission order, including a node's environment pass.
bool RoomDrawQueue::Draw(std::vector<uint8_t>& vram, size_t offset, RoomBlendHistory* history, int through,
                         const RoomShadowMask* mask) {
    if (mask && mask->stencil.size()<512*272) return false;
    if (batches.size()>1)
        std::stable_sort(batches.begin(),batches.end(),
            [](const Batch& a,const Batch& b) { return a.layer<b.layer; });
    auto next=batches.begin();
    for (;next!=batches.end() && next->layer<=through;++next) {
        const auto& b=*next;
        const auto draw=mask ? (b.blend ? RasterTriangle<true,false,true> : RasterTriangle<true>) :
                               (b.blend ? RasterTriangle<false,false,true> : RasterTriangle<false>);
        for (const auto& f:b.faces)
            if (!draw({{b.vertices.at(f[0]),b.vertices.at(f[1]),b.vertices.at(f[2])}},
                      b.texture,b.repeat_axes,b.two_sided,vram,offset,mask,history,0,b.additive))
                return false;
        if (!b.environment) continue;
        const auto env=mask ? (b.blend ? RasterTriangle<true,true,true> : RasterTriangle<true,true>) :
                              (b.blend ? RasterTriangle<false,true,true> : RasterTriangle<false,true>);
        for (const auto& f:b.faces)
            if (!env({{b.reflections.at(f[0]),b.reflections.at(f[1]),b.reflections.at(f[2])}},
                     b.environment,b.reflection_axes,b.two_sided,vram,offset,mask,history,b.gain,false))
                return false;
    }
    batches.erase(batches.begin(),next);
    return true;
}
bool DrawPokepiTriangle(const std::array<PokepiVertex, 3> &vertices, const PokepiTexture *texture,
                        unsigned repeat_axes, bool two_sided, std::vector<uint8_t> &vram, size_t offset,
                        const RoomShadowMask* mask,RoomBlendHistory* history) {
    if (!mask) return RasterTriangle<false>(vertices,texture,repeat_axes,two_sided,vram,offset,nullptr,history);
    if (mask->stencil.size() < 512*272) return false;
    return RasterTriangle<true>(vertices,texture,repeat_axes,two_sided,vram,offset,mask,history);
}
bool DrawPokepiReflection(const std::array<PokepiVertex, 3> &vertices, const PokepiTexture &texture,
                          unsigned repeat_axes, unsigned gain, bool two_sided,
                          std::vector<uint8_t> &vram, size_t offset, const RoomShadowMask* mask,RoomBlendHistory* history) {
    if (gain > 255) return false;
    if (!gain) return true;
    if (!mask) return RasterTriangle<false,true>(vertices,&texture,repeat_axes,two_sided,vram,offset,nullptr,history,gain);
    if (mask->stencil.size() < 512*272) return false;
    return RasterTriangle<true,true>(vertices,&texture,repeat_axes,two_sided,vram,offset,mask,history,gain);
}
} // namespace dokodemo::gameplay
