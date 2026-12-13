#pragma once
// Procedural generation basics: a deterministic random generator (PCG32) and seeded coherent
// noise (gradient / Perlin 2D and 3D, fractal sums, ridged, billow, cellular / Worley, domain
// warping). Same seed, same values on every platform (no std:: distributions, no hashing of
// pointers), so a generated terrain or level is reproducible from its seed alone.
#include <array>

#include "agr/core/Types.hpp"
#include "agr/math/Math.hpp"

namespace agr::procgen {

/// PCG32 (O'Neill): small, fast, statistically good and identical everywhere.
class Random {
public:
    explicit Random(u64 seed = 0x853c49e6748fea9bull, u64 stream = 0xda3e39cb94b95bdbull) { reseed(seed, stream); }
    void reseed(u64 seed, u64 stream = 0xda3e39cb94b95bdbull);
    u32 next();
    /// Uniform in [0, 1).
    float uniform() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float lo, float hi) { return lo + (hi - lo) * uniform(); }
    /// Uniform integer in [lo, hi] (inclusive); lo when hi < lo.
    i32 rangeInt(i32 lo, i32 hi);
    bool chance(float p) { return uniform() < p; }

private:
    u64 m_state = 0, m_inc = 1;
};

/// Hash of integers to 32 bits (stateless randomness tied to a position and a seed).
u32 hash32(u32 seed, i32 x, i32 y = 0, i32 z = 0);

struct FractalSettings {
    i32 octaves = 5;
    float lacunarity = 2.0f;  ///< Frequency multiplier per octave.
    float gain = 0.5f;        ///< Amplitude multiplier per octave (persistence).
};

/// Seeded gradient noise. Values in about [-1, 1]; 0 at integer lattice points.
class Noise {
public:
    explicit Noise(u32 seed = 1) { setSeed(seed); }
    void setSeed(u32 seed);
    u32 seed() const { return m_seed; }

    float perlin(float x, float y) const;
    float perlin(float x, float y, float z) const;
    /// Fractal Brownian motion: sum of octaves, normalized to about [-1, 1].
    float fbm(float x, float y, const FractalSettings& f = {}) const;
    float fbm(float x, float y, float z, const FractalSettings& f = {}) const;
    /// Ridged multifractal in [0, 1]: sharp crests (mountain ranges, canyons when inverted).
    float ridged(float x, float y, const FractalSettings& f = {}) const;
    /// Billow in [0, 1]: rounded bumps (hills, dunes, clouds).
    float billow(float x, float y, const FractalSettings& f = {}) const;
    /// Cellular (Worley): distances to the nearest and second nearest feature points, in cells.
    struct Cell {
        float f1 = 0.0f, f2 = 0.0f;
        u32 id = 0;  ///< Random id of the nearest cell (biomes, Voronoi regions).
    };
    Cell cellular(float x, float y) const;
    /// Domain warping: offsets (x, y) by noise; `strength` in input units.
    math::Vec2 warp(float x, float y, float strength, const FractalSettings& f = {}) const;

private:
    u32 m_seed = 1;
    std::array<u8, 512> m_perm{};
};

} // namespace agr::procgen
