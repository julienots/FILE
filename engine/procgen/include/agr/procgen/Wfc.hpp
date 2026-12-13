#pragma once
// Wave Function Collapse (simple tiled model): learns which tiles may touch in each direction
// from an example grid (a tilemap painted by hand), then fills a new grid of any size that
// respects those rules everywhere, with the example's tile frequencies. Cells can be fixed in
// advance (entrances, a river already painted). Contradictions restart with a new random
// stream (bounded attempts), so the result is always valid or explicitly refused.
#include <optional>
#include <span>
#include <vector>

#include "agr/core/Types.hpp"

namespace agr::procgen {

struct WfcRules {
    std::vector<i32> tiles;      ///< Distinct tile values of the example.
    std::vector<float> weights;  ///< Frequency of each tile in the example.
    /// allowed[dir][a] = bit set of tiles b that may sit in direction dir of tile a
    /// (dir: 0 = +x, 1 = -x, 2 = +y, 3 = -y), one u64 word per 64 tiles.
    std::vector<std::vector<u64>> allowed[4];
    usize words() const { return (tiles.size() + 63) / 64; }
    i32 indexOf(i32 tile) const;
};

/// Learns rules from a w x h example (row-major). `periodic`: the example wraps around.
/// `ignore` values (e.g. -1 = empty cell) are skipped as tiles.
WfcRules learnWfcRules(std::span<const i32> sample, i32 w, i32 h, bool periodic = false, std::optional<i32> ignore = std::nullopt);

struct WfcSettings {
    u32 seed = 1;
    i32 width = 16, height = 16;
    bool periodic = false;
    i32 maxAttempts = 24;
};

struct WfcResult {
    std::vector<i32> tiles;  ///< Row-major, tile values (not indices).
    i32 attempts = 0;
};

/// `fixed` (optional, width x height): a tile value forces that cell, kFree leaves it open.
inline constexpr i32 kWfcFree = -0x7FFFFFFF;
std::optional<WfcResult> runWfc(const WfcRules& rules, const WfcSettings& settings, std::span<const i32> fixed = {});

/// True when every adjacent pair of `grid` is allowed by the rules (validation, tests).
bool wfcValid(const WfcRules& rules, std::span<const i32> grid, i32 w, i32 h, bool periodic = false);

} // namespace agr::procgen
