// AGR Engine — 3.13.0 ETC2 RGB8 encoder / disk cache (see Etc2.h).
#include "Etc2.h"
#include "../core/Platform.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#if defined(__linux__) || defined(__ANDROID__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
#include "../third_party/stb_image.h"

namespace agr {
namespace etc2 {

static const int TABLES[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};

static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static inline int expand4(int c) { return (c << 4) | c; }
static inline int expand5(int c) { return (c << 3) | (c >> 2); }

struct Px { int r, g, b; };

// Best table for 8 pixels around one base colour: error, table and per pixel modifier indices (0..3).
struct SubFit { int err = 0x7fffffff; int table = 0; uint8_t idx[8] = {}; };

static SubFit fitSub(const Px* p, int base[3]) {
    SubFit best;
    for (int t = 0; t < 8; t++) {
        const int a = TABLES[t][0], b = TABLES[t][1];
        const int mods[4] = {a, b, -a, -b};
        int err = 0;
        uint8_t idx[8];
        for (int i = 0; i < 8 && err < best.err; i++) {
            // the modifier is added to the three channels: try the two candidates of the pixel's side, exact error
            // with clamping (near black / white the clamped value decides)
            int s = (p[i].r - base[0]) + (p[i].g - base[1]) + (p[i].b - base[2]);
            int k0 = s >= 0 ? 0 : 2, k1 = k0 + 1;
            int e[2];
            for (int q = 0; q < 2; q++) {
                int m = mods[q == 0 ? k0 : k1];
                int dr = clamp255(base[0] + m) - p[i].r, dg = clamp255(base[1] + m) - p[i].g, db = clamp255(base[2] + m) - p[i].b;
                e[q] = dr * dr + dg * dg + db * db;
            }
            // the other side can win when clamping flattens a channel
            int k2 = s >= 0 ? 2 : 0;
            int m2 = mods[k2];
            int dr = clamp255(base[0] + m2) - p[i].r, dg = clamp255(base[1] + m2) - p[i].g, db = clamp255(base[2] + m2) - p[i].b;
            int e2 = dr * dr + dg * dg + db * db;
            int ki = e[0] <= e[1] ? k0 : k1, ei = std::min(e[0], e[1]);
            if (e2 < ei) { ki = k2; ei = e2; }
            idx[i] = (uint8_t)ki; err += ei;
        }
        if (err < best.err) { best.err = err; best.table = t; memcpy(best.idx, idx, 8); }
    }
    return best;
}

// pixel order inside a sub-block: the pixel coordinates are kept to place the indices
struct Sub { Px p[8]; int x[8], y[8]; };

static void splitBlock(const Px blk[4][4], int flip, Sub s[2]) {
    int n[2] = {0, 0};
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            int which = flip ? (y >= 2) : (x >= 2);
            Sub& d = s[which]; int k = n[which]++;
            d.p[k] = blk[y][x]; d.x[k] = x; d.y[k] = y;
        }
}

static void meanOf(const Sub& s, float m[3]) {
    int r = 0, g = 0, b = 0;
    for (int i = 0; i < 8; i++) { r += s.p[i].r; g += s.p[i].g; b += s.p[i].b; }
    m[0] = r / 8.f; m[1] = g / 8.f; m[2] = b / 8.f;
}

struct Candidate {
    int err = 0x7fffffff;
    bool diff = false; int flip = 0;
    int q[2][3] = {};          // quantized colours (4 bits individual, 5 bits differential)
    SubFit fit[2];
    Sub sub[2];
};

static void evalMode(const Sub sub[2], int flip, bool diff, Candidate& best, bool refine) {
    float m[2][3]; meanOf(sub[0], m[0]); meanOf(sub[1], m[1]);
    const int maxQ = diff ? 31 : 15;
    int q[2][3];
    for (int s = 0; s < 2; s++)
        for (int c = 0; c < 3; c++) q[s][c] = std::min(maxQ, std::max(0, (int)(m[s][c] * maxQ / 255.f + 0.5f)));
    if (diff) {
        for (int c = 0; c < 3; c++) {   // the second colour must stay within -4..3 of the first
            int d = q[1][c] - q[0][c];
            if (d < -4 || d > 3) return;
        }
    }
    // refine: each sub-block also tries its colour one step darker / brighter (all channels)
    SubFit bestFit[2]; int bestQ[2][3];
    for (int s = 0; s < 2; s++) {
        bestFit[s].err = 0x7fffffff;
        for (int off = refine ? -1 : 0; off <= (refine ? 1 : 0); off++) {
            int qq[3], base[3]; bool ok = true;
            for (int c = 0; c < 3; c++) {
                qq[c] = q[s][c] + off;
                if (qq[c] < 0 || qq[c] > maxQ) ok = false;
                if (diff && s == 1) { int d = qq[c] - bestQ[0][c]; if (d < -4 || d > 3) ok = false; }
                base[c] = diff ? expand5(qq[c]) : expand4(qq[c]);
            }
            if (!ok) continue;
            SubFit f = fitSub(sub[s].p, base);
            if (f.err < bestFit[s].err) { bestFit[s] = f; memcpy(bestQ[s], qq, sizeof qq); }
        }
        if (bestFit[s].err == 0x7fffffff) return;
    }
    int err = bestFit[0].err + bestFit[1].err;
    if (err < best.err) {
        best.err = err; best.diff = diff; best.flip = flip;
        memcpy(best.q, bestQ, sizeof bestQ);
        best.fit[0] = bestFit[0]; best.fit[1] = bestFit[1];
        best.sub[0] = sub[0]; best.sub[1] = sub[1];
    }
}

static void encodeBlock(const Px blk[4][4], uint8_t out[8]) {
    // the four layouts / modes at the mean colours, then the winner refined (one step darker / brighter)
    Candidate best;
    for (int flip = 0; flip < 2; flip++) {
        Sub sub[2];
        splitBlock(blk, flip, sub);
        evalMode(sub, flip, true, best, false);
        evalMode(sub, flip, false, best, false);
    }
    if (best.err > 0) { Sub sub[2] = {best.sub[0], best.sub[1]}; evalMode(sub, best.flip, best.diff, best, true); }
    uint64_t b = 0;
    if (best.diff) {
        for (int c = 0; c < 3; c++) {
            int d = best.q[1][c] - best.q[0][c];
            b |= (uint64_t)best.q[0][c] << (59 - c * 8);
            b |= (uint64_t)(d & 7) << (56 - c * 8);
        }
    } else {
        for (int c = 0; c < 3; c++) {
            b |= (uint64_t)best.q[0][c] << (60 - c * 8);
            b |= (uint64_t)best.q[1][c] << (56 - c * 8);
        }
    }
    b |= (uint64_t)best.fit[0].table << 37;
    b |= (uint64_t)best.fit[1].table << 34;
    b |= (uint64_t)(best.diff ? 1 : 0) << 33;
    b |= (uint64_t)best.flip << 32;
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < 8; i++) {
            int k = best.sub[s].x[i] * 4 + best.sub[s].y[i];
            int idx = best.fit[s].idx[i];
            b |= (uint64_t)(idx >> 1) << (16 + k);
            b |= (uint64_t)(idx & 1) << k;
        }
    for (int i = 0; i < 8; i++) out[i] = (uint8_t)(b >> (56 - 8 * i));
}

