#include "agr/procgen/Wfc.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

#include "agr/procgen/Noise.hpp"

namespace agr::procgen {

namespace {
constexpr i32 kDx[4] = {1, -1, 0, 0};
constexpr i32 kDy[4] = {0, 0, 1, -1};
constexpr i32 kOpposite[4] = {1, 0, 3, 2};
} // namespace

i32 WfcRules::indexOf(i32 tile) const {
    const auto it = std::find(tiles.begin(), tiles.end(), tile);
    return it == tiles.end() ? -1 : static_cast<i32>(it - tiles.begin());
}

WfcRules learnWfcRules(std::span<const i32> sample, i32 w, i32 h, bool periodic, std::optional<i32> ignore) {
    WfcRules r;
    if (w <= 0 || h <= 0 || sample.size() < static_cast<usize>(w) * h) return r;
    for (usize i = 0; i < static_cast<usize>(w) * h; ++i) {
        const i32 t = sample[i];
        if (ignore && t == *ignore) continue;
        const i32 k = r.indexOf(t);
        if (k < 0) {
            r.tiles.push_back(t);
            r.weights.push_back(1.0f);
        } else {
            r.weights[static_cast<usize>(k)] += 1.0f;
        }
    }
    const usize nt = r.tiles.size(), nw = r.words();
    for (auto& d : r.allowed) d.assign(nt, std::vector<u64>(nw, 0));
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            const i32 a = sample[static_cast<usize>(y) * w + x];
            if (ignore && a == *ignore) continue;
            const i32 ia = r.indexOf(a);
            for (i32 d = 0; d < 4; ++d) {
                i32 nx = x + kDx[d], ny = y + kDy[d];
                if (periodic) nx = (nx + w) % w, ny = (ny + h) % h;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                const i32 b = sample[static_cast<usize>(ny) * w + nx];
                if (ignore && b == *ignore) continue;
                const i32 ib = r.indexOf(b);
                r.allowed[d][static_cast<usize>(ia)][static_cast<usize>(ib) / 64] |= 1ull << (static_cast<usize>(ib) % 64);
            }
        }
    return r;
}

bool wfcValid(const WfcRules& r, std::span<const i32> grid, i32 w, i32 h, bool periodic) {
    if (grid.size() < static_cast<usize>(w) * h) return false;
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            const i32 a = r.indexOf(grid[static_cast<usize>(y) * w + x]);
            if (a < 0) return false;
            for (i32 d = 0; d < 4; ++d) {
                i32 nx = x + kDx[d], ny = y + kDy[d];
                if (periodic) nx = (nx + w) % w, ny = (ny + h) % h;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                const i32 b = r.indexOf(grid[static_cast<usize>(ny) * w + nx]);
                if (b < 0 || !(r.allowed[d][static_cast<usize>(a)][static_cast<usize>(b) / 64] >> (static_cast<usize>(b) % 64) & 1ull)) return false;
            }
        }
    return true;
}

