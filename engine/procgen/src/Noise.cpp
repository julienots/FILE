#include "agr/procgen/Noise.hpp"

#include <algorithm>
#include <cmath>

namespace agr::procgen {

void Random::reseed(u64 seed, u64 stream) {
    m_state = 0;
    m_inc = (stream << 1u) | 1u;
    next();
    m_state += seed;
    next();
}

u32 Random::next() {
    const u64 old = m_state;
    m_state = old * 6364136223846793005ull + m_inc;
    const u32 xorshifted = static_cast<u32>(((old >> 18u) ^ old) >> 27u);
    const u32 rot = static_cast<u32>(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
}

i32 Random::rangeInt(i32 lo, i32 hi) {
    if (hi <= lo) return lo;
    const u64 span = static_cast<u64>(static_cast<i64>(hi) - lo + 1);
    return static_cast<i32>(lo + static_cast<i64>((static_cast<u64>(next()) * span) >> 32));
}

u32 hash32(u32 seed, i32 x, i32 y, i32 z) {
    u32 h = seed * 0x9E3779B1u;
    h ^= static_cast<u32>(x) * 0x85EBCA77u;
    h = (h << 13) | (h >> 19);
    h ^= static_cast<u32>(y) * 0xC2B2AE3Du;
    h = (h << 17) | (h >> 15);
    h ^= static_cast<u32>(z) * 0x27D4EB2Fu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

namespace {

inline float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

inline float grad2(u8 h, float x, float y) {
    // 8 directions (unit-ish), Perlin's improved set projected on 2D.
    switch (h & 7u) {
        case 0: return x + y;
        case 1: return -x + y;
        case 2: return x - y;
        case 3: return -x - y;
        case 4: return x;
        case 5: return -x;
        case 6: return y;
        default: return -y;
    }
}

inline float grad3(u8 h, float x, float y, float z) {
    const u8 k = h & 15u;
    const float u = k < 8 ? x : y;
    const float v = k < 4 ? y : (k == 12 || k == 14 ? x : z);
    return ((k & 1u) ? -u : u) + ((k & 2u) ? -v : v);
}

inline i32 fastFloor(float v) {
    const i32 i = static_cast<i32>(v);
    return v < static_cast<float>(i) ? i - 1 : i;
}

} // namespace

void Noise::setSeed(u32 seed) {
    m_seed = seed;
    std::array<u8, 256> p{};
    for (u32 i = 0; i < 256; ++i) p[i] = static_cast<u8>(i);
    Random rng(seed, 0x5EEDu);
    for (u32 i = 255; i > 0; --i) std::swap(p[i], p[static_cast<u32>(rng.rangeInt(0, static_cast<i32>(i)))]);
    for (u32 i = 0; i < 512; ++i) m_perm[i] = p[i & 255u];
}

float Noise::perlin(float x, float y) const {
    const i32 xi0 = fastFloor(x), yi0 = fastFloor(y);
    const float xf = x - static_cast<float>(xi0), yf = y - static_cast<float>(yi0);
    const u32 X = static_cast<u32>(xi0) & 255u, Y = static_cast<u32>(yi0) & 255u;
    const u8 aa = m_perm[m_perm[X] + Y], ab = m_perm[m_perm[X] + Y + 1];
    const u8 ba = m_perm[m_perm[X + 1] + Y], bb = m_perm[m_perm[X + 1] + Y + 1];
    const float u = fade(xf), v = fade(yf);
    const float x1 = lerpf(grad2(aa, xf, yf), grad2(ba, xf - 1.0f, yf), u);
    const float x2 = lerpf(grad2(ab, xf, yf - 1.0f), grad2(bb, xf - 1.0f, yf - 1.0f), u);
    return std::clamp(lerpf(x1, x2, v), -1.0f, 1.0f);
}

float Noise::perlin(float x, float y, float z) const {
    const i32 xi0 = fastFloor(x), yi0 = fastFloor(y), zi0 = fastFloor(z);
    const float xf = x - static_cast<float>(xi0), yf = y - static_cast<float>(yi0), zf = z - static_cast<float>(zi0);
    const u32 X = static_cast<u32>(xi0) & 255u, Y = static_cast<u32>(yi0) & 255u, Z = static_cast<u32>(zi0) & 255u;
    const u32 A = m_perm[X] + Y, AA = m_perm[A] + Z, AB = m_perm[A + 1] + Z;
    const u32 B = m_perm[X + 1] + Y, BA = m_perm[B] + Z, BB = m_perm[B + 1] + Z;
    const float u = fade(xf), v = fade(yf), w = fade(zf);
    const float r = lerpf(lerpf(lerpf(grad3(m_perm[AA], xf, yf, zf), grad3(m_perm[BA], xf - 1, yf, zf), u),
                                lerpf(grad3(m_perm[AB], xf, yf - 1, zf), grad3(m_perm[BB], xf - 1, yf - 1, zf), u), v),
                          lerpf(lerpf(grad3(m_perm[AA + 1], xf, yf, zf - 1), grad3(m_perm[BA + 1], xf - 1, yf, zf - 1), u),
                                lerpf(grad3(m_perm[AB + 1], xf, yf - 1, zf - 1), grad3(m_perm[BB + 1], xf - 1, yf - 1, zf - 1), u), v),
                          w);
    return std::clamp(r, -1.0f, 1.0f);
}

float Noise::fbm(float x, float y, const FractalSettings& f) const {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f, fx = x, fy = y;
    const i32 oct = std::clamp(f.octaves, 1, 16);
    for (i32 i = 0; i < oct; ++i) {
        // Offset each octave so the lattice zeros of successive octaves do not line up.
        sum += perlin(fx + static_cast<float>(i) * 17.13f, fy - static_cast<float>(i) * 9.71f) * amp;
        norm += amp;
        amp *= f.gain;
        fx *= f.lacunarity;
        fy *= f.lacunarity;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

float Noise::fbm(float x, float y, float z, const FractalSettings& f) const {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f, fx = x, fy = y, fz = z;
    const i32 oct = std::clamp(f.octaves, 1, 16);
    for (i32 i = 0; i < oct; ++i) {
        sum += perlin(fx + static_cast<float>(i) * 17.13f, fy, fz - static_cast<float>(i) * 9.71f) * amp;
        norm += amp;
        amp *= f.gain;
        fx *= f.lacunarity;
        fy *= f.lacunarity;
        fz *= f.lacunarity;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}

float Noise::ridged(float x, float y, const FractalSettings& f) const {
    // Musgrave's ridged multifractal: each octave is weighted by the previous one, so crests
    // stay sharp and valleys smooth.
    float sum = 0.0f, amp = 1.0f, norm = 0.0f, weight = 1.0f, fx = x, fy = y;
    const i32 oct = std::clamp(f.octaves, 1, 16);
    for (i32 i = 0; i < oct; ++i) {
        float n = 1.0f - std::fabs(perlin(fx + static_cast<float>(i) * 31.7f, fy + static_cast<float>(i) * 11.3f));
        n *= n;
        n *= weight;
        weight = std::clamp(n * 2.0f, 0.0f, 1.0f);
        sum += n * amp;
        norm += amp;
        amp *= f.gain;
        fx *= f.lacunarity;
        fy *= f.lacunarity;
    }
    return norm > 0.0f ? std::clamp(sum / norm, 0.0f, 1.0f) : 0.0f;
}

float Noise::billow(float x, float y, const FractalSettings& f) const {
    float sum = 0.0f, amp = 1.0f, norm = 0.0f, fx = x, fy = y;
    const i32 oct = std::clamp(f.octaves, 1, 16);
    for (i32 i = 0; i < oct; ++i) {
        sum += std::fabs(perlin(fx - static_cast<float>(i) * 5.3f, fy + static_cast<float>(i) * 23.9f)) * amp;
        norm += amp;
        amp *= f.gain;
        fx *= f.lacunarity;
        fy *= f.lacunarity;
    }
    return norm > 0.0f ? std::clamp(sum / norm * 1.6f, 0.0f, 1.0f) : 0.0f;
}

Noise::Cell Noise::cellular(float x, float y) const {
    const i32 cx = fastFloor(x), cy = fastFloor(y);
    Cell out;
    out.f1 = out.f2 = 1e9f;
    for (i32 dy = -1; dy <= 1; ++dy)
        for (i32 dx = -1; dx <= 1; ++dx) {
            const i32 gx = cx + dx, gy = cy + dy;
            const u32 h = hash32(m_seed, gx, gy);
            const float px = static_cast<float>(gx) + static_cast<float>(h & 0xFFFFu) / 65536.0f;
            const float py = static_cast<float>(gy) + static_cast<float>(h >> 16) / 65536.0f;
            const float d = std::sqrt((px - x) * (px - x) + (py - y) * (py - y));
            if (d < out.f1) {
                out.f2 = out.f1;
                out.f1 = d;
                out.id = hash32(m_seed ^ 0xA5A5A5A5u, gx, gy);
            } else if (d < out.f2) {
                out.f2 = d;
            }
        }
    return out;
}

math::Vec2 Noise::warp(float x, float y, float strength, const FractalSettings& f) const {
    const float wx = fbm(x + 37.2f, y + 91.7f, f), wy = fbm(x - 63.1f, y + 12.4f, f);
    return {x + wx * strength, y + wy * strength};
}

} // namespace agr::procgen