void encodeImage(const uint8_t* rgba, int w, int h, std::vector<uint8_t>& out) {
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    out.resize((size_t)bw * bh * 8);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            Px blk[4][4];
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    int sx = std::min(w - 1, bx * 4 + x), sy = std::min(h - 1, by * 4 + y);
                    const uint8_t* p = rgba + ((size_t)sy * w + sx) * 4;
                    blk[y][x] = {p[0], p[1], p[2]};
                }
            encodeBlock(blk, &out[((size_t)by * bw + bx) * 8]);
        }
}

void decodeImage(const uint8_t* blocks, int w, int h, std::vector<uint8_t>& rgba) {
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    rgba.assign((size_t)w * h * 4, 255);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            const uint8_t* q = blocks + ((size_t)by * bw + bx) * 8;
            uint64_t b = 0;
            for (int i = 0; i < 8; i++) b = (b << 8) | q[i];
            bool diff = (b >> 33) & 1, flip = (b >> 32) & 1;
            int base[2][3];
            for (int c = 0; c < 3; c++) {
                if (diff) {
                    int c0 = (int)((b >> (59 - c * 8)) & 31);
                    int d = (int)((b >> (56 - c * 8)) & 7); if (d >= 4) d -= 8;
                    base[0][c] = expand5(c0); base[1][c] = expand5(c0 + d);
                } else {
                    base[0][c] = expand4((int)((b >> (60 - c * 8)) & 15));
                    base[1][c] = expand4((int)((b >> (56 - c * 8)) & 15));
                }
            }
            int tab[2] = {(int)((b >> 37) & 7), (int)((b >> 34) & 7)};
            for (int x = 0; x < 4; x++)
                for (int y = 0; y < 4; y++) {
                    int px = bx * 4 + x, py = by * 4 + y;
                    if (px >= w || py >= h) continue;
                    int k = x * 4 + y;
                    int idx = (int)(((b >> (16 + k)) & 1) << 1 | ((b >> k) & 1));
                    int s = flip ? (y >= 2) : (x >= 2);
                    int a = TABLES[tab[s]][0], bb = TABLES[tab[s]][1];
                    int m = idx == 0 ? a : idx == 1 ? bb : idx == 2 ? -a : -bb;
                    uint8_t* o = &rgba[((size_t)py * w + px) * 4];
                    for (int c = 0; c < 3; c++) o[c] = (uint8_t)clamp255(base[s][c] + m);
                }
        }
}

