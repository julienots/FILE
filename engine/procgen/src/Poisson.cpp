#include "agr/procgen/Poisson.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "agr/procgen/Noise.hpp"

namespace agr::procgen {

std::vector<math::Vec2> poissonDisk(const PoissonSettings& s) {
    std::vector<math::Vec2> out;
    const float r = std::max(1e-3f, s.minDistance);
    const math::Vec2 size{s.max.x - s.min.x, s.max.y - s.min.y};
    if (size.x <= 0.0f || size.y <= 0.0f) return out;
    const float cell = r / std::sqrt(2.0f);
    const i32 gw = std::max(1, static_cast<i32>(std::ceil(size.x / cell))), gh = std::max(1, static_cast<i32>(std::ceil(size.y / cell)));
    if (static_cast<i64>(gw) * gh > 64'000'000) return out;  // refuse absurd grids
    std::vector<i32> grid(static_cast<usize>(gw) * gh, -1);
    std::vector<i32> active;
    Random rng(s.seed, 0xB01Du);
    auto cellOf = [&](math::Vec2 p) {
        return std::array<i32, 2>{std::clamp(static_cast<i32>((p.x - s.min.x) / cell), 0, gw - 1),
                                  std::clamp(static_cast<i32>((p.y - s.min.y) / cell), 0, gh - 1)};
    };
    auto fits = [&](math::Vec2 p) {
        if (p.x < s.min.x || p.y < s.min.y || p.x >= s.max.x || p.y >= s.max.y) return false;
        const auto c = cellOf(p);
        for (i32 y = std::max(0, c[1] - 2); y <= std::min(gh - 1, c[1] + 2); ++y)
            for (i32 x = std::max(0, c[0] - 2); x <= std::min(gw - 1, c[0] + 2); ++x) {
                const i32 k = grid[static_cast<usize>(y) * gw + x];
                if (k >= 0) {
                    const math::Vec2 d{out[static_cast<usize>(k)].x - p.x, out[static_cast<usize>(k)].y - p.y};
                    if (d.x * d.x + d.y * d.y < r * r) return false;
                }
            }
        return true;
    };
    auto add = [&](math::Vec2 p) {
        const auto c = cellOf(p);
        grid[static_cast<usize>(c[1]) * gw + c[0]] = static_cast<i32>(out.size());
        active.push_back(static_cast<i32>(out.size()));
        out.push_back(p);
    };
    add({rng.range(s.min.x, s.max.x), rng.range(s.min.y, s.max.y)});
    while (!active.empty() && out.size() < s.maxPoints) {
        const usize ai = static_cast<usize>(rng.rangeInt(0, static_cast<i32>(active.size()) - 1));
        const math::Vec2 base = out[static_cast<usize>(active[ai])];
        bool found = false;
        for (i32 k = 0; k < std::max(1, s.candidates); ++k) {
            const float ang = rng.uniform() * 6.2831853f, rad = r * (1.0f + rng.uniform());
            const math::Vec2 p{base.x + std::cos(ang) * rad, base.y + std::sin(ang) * rad};
            if (fits(p)) {
                add(p);
                found = true;
                break;
            }
        }
        if (!found) {
            active[ai] = active.back();
            active.pop_back();
        }
    }
    if (s.density) {
        // Thinning after the fact keeps the minimum distance guarantee.
        Random keep(s.seed, 0x7EEDu);
        std::erase_if(out, [&](math::Vec2 p) { return keep.uniform() >= std::clamp(s.density(p), 0.0f, 1.0f); });
    }
    return out;
}

} // namespace agr::procgen
