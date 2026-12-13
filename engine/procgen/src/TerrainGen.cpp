#include "agr/procgen/TerrainGen.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "agr/procgen/Noise.hpp"

namespace agr::procgen {

namespace {

constexpr float kDegToRad = 0.017453292f;

float smoothstep(float a, float b, float x) {
    if (b <= a) return x < a ? 0.0f : 1.0f;
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// Bilinear height and gradient of a field at a fractional cell position (x, y in vertices).
struct HG {
    float height, gx, gy;
};
HG heightAndGradient(const std::vector<float>& h, u32 n, float x, float y) {
    const i32 ix = std::clamp(static_cast<i32>(x), 0, static_cast<i32>(n) - 2);
    const i32 iy = std::clamp(static_cast<i32>(y), 0, static_cast<i32>(n) - 2);
    const float u = x - static_cast<float>(ix), v = y - static_cast<float>(iy);
    const usize i = static_cast<usize>(iy) * n + static_cast<usize>(ix);
    const float nw = h[i], ne = h[i + 1], sw = h[i + n], se = h[i + n + 1];
    return {nw * (1 - u) * (1 - v) + ne * u * (1 - v) + sw * (1 - u) * v + se * u * v,
            (ne - nw) * (1 - v) + (se - sw) * v, (sw - nw) * (1 - u) + (se - ne) * u};
}

} // namespace

std::string_view terrainPresetName(TerrainPreset p) {
    switch (p) {
        case TerrainPreset::Plains: return "Plaines";
        case TerrainPreset::Hills: return "Collines";
        case TerrainPreset::Mountains: return "Montagnes";
        case TerrainPreset::Island: return "Île";
        case TerrainPreset::Canyons: return "Canyons";
        case TerrainPreset::Dunes: return "Dunes";
        case TerrainPreset::Custom: return "Personnalisé";
    }
    return "?";
}

TerrainGenSettings terrainPresetSettings(TerrainPreset preset, u32 seed) {
    TerrainGenSettings s;
    s.seed = seed;
    s.preset = preset;
    switch (preset) {
        case TerrainPreset::Plains:
            s.amplitude = 3.0f, s.featureSize = 96.0f, s.octaves = 5, s.gain = 0.45f, s.warp = 0.3f, s.exponent = 1.4f;
            s.hydraulic.droplets = 15000, s.thermalIterations = 2;
            break;
        case TerrainPreset::Hills:
            s.amplitude = 12.0f, s.featureSize = 48.0f, s.octaves = 6, s.billow = 0.35f, s.warp = 0.35f, s.exponent = 1.2f;
            s.hydraulic.droplets = 40000, s.thermalIterations = 4;
            break;
        case TerrainPreset::Mountains:
            s.amplitude = 38.0f, s.featureSize = 64.0f, s.octaves = 7, s.ridged = 0.8f, s.warp = 0.25f, s.exponent = 1.6f;
            s.hydraulic.droplets = 90000, s.thermalIterations = 6, s.talusDegrees = 42.0f, s.rockSlopeDegrees = 32.0f;
            break;
        case TerrainPreset::Island:
            s.amplitude = 16.0f, s.featureSize = 40.0f, s.octaves = 6, s.ridged = 0.35f, s.warp = 0.4f, s.islandFalloff = 1.0f;
            s.exponent = 1.3f, s.sandHeight = 0.16f, s.hydraulic.droplets = 50000, s.thermalIterations = 4;
            break;
        case TerrainPreset::Canyons:
            s.amplitude = 22.0f, s.featureSize = 56.0f, s.octaves = 6, s.ridged = 1.0f, s.warp = 0.5f, s.terraces = 5;
            s.terraceSharpness = 0.75f, s.exponent = 0.8f, s.hydraulic.droplets = 30000, s.thermalIterations = 2;
            s.rockSlopeDegrees = 28.0f, s.sandHeight = 0.12f;
            break;
        case TerrainPreset::Dunes:
            s.amplitude = 7.0f, s.featureSize = 28.0f, s.octaves = 4, s.gain = 0.4f, s.billow = 1.0f, s.warp = 0.6f;
            s.exponent = 1.0f, s.thermalIterations = 10, s.talusDegrees = 33.0f, s.sandHeight = 2.0f;  // all sand
            break;
        case TerrainPreset::Custom: break;
    }
    return s;
}

void erodeHydraulic(std::vector<float>& heights, u32 n, float spacing, const HydraulicErosionSettings& s, u32 seed) {
    if (n < 4 || s.droplets == 0 || heights.size() != static_cast<usize>(n) * n || spacing <= 0.0f) return;
    // Work in cell units so slopes are true slopes whatever the spacing.
    const float inv = 1.0f / spacing;
    for (float& v : heights) v *= inv;
    // Brush: weights decreasing with the distance, normalized.
    const i32 r = std::clamp(s.radius, 1, 8);
    struct Tap {
        i32 dx, dy;
        float w;
    };
    std::vector<Tap> brush;
    float wsum = 0.0f;
    for (i32 dy = -r; dy <= r; ++dy)
        for (i32 dx = -r; dx <= r; ++dx) {
            const float d = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            if (d <= static_cast<float>(r)) {
                const float w = 1.0f - d / static_cast<float>(r) + 1e-3f;
                brush.push_back({dx, dy, w});
                wsum += w;
            }
        }
    for (Tap& t : brush) t.w /= wsum;
    const u32 total = static_cast<u32>(static_cast<u64>(s.droplets) * n * n / (128ull * 128ull));
    Random rng(seed, 0xE40D);
    const float lim = static_cast<float>(n) - 1.001f;
    for (u32 d = 0; d < total; ++d) {
        float px = rng.range(0.0f, lim), py = rng.range(0.0f, lim);
        float dx = 0.0f, dy = 0.0f, speed = 1.0f, water = 1.0f, sediment = 0.0f;
        for (i32 step = 0; step < s.maxLifetime; ++step) {
            const i32 ix = static_cast<i32>(px), iy = static_cast<i32>(py);
            const float ox = px - static_cast<float>(ix), oy = py - static_cast<float>(iy);
            const HG hg = heightAndGradient(heights, n, px, py);
            dx = dx * s.inertia - hg.gx * (1.0f - s.inertia);
            dy = dy * s.inertia - hg.gy * (1.0f - s.inertia);
            const float len = std::sqrt(dx * dx + dy * dy);
            if (len < 1e-6f) break;
            dx /= len, dy /= len;
            px += dx, py += dy;
            if (px < 0.0f || py < 0.0f || px >= lim || py >= lim) break;
            const float dh = heightAndGradient(heights, n, px, py).height - hg.height;
            const float cap = std::max(-dh * speed * water * s.capacity, s.minSlope);
            const usize i = static_cast<usize>(iy) * n + static_cast<usize>(ix);
            if (sediment > cap || dh > 0.0f) {
                // Uphill: fill the pit behind; else drop the excess (fans, river beds).
                const float amount = dh > 0.0f ? std::min(dh, sediment) : (sediment - cap) * s.depositSpeed;
                sediment -= amount;
                heights[i] += amount * (1 - ox) * (1 - oy);
                heights[i + 1] += amount * ox * (1 - oy);
                heights[i + n] += amount * (1 - ox) * oy;
                heights[i + n + 1] += amount * ox * oy;
            } else {
                const float amount = std::min((cap - sediment) * s.erodeSpeed, -dh);
                for (const Tap& t : brush) {
                    const i32 bx = ix + t.dx, by = iy + t.dy;
                    if (bx < 0 || by < 0 || bx >= static_cast<i32>(n) || by >= static_cast<i32>(n)) continue;
                    float& hv = heights[static_cast<usize>(by) * n + static_cast<usize>(bx)];
                    const float e = amount * t.w;
                    hv -= e;
                    sediment += e;
                }
            }
            speed = std::sqrt(std::max(0.0f, speed * speed + dh * s.gravity));
            water *= 1.0f - s.evaporateSpeed;
            if (water < 0.01f) break;
        }
    }
    for (float& v : heights) v *= spacing;
}

void erodeThermal(std::vector<float>& heights, u32 n, float spacing, i32 iterations, float talusDegrees) {
    if (n < 3 || iterations <= 0 || heights.size() != static_cast<usize>(n) * n) return;
    const float talus = std::tan(std::clamp(talusDegrees, 5.0f, 85.0f) * kDegToRad) * spacing;
    std::vector<float> delta(heights.size());
    static constexpr i32 kOff[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (i32 it = 0; it < iterations; ++it) {
        std::fill(delta.begin(), delta.end(), 0.0f);
        for (u32 y = 0; y < n; ++y)
            for (u32 x = 0; x < n; ++x) {
                const usize i = static_cast<usize>(y) * n + x;
                for (const auto& o : kOff) {
                    const i32 nx = static_cast<i32>(x) + o[0], ny = static_cast<i32>(y) + o[1];
                    if (nx < 0 || ny < 0 || nx >= static_cast<i32>(n) || ny >= static_cast<i32>(n)) continue;
                    const usize j = static_cast<usize>(ny) * n + static_cast<usize>(nx);
                    const float diff = heights[i] - heights[j];
                    if (diff > talus) {
                        const float move = (diff - talus) * 0.125f;  // 4 neighbours, half the excess
                        delta[i] -= move;
                        delta[j] += move;
                    }
                }
            }
        for (usize i = 0; i < heights.size(); ++i) heights[i] += delta[i];
    }
}

void autoPaintTerrain(TerrainComponent& t, const TerrainGenSettings& s) {
    terrain::ensureData(t);
    const u32 n = terrain::resolution(t);
    const float sp = terrain::spacing(t);
    float lo = 1e30f, hi = -1e30f;
    for (i32 v : t.heights) lo = std::min(lo, static_cast<float>(v)), hi = std::max(hi, static_cast<float>(v));
    const float range = std::max(1.0f, hi - lo);
    auto H = [&](i32 x, i32 z) {
        x = std::clamp(x, 0, static_cast<i32>(n) - 1), z = std::clamp(z, 0, static_cast<i32>(n) - 1);
        return static_cast<float>(t.heights[static_cast<usize>(z) * n + static_cast<usize>(x)]) * 0.001f;
    };
    for (u32 z = 0; z < n; ++z)
        for (u32 x = 0; x < n; ++x) {
            const i32 xi = static_cast<i32>(x), zi = static_cast<i32>(z);
            const float gx = (H(xi + 1, zi) - H(xi - 1, zi)) / (2.0f * sp), gz = (H(xi, zi + 1) - H(xi, zi - 1)) / (2.0f * sp);
            const float slope = std::atan(std::sqrt(gx * gx + gz * gz)) / kDegToRad;
            const float frac = (static_cast<float>(t.heights[static_cast<usize>(z) * n + x]) - lo) / range;
            const float rock = smoothstep(s.rockSlopeDegrees - 4.0f, s.rockSlopeDegrees + 4.0f, slope);
            const float dirt = smoothstep(s.dirtSlopeDegrees - 4.0f, s.dirtSlopeDegrees + 4.0f, slope) * (1.0f - rock);
            const float sand = (1.0f - smoothstep(s.sandHeight * 0.7f, s.sandHeight * 1.15f, frac)) * (1.0f - rock) * (1.0f - dirt);
            const float grass = std::max(0.0f, 1.0f - rock - dirt - sand);
            const float sum = std::max(1e-4f, grass + rock + dirt + sand);
            auto b = [&](float w) { return static_cast<u32>(std::lround(std::clamp(w / sum, 0.0f, 1.0f) * 255.0f)); };
            const u32 packed = b(grass) | (b(rock) << 8) | (b(dirt) << 16) | (b(sand) << 24);
            t.splat[static_cast<usize>(z) * n + x] = static_cast<i32>(packed);
        }
}

TerrainGenReport generateTerrain(TerrainComponent& t, const TerrainGenSettings& s) {
    const auto start = std::chrono::steady_clock::now();
    terrain::ensureData(t);
    const u32 n = terrain::resolution(t);
    const float sp = terrain::spacing(t);
    const float size = t.size;
    Noise noise(s.seed);
    Noise detail(s.seed * 2654435761u + 17u);
    FractalSettings f{std::clamp(s.octaves, 1, 12), s.lacunarity, s.gain};
    const float feature = std::max(1.0f, s.featureSize);
    std::vector<float> h(static_cast<usize>(n) * n);
    // River valley: a winding line along Z through the middle (offset by low-frequency noise).
    for (u32 z = 0; z < n; ++z)
        for (u32 x = 0; x < n; ++x) {
            const float lx = (static_cast<float>(x) / static_cast<float>(n - 1) - 0.5f) * size;
            const float lz = (static_cast<float>(z) / static_cast<float>(n - 1) - 0.5f) * size;
            float u = lx / feature, v = lz / feature;
            if (s.preset == TerrainPreset::Dunes) u *= 0.45f;  // elongated ridges across the wind
            if (s.warp > 0.0f) {
                const math::Vec2 w = noise.warp(u * 0.5f, v * 0.5f, s.warp * 1.5f, {3, 2.0f, 0.5f});
                u = w.x * 2.0f, v = w.y * 2.0f;
            }
            float val = noise.fbm(u, v, f) * 0.5f + 0.5f;
            if (s.ridged > 0.0f) {
                float r = noise.ridged(u * 0.9f + 11.0f, v * 0.9f - 7.0f, f);
                if (s.preset == TerrainPreset::Canyons) r = 1.0f - r;  // crests become gorges
                val = val + (r - val) * std::clamp(s.ridged, 0.0f, 1.0f);
            }
            if (s.billow > 0.0f) val = val + (noise.billow(u * 1.3f, v * 1.3f, f) - val) * std::clamp(s.billow, 0.0f, 1.0f);
            val = std::pow(std::clamp(val, 0.0f, 1.0f), std::max(0.1f, s.exponent));
            if (s.islandFalloff > 0.0f) {
                const float d = std::sqrt(lx * lx + lz * lz) / (size * 0.5f);
                const float edge = d + detail.fbm(lx / feature * 2.0f, lz / feature * 2.0f, {4, 2.0f, 0.5f}) * 0.15f;
                const float fall = smoothstep(0.35f, 0.95f, edge) * std::clamp(s.islandFalloff, 0.0f, 1.0f);
                val = val * (1.0f - fall) - fall * 0.2f;
            }
            if (s.valleyDepth > 0.0f) {
                const float centerX = noise.fbm(0.5f, lz / feature * 0.6f, {3, 2.0f, 0.5f}) * size * 0.25f;
                const float d = std::fabs(lx - centerX) / std::max(1.0f, feature * 0.35f);
                val -= std::exp(-d * d) * std::clamp(s.valleyDepth, 0.0f, 1.0f) * 0.6f;
            }
            h[static_cast<usize>(z) * n + x] = val;
        }
    // Normalize to 0..1, terrace, then scale to meters.
    float lo = 1e30f, hi = -1e30f;
    for (float v : h) lo = std::min(lo, v), hi = std::max(hi, v);
    const float range = hi - lo > 1e-6f ? hi - lo : 1.0f;
    const i32 steps = std::clamp(s.terraces, 0, 64);
    const float sharp = std::clamp(s.terraceSharpness, 0.0f, 0.98f);
    for (float& v : h) {
        float k = (v - lo) / range;
        if (steps > 0) {
            const float tt = k * static_cast<float>(steps);
            const float fl = std::floor(tt), fr = tt - fl;
            const float half = (1.0f - sharp) * 0.5f;
            k = (fl + smoothstep(0.5f - half, 0.5f + half, fr)) / static_cast<float>(steps);
        }
        v = s.baseHeight + k * s.amplitude;
    }
    TerrainGenReport rep;
    rep.resolution = n;
    if (s.hydraulic.droplets > 0) {
        erodeHydraulic(h, n, sp, s.hydraulic, s.seed);
        rep.droplets = static_cast<u32>(static_cast<u64>(s.hydraulic.droplets) * n * n / (128ull * 128ull));
    }
    erodeThermal(h, n, sp, s.thermalIterations, s.talusDegrees);
    rep.minHeight = 1e30f, rep.maxHeight = -1e30f;
    for (usize i = 0; i < h.size(); ++i) {
        t.heights[i] = static_cast<i32>(std::lround(h[i] * 1000.0f));
        rep.minHeight = std::min(rep.minHeight, h[i]);
        rep.maxHeight = std::max(rep.maxHeight, h[i]);
    }
    double slopeSum = 0.0;
    for (u32 z = 1; z + 1 < n; ++z)
        for (u32 x = 1; x + 1 < n; ++x) {
            const usize i = static_cast<usize>(z) * n + x;
            const float gx = (h[i + 1] - h[i - 1]) / (2.0f * sp), gz = (h[i + n] - h[i - n]) / (2.0f * sp);
            slopeSum += std::atan(std::sqrt(gx * gx + gz * gz)) / kDegToRad;
        }
    if (n > 2) rep.meanSlopeDegrees = static_cast<float>(slopeSum / static_cast<double>((n - 2) * (n - 2)));
    if (s.autoPaint) autoPaintTerrain(t, s);
    rep.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return rep;
}

} // namespace agr::procgen