void encodeMips(const uint8_t* rgba, int w, int h, MipChain& out) {
    out.w = w; out.h = h; out.levels.clear();
    std::vector<uint8_t> cur(rgba, rgba + (size_t)w * h * 4), next;
    int lw = w, lh = h;
    for (;;) {
        out.levels.emplace_back();
        encodeImage(cur.data(), lw, lh, out.levels.back());
        if (lw == 1 && lh == 1) break;
        int nw = std::max(1, lw / 2), nh = std::max(1, lh / 2);
        next.assign((size_t)nw * nh * 4, 0);
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++) {
                int x0 = std::min(lw - 1, x * 2), x1 = std::min(lw - 1, x * 2 + 1), y0 = std::min(lh - 1, y * 2), y1 = std::min(lh - 1, y * 2 + 1);
                for (int c = 0; c < 4; c++) {
                    int s = cur[((size_t)y0 * lw + x0) * 4 + c] + cur[((size_t)y0 * lw + x1) * 4 + c] + cur[((size_t)y1 * lw + x0) * 4 + c] + cur[((size_t)y1 * lw + x1) * 4 + c];
                    next[((size_t)y * nw + x) * 4 + c] = (uint8_t)((s + 2) / 4);
                }
            }
        cur.swap(next); lw = nw; lh = nh;
    }
}