std::optional<WfcResult> runWfc(const WfcRules& r, const WfcSettings& s, std::span<const i32> fixed) {
    const usize nt = r.tiles.size(), nw = r.words();
    if (nt == 0 || s.width <= 0 || s.height <= 0) return std::nullopt;
    const i32 W = s.width, H = s.height;
    const usize cells = static_cast<usize>(W) * H;
    std::vector<float> logw(nt);
    for (usize t = 0; t < nt; ++t) logw[t] = r.weights[t] * std::log(r.weights[t]);
    Random rng(s.seed, 0x3FC0u);
    for (i32 attempt = 1; attempt <= std::max(1, s.maxAttempts); ++attempt) {
        std::vector<u64> wave(cells * nw, 0);
        for (usize c = 0; c < cells; ++c)
            for (usize t = 0; t < nt; ++t) wave[c * nw + t / 64] |= 1ull << (t % 64);
        std::vector<usize> stack;
        bool contradiction = false;
        auto count = [&](usize c) {
            i32 n = 0;
            for (usize k = 0; k < nw; ++k) n += std::popcount(wave[c * nw + k]);
            return n;
        };
        auto propagate = [&]() {
            std::vector<u64> mask(nw);
            while (!stack.empty() && !contradiction) {
                const usize c = stack.back();
                stack.pop_back();
                const i32 x = static_cast<i32>(c % static_cast<usize>(W)), y = static_cast<i32>(c / static_cast<usize>(W));
                for (i32 d = 0; d < 4; ++d) {
                    i32 nx = x + kDx[d], ny = y + kDy[d];
                    if (s.periodic) nx = (nx + W) % W, ny = (ny + H) % H;
                    if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
                    std::fill(mask.begin(), mask.end(), 0ull);
                    for (usize t = 0; t < nt; ++t)
                        if (wave[c * nw + t / 64] >> (t % 64) & 1ull)
                            for (usize k = 0; k < nw; ++k) mask[k] |= r.allowed[d][t][k];
                    const usize nc = static_cast<usize>(ny) * W + static_cast<usize>(nx);
                    bool changed = false, any = false;
                    for (usize k = 0; k < nw; ++k) {
                        const u64 before = wave[nc * nw + k], after = before & mask[k];
                        changed |= before != after;
                        any |= after != 0;
                        wave[nc * nw + k] = after;
                    }
                    if (!any) contradiction = true;
                    if (changed) stack.push_back(nc);
                }
            }
        };
        // Fixed cells first.
        if (fixed.size() >= cells) {
            for (usize c = 0; c < cells && !contradiction; ++c) {
                if (fixed[c] == kWfcFree) continue;
                const i32 t = r.indexOf(fixed[c]);
                if (t < 0) return std::nullopt;  // a fixed tile the example never shows
                const u64 keep = wave[c * nw + static_cast<usize>(t) / 64] & (1ull << (static_cast<usize>(t) % 64));
                std::fill(wave.begin() + static_cast<std::ptrdiff_t>(c * nw), wave.begin() + static_cast<std::ptrdiff_t>((c + 1) * nw), 0ull);
                wave[c * nw + static_cast<usize>(t) / 64] = keep;
                if (!keep) contradiction = true;
                stack.push_back(c);
            }
            propagate();
        }
        while (!contradiction) {
            // Lowest Shannon entropy cell (with a little noise to break ties).
            usize best = cells;
            float bestE = 1e30f;
            for (usize c = 0; c < cells; ++c) {
                if (count(c) <= 1) continue;
                float sw = 0.0f, swl = 0.0f;
                for (usize t = 0; t < nt; ++t)
                    if (wave[c * nw + t / 64] >> (t % 64) & 1ull) sw += r.weights[t], swl += logw[t];
                const float e = std::log(sw) - swl / sw + rng.uniform() * 1e-4f;
                if (e < bestE) bestE = e, best = c;
            }
            if (best == cells) break;  // all collapsed
            float sw = 0.0f;
            for (usize t = 0; t < nt; ++t)
                if (wave[best * nw + t / 64] >> (t % 64) & 1ull) sw += r.weights[t];
            float pick = rng.uniform() * sw;
            usize chosen = 0;
            for (usize t = 0; t < nt; ++t) {
                if (!(wave[best * nw + t / 64] >> (t % 64) & 1ull)) continue;
                chosen = t;
                pick -= r.weights[t];
                if (pick <= 0.0f) break;
            }
            std::fill(wave.begin() + static_cast<std::ptrdiff_t>(best * nw), wave.begin() + static_cast<std::ptrdiff_t>((best + 1) * nw), 0ull);
            wave[best * nw + chosen / 64] = 1ull << (chosen % 64);
            stack.push_back(best);
            propagate();
        }
        if (contradiction) continue;
        WfcResult out;
        out.attempts = attempt;
        out.tiles.resize(cells);
        for (usize c = 0; c < cells; ++c)
            for (usize t = 0; t < nt; ++t)
                if (wave[c * nw + t / 64] >> (t % 64) & 1ull) {
                    out.tiles[c] = r.tiles[t];
                    break;
                }
        return out;
    }
    return std::nullopt;
}

} // namespace agr::procgen
