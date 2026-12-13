#pragma once
// Poisson disk sampling (Bridson): evenly spread random points, never closer than a minimum
// distance (forests, rocks, grass clumps, enemy camps) — no clumps and no holes, unlike plain
// random placement. Optional density function to thin points out (slopes, paths, clearings).
#include <functional>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/math/Math.hpp"

namespace agr::procgen {

struct PoissonSettings {
    u32 seed = 1;
    math::Vec2 min{-10.0f, -10.0f}, max{10.0f, 10.0f};
    float minDistance = 1.0f;
    i32 candidates = 30;  ///< Tries around each active point (Bridson's k).
    u32 maxPoints = 100000;
    /// 0..1 at a point: probability to keep it (empty = 1 everywhere).
    std::function<float(math::Vec2)> density;
};

std::vector<math::Vec2> poissonDisk(const PoissonSettings& settings);

} // namespace agr::procgen