// ---------------------------------------------------------------------------------------------- disk cache
static uint64_t fnv1a(const void* data, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

std::string cacheKey(const std::string& path, const std::vector<uint8_t>& bytes) {
    uint64_t h = fnv1a(path.data(), path.size());
    h = fnv1a(bytes.data(), bytes.size(), h);
    char b[40]; snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
    return b;
}

static std::string cacheDir() { return platform::writableDir() + "/texcache"; }
static const uint32_t CACHE_MAGIC = 0x3145544c;   // "LTE1"

bool loadCache(const std::string& key, MipChain& out) {
    std::string data;
    if (!platform::readFile(cacheDir() + "/" + key + ".etc", data) || data.size() < 16) return false;
    const uint8_t* p = (const uint8_t*)data.data();
    uint32_t hdr[4]; memcpy(hdr, p, 16);
    if (hdr[0] != CACHE_MAGIC || hdr[1] == 0 || hdr[2] == 0 || hdr[1] > 8192 || hdr[2] > 8192 || hdr[3] == 0 || hdr[3] > 16) return false;
    out.w = (int)hdr[1]; out.h = (int)hdr[2]; out.levels.clear();
    size_t off = 16; int lw = out.w, lh = out.h;
    for (uint32_t i = 0; i < hdr[3]; i++) {
        size_t n = levelBytes(lw, lh);
        if (off + n > data.size()) { out.levels.clear(); return false; }
        out.levels.emplace_back(p + off, p + off + n);
        off += n; lw = std::max(1, lw / 2); lh = std::max(1, lh / 2);
    }
    if (off + 8 != data.size()) { out.levels.clear(); return false; }
    uint64_t sum; memcpy(&sum, p + off, 8);
    if (sum != fnv1a(p, off)) { out.levels.clear(); return false; }   // torn or damaged file
    return true;
}

bool saveCache(const std::string& key, const MipChain& c) {
    platform::makeDirectory(cacheDir());
    std::string data;
    uint32_t hdr[4] = {CACHE_MAGIC, (uint32_t)c.w, (uint32_t)c.h, (uint32_t)c.levels.size()};
    data.append((const char*)hdr, 16);
    for (auto& l : c.levels) data.append((const char*)l.data(), l.size());
    uint64_t sum = fnv1a(data.data(), data.size());
    data.append((const char*)&sum, 8);
    return platform::writeFileAtomic(cacheDir() + "/" + key + ".etc", data);
}

bool cacheExists(const std::string& key) { return platform::fileExists(cacheDir() + "/" + key + ".etc"); }

bool encodeNow(const std::string& key, const std::string& path, MipChain& out) {
    std::vector<uint8_t> bytes;
    if (!platform::readAsset(path, bytes)) return false;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &n, 4);
    if (!px) return false;
    encodeMips(px, w, h, out);
    stbi_image_free(px);
    if (cacheKey(path, bytes) != key) return false;   // the file changed meanwhile (mod): not cached under this key
    saveCache(key, out);
    return true;
}

namespace {
struct Encoder {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::pair<std::string, std::string>> queue;
    std::set<std::string> seen;
    bool started = false;
    void run() {
#if defined(__linux__) || defined(__ANDROID__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   // behind the game, the audio and the chunk workers
#endif
        for (;;) {
            std::pair<std::string, std::string> job;
            {
                std::unique_lock<std::mutex> l(m);
                cv.wait(l, [&] { return !queue.empty(); });
                job = queue.front(); queue.pop_front();
            }
            if (cacheExists(job.first)) continue;
            double t0 = platform::timeSeconds();
            MipChain c;
            if (encodeNow(job.first, job.second, c)) AGR_LOG("texture cache: %s compressed (ETC2, %zu KB) in %.0f ms", job.second.c_str(), c.bytes() / 1024, (platform::timeSeconds() - t0) * 1000);
        }
    }
};
Encoder& encoder() { static Encoder* e = new Encoder(); return *e; }   // never destroyed: the thread may outlive main()
}  // namespace

void requestEncode(const std::string& key, const std::string& path) {
    Encoder& e = encoder();
    std::lock_guard<std::mutex> l(e.m);
    if (!e.seen.insert(key).second) return;
    e.queue.push_back({key, path});
    if (!e.started) { e.started = true; std::thread([&e] { e.run(); }).detach(); }
    e.cv.notify_one();
}

static std::atomic<int> gEnabled{-1};
bool enabled() {
    int e = gEnabled.load();
    if (e < 0) { e = getenv("LK_NO_ETC2") ? 0 : 1; gEnabled.store(e); }
    return e == 1;
}
void disable() { gEnabled.store(0); }

}  // namespace etc2
}  // namespace agr
