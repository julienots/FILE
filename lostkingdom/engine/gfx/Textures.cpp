#include "Textures.h"
#include "../core/Noise.h"
#include <cmath>
#include <algorithm>

namespace agr {
namespace texgen {

static inline int pmod(int a, int p) { int r = a % p; return r < 0 ? r + p : r; }

float tileNoise(float x, float y, int P, uint32_t seed) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float xf = x - xi, yf = y - yi;
    auto g = [&](int ix, int iy, float dx, float dy) {
        float a = hashf(hash2i(pmod(ix, P), pmod(iy, P), seed)) * TAU;
        return std::cos(a) * dx + std::sin(a) * dy;
    };
    float u = xf * xf * xf * (xf * (xf * 6 - 15) + 10), v = yf * yf * yf * (yf * (yf * 6 - 15) + 10);
    return lerpf(lerpf(g(xi, yi, xf, yf), g(xi + 1, yi, xf - 1, yf), u), lerpf(g(xi, yi + 1, xf, yf - 1), g(xi + 1, yi + 1, xf - 1, yf - 1), u), v) * 1.41421f;
}

float tileFbm(float x, float y, int P, int oct, uint32_t seed) {
    float s = 0, a = 0.5f, n = 0;
    for (int i = 0; i < oct; i++) {
        s += a * tileNoise(x, y, P, seed + i * 31);
        n += a; x *= 2; y *= 2; P *= 2; a *= 0.5f;
    }
    return s / n;
}

float tileWorley(float x, float y, int P, uint32_t seed, float* second, uint32_t* cellId) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float b1 = 9, b2 = 9; uint32_t id = 0;
    for (int j = -1; j <= 1; j++)
        for (int i = -1; i <= 1; i++) {
            uint32_t h = hash2i(pmod(xi + i, P), pmod(yi + j, P), seed);
            float px = xi + i + 0.1f + 0.8f * hashf(h), py = yi + j + 0.1f + 0.8f * hashf(hash32(h));
            float d = std::sqrt((px - x) * (px - x) + (py - y) * (py - y));
            if (d < b1) { b2 = b1; b1 = d; id = h; } else if (d < b2) b2 = d;
        }
    if (second) *second = b2;
    if (cellId) *cellId = id;
    return b1;
}

static uint8_t u8(float f) { return (uint8_t)clampf(f * 255.f + 0.5f, 0, 255); }

ImageRGBA noiseTexture(int S) {
    ImageRGBA img; img.alloc(S, S);
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float u = (float)x / S, v = (float)y / S;
            float r = tileFbm(u * 16, v * 16, 16, 4, 11) * 0.5f + 0.5f;
            float g = tileFbm(u * 6, v * 6, 6, 5, 23) * 0.5f + 0.5f;
            float b = tileFbm(u * 4, v * 4, 4, 6, 37) * 0.5f + 0.5f;
            float w = tileWorley(u * 10, v * 10, 10, 41);
            float a = clampf(0.6f * (tileFbm(u * 8, v * 8, 8, 4, 53) * 0.5f + 0.5f) + 0.4f * w, 0, 1);
            uint8_t* p = img.at(x, y);
            p[0] = u8(r); p[1] = u8(g); p[2] = u8(b); p[3] = u8(a);
        }
    return img;
}

void terrainLayers(int S, std::vector<std::vector<uint8_t>>& alb, std::vector<std::vector<uint8_t>>& nrm) {
    const int L = 8;
    alb.assign(L, std::vector<uint8_t>((size_t)S * S * 4));
    nrm.assign(L, std::vector<uint8_t>((size_t)S * S * 4));
    std::vector<float> H((size_t)S * S);
    for (int l = 0; l < L; l++) {
        for (int y = 0; y < S; y++)
            for (int x = 0; x < S; x++) {
                float u = (float)x / S, v = (float)y / S;
                vec3 c; float h = 0.5f;
                switch (l) {
                case 0: {  // grass: layered clumps + blade streaks + small flowers of colour
                    float n1 = tileFbm(u * 8, v * 8, 8, 4, 101) * 0.5f + 0.5f;
                    float n2 = tileFbm(u * 32, v * 32, 32, 2, 103) * 0.5f + 0.5f;
                    float streak = tileNoise(u * 48, v * 32, 48, 105) * 0.5f + 0.5f;
                    // natural meadow: deep green clumps, olive mid-tones, straw where it is dry, dark soil gaps
                    c = lerp(hexColor(0x34521f), hexColor(0x667f34), n1);
                    c = lerp(c, hexColor(0x52702a), streak * 0.2f);
                    c = c * (0.8f + n2 * 0.38f);
                    float dry = smoothstepf(0.6f, 0.8f, tileFbm(u * 4, v * 4, 4, 3, 107) * 0.5f + 0.5f);
                    c = lerp(c, hexColor(0x8f8a4f), dry * 0.5f);
                    float soil = smoothstepf(0.72f, 0.86f, tileNoise(u * 40, v * 40, 40, 109) * 0.5f + 0.5f) * (1.f - n1);
                    c = lerp(c, hexColor(0x4a3c28), soil * 0.6f);
                    h = 0.35f + n2 * 0.35f + streak * 0.3f;
                    break;
                }
                case 1: {  // dirt path: packed earth with pebbles
                    float n1 = tileFbm(u * 6, v * 6, 6, 5, 201) * 0.5f + 0.5f;
                    float sd; uint32_t id; float w = tileWorley(u * 24, v * 24, 24, 203, &sd, &id);
                    float peb = smoothstepf(0.32f, 0.18f, w) * (hashf(id) > 0.55f ? 1.f : 0.f);
                    c = lerp(hexColor(0x5e4530), hexColor(0x84633f), n1);   // 3.10.1 a little deeper (it read as pale beige in the sun)
                    c = lerp(c, lerp(hexColor(0x8a8478), hexColor(0xa9a194), hashf(id >> 3)), peb);
                    h = 0.3f + n1 * 0.3f + peb * 0.5f;
                    break;
                }
                case 2: {  // rock (3.13.0): weathered stone - rough ridged surface, a few long joints (not a grid of
                           // polygon cracks, which read as dried mud or paving), thin bedding planes, rain stains, lichen
                    float n1 = tileFbm(u * 4, v * 4, 4, 6, 301) * 0.5f + 0.5f;
                    float n2 = tileFbm(u * 16, v * 16, 16, 4, 311) * 0.5f + 0.5f;
                    float rid = 1.f - std::fabs(tileFbm(u * 7, v * 7, 7, 5, 313));
                    rid = rid * rid;
                    // joints: the zero lines of a warped noise wander like real fractures; only some stretches are open
                    float jn = tileFbm(u * 3 + n1 * 0.4f, v * 3, 3, 4, 303);
                    float jmask = smoothstepf(0.45f, 0.62f, tileNoise(u * 3, v * 3, 3, 317) * 0.5f + 0.5f);
                    float joint = smoothstepf(0.017f, 0.0f, std::fabs(jn)) * jmask;
                    float jn2 = tileFbm(u * 8, v * 8 + n2 * 0.3f, 8, 3, 319);
                    joint = std::max(joint, smoothstepf(0.016f, 0.0f, std::fabs(jn2)) * smoothstepf(0.55f, 0.75f, n2) * 0.7f);
                    float bed = std::sin((v * 6 + n1 * 1.4f + tileNoise(u * 2, v * 2, 2, 321) * 0.6f) * TAU) * 0.5f + 0.5f;
                    float bedLine = smoothstepf(0.94f, 0.995f, bed) * smoothstepf(0.35f, 0.6f, tileNoise(u * 5, v * 1, 5, 323) * 0.5f + 0.5f);
                    float stain = smoothstepf(0.55f, 0.8f, tileFbm(u * 18, v * 2, 18, 3, 325) * 0.5f + 0.5f);
                    c = lerp(hexColor(0x575450), hexColor(0xa09a90), clampf(n1 * 0.45f + rid * 0.6f - 0.05f, 0.f, 1.f));
                    c = lerp(c, hexColor(0x7d7264), smoothstepf(0.4f, 0.8f, tileFbm(u * 2, v * 2, 2, 3, 327) * 0.5f + 0.5f) * 0.5f);   // warmer, iron-stained beds
                    c = c * (0.9f + n2 * 0.2f);
                    float lichen = smoothstepf(0.62f, 0.74f, tileFbm(u * 9, v * 9, 9, 3, 305) * 0.5f + 0.5f) * (0.6f + 0.4f * n2);
                    c = lerp(c, hexColor(0x8c9470), lichen * 0.45f);
                    float orange = smoothstepf(0.8f, 0.86f, tileNoise(u * 24, v * 24, 24, 329) * 0.5f + 0.5f) * smoothstepf(0.55f, 0.7f, n1);
                    c = lerp(c, hexColor(0xb07a3a), orange * 0.5f);
                    c = c * (1.f - stain * 0.18f) * (1.f - joint * 0.45f) * (1.f - bedLine * 0.25f);
                    h = 0.45f + rid * 0.26f + n2 * 0.1f - joint * 0.35f - bedLine * 0.12f;
                    break;
                }
                case 3: {  // snow: soft drifts, cold blue in hollows
                    float n1 = tileFbm(u * 4, v * 4, 4, 5, 401) * 0.5f + 0.5f;
                    float n2 = tileNoise(u * 48, v * 48, 48, 403) * 0.5f + 0.5f;
                    c = lerp(hexColor(0x95a2b8), hexColor(0xc2cad8), n1);
                    c = c * (0.88f + n2 * 0.18f);
                    h = 0.4f + n1 * 0.5f;
                    break;
                }
                case 4: {  // sand: wind ripples
                    float n1 = tileFbm(u * 6, v * 6, 6, 4, 501) * 0.5f + 0.5f;
                    // soft wind ripples, broken up by noise so they never read as regular stripes
                    float rip = std::sin((u * 16 + tileNoise(u * 4, v * 4, 4, 503) * 2.5f) * TAU) * 0.5f + 0.5f;
                    float ripMask = smoothstepf(0.35f, 0.75f, tileFbm(u * 3, v * 3, 3, 3, 507) * 0.5f + 0.5f);
                    c = lerp(hexColor(0xb59a6a), hexColor(0xd2bd8e), n1 * 0.8f + rip * 0.12f * ripMask);
                    h = 0.4f + rip * 0.15f * ripMask + n1 * 0.35f;
                    break;
                }
                case 5: {  // mud: dark, wet, puddle dimples
                    float n1 = tileFbm(u * 5, v * 5, 5, 5, 601) * 0.5f + 0.5f;
                    float w = tileWorley(u * 12, v * 12, 12, 603);
                    c = lerp(hexColor(0x2d241a), hexColor(0x4d3d2b), n1);
                    h = 0.25f + n1 * 0.4f + w * 0.2f;
                    break;
                }
                case 6: {  // 3.10.1 flagstones: irregular slabs of different sizes (domain-warped cells, some split in two),
                           // flat tops with a soft bevel, cool lavender-grey stone with warm and mossy ones, dark joints with moss
                    float wu = tileFbm(u * 4, v * 4, 4, 3, 709) * 0.11f, wv = tileFbm(u * 4 + 7.3f, v * 4 + 2.1f, 4, 3, 711) * 0.11f;
                    float sd; uint32_t id; float w = tileWorley(u * 6 + wu * 6, v * 6 + wv * 6, 6, 701, &sd, &id);
                    float edge = sd - w;
                    // a second, finer set of joints cuts about one slab in three into smaller stones
                    float sd2; uint32_t id2; float w2 = tileWorley(u * 12 + wv * 9, v * 12 + wu * 9, 12, 713, &sd2, &id2);
                    if (hashf(id * 3u + 1u) > 0.62f) { edge = std::min(edge, (sd2 - w2) * 0.75f); id = id * 31u + id2; }
                    float stone = smoothstepf(0.022f, 0.075f, edge);
                    float bevel = smoothstepf(0.012f, 0.16f, edge);
                    float n1 = tileFbm(u * 24, v * 24, 24, 3, 703) * 0.5f + 0.5f;
                    float n2 = tileFbm(u * 9, v * 9, 9, 3, 715) * 0.5f + 0.5f;
                    float hv = hashf(id), hk = hashf(id >> 5);
                    vec3 sc = lerp(hexColor(0x55535f), hexColor(0x878390), hv);           // lavender grey
                    if (hk > 0.78f) sc = lerp(sc, hexColor(0x9a8a74), 0.55f);             // a warm sandstone slab now and then
                    else if (hk < 0.12f) sc = lerp(sc, hexColor(0x6f7a5a), 0.4f);         // a mossy one
                    sc = sc * (0.82f + n1 * 0.22f) * (0.92f + bevel * 0.12f);
                    vec3 joint = lerp(hexColor(0x221e1c), hexColor(0x34461f), smoothstepf(0.45f, 0.7f, n2));   // earth or moss in the joints
                    c = lerp(joint, sc, stone);
                    h = stone * (0.55f + 0.35f * bevel) + n1 * 0.08f;
                    break;
                }
                default: {  // ash / volcanic soil with cinders
                    float n1 = tileFbm(u * 7, v * 7, 7, 5, 801) * 0.5f + 0.5f;
                    float sd; uint32_t id; float w = tileWorley(u * 30, v * 30, 30, 803, &sd, &id);
                    float cinder = smoothstepf(0.25f, 0.1f, w) * (hashf(id) > 0.6f ? 1.f : 0.f);
                    c = lerp(hexColor(0x26221f), hexColor(0x4a4440), n1);
                    c = lerp(c, hexColor(0x15110f), cinder);
                    h = 0.35f + n1 * 0.3f + cinder * 0.35f;
                    break;
                }
                }
                uint8_t* p = &alb[l][((size_t)y * S + x) * 4];
                p[0] = u8(c.x); p[1] = u8(c.y); p[2] = u8(c.z); p[3] = u8(clampf(h, 0, 1));
                H[(size_t)y * S + x] = clampf(h, 0, 1);
            }
        // normals from height (wrap-around Sobel)
        float strength = (l == 6) ? 5.f : (l == 2 ? 4.f : (l == 3 ? 2.2f : 2.5f));
        for (int y = 0; y < S; y++)
            for (int x = 0; x < S; x++) {
                auto hh = [&](int xx, int yy) { return H[(size_t)pmod(yy, S) * S + pmod(xx, S)]; };
                float dx = (hh(x + 1, y - 1) + 2 * hh(x + 1, y) + hh(x + 1, y + 1)) - (hh(x - 1, y - 1) + 2 * hh(x - 1, y) + hh(x - 1, y + 1));
                float dy = (hh(x - 1, y + 1) + 2 * hh(x, y + 1) + hh(x + 1, y + 1)) - (hh(x - 1, y - 1) + 2 * hh(x, y - 1) + hh(x + 1, y - 1));
                vec3 n = normalize(vec3(-dx * strength, -dy * strength, 1.f));
                uint8_t* p = &nrm[l][((size_t)y * S + x) * 4];
                p[0] = u8(n.x * 0.5f + 0.5f); p[1] = u8(n.y * 0.5f + 0.5f); p[2] = u8(n.z * 0.5f + 0.5f); p[3] = 255;
            }
    }
}

// 3.13.0 leaf sprays for the tree crowns: a twig rising from the bottom of the cell, leaves set alternately along it
// and in a tuft at its tip. Four kinds: broad oak-like leaves, small round (birch), long narrow (willow, ash) and a
// dense cluster used deep in the crowns. Supersampled 3x3 for clean cut-out edges.
ImageRGBA leafAtlas(int C) {
    ImageRGBA img; img.alloc(C * 2, C * 2);
    struct Leaf { vec2 b, d; float L, W, tone; };
    struct Seg { vec2 a, b; float r; };
    for (int cell = 0; cell < 4; cell++) {
        Rng rng(7001 + cell * 131);
        std::vector<Leaf> leaves; std::vector<Seg> twig;
        float Lmin = 0.2f, Lmax = 0.28f, wr = 0.46f; int pairs = 5;
        if (cell == 1) { Lmin = 0.13f; Lmax = 0.17f; wr = 0.72f; pairs = 7; }
        if (cell == 2) { Lmin = 0.24f; Lmax = 0.34f; wr = 0.22f; pairs = 6; }
        if (cell == 3) { Lmin = 0.17f; Lmax = 0.24f; wr = 0.5f; pairs = 6; }
        // three twigs fan out from the bottom centre (a real spray), leaves set alternately along each and a tuft at the tip
        // cell 2: a fir bough seen from above, a central twig and side shoots densely set with short needles
        if (cell == 2) {
            auto stem = [&](vec2 a, vec2 b, float r, int needles, float nl) {
                for (int i = 0; i < 8; i++) twig.push_back({lerp(a, b, i / 8.f), lerp(a, b, (i + 1) / 8.f), r * (1.f - i / 10.f)});
                vec2 d = normalize(b - a);
                for (int i = 0; i < needles; i++) {
                    float t = 0.05f + 0.95f * i / needles;
                    vec2 p = lerp(a, b, t);
                    for (int sd = -1; sd <= 1; sd += 2) {
                        float ang = std::atan2(d.x, -d.y) + sd * rng.range(0.55f, 0.95f);
                        leaves.push_back({p, vec2(std::sin(ang), -std::cos(ang)), nl * rng.range(0.85f, 1.15f) * (1.f - 0.3f * t), 0.3f, rng.range(0.2f, 1.f)});
                    }
                }
            };
            vec2 a{0.5f, 0.97f}, b{0.5f + rng.range(-0.04f, 0.04f), 0.08f};
            stem(a, b, 0.012f, 30, 0.13f);
            for (int k = 0; k < 10; k++) {
                float t = 0.12f + 0.08f * k; vec2 o = lerp(a, b, t);
                float sd = (k % 2) ? 1.f : -1.f, ang = sd * rng.range(0.6f, 0.9f), len = 0.46f * (1.f - t * 0.55f);
                stem(o, o + vec2(std::sin(ang), -std::cos(ang)) * len, 0.007f, 14, 0.1f);
            }
        }
        int nt = cell == 2 ? 0 : 3;
        for (int tw = 0; tw < nt; tw++) {
            float fan = (tw - (nt - 1) * 0.5f) * (cell == 2 ? 0.42f : 0.55f) + rng.range(-0.08f, 0.08f);
            float len = (tw == 1 ? 0.78f : 0.62f) * rng.range(0.92f, 1.05f), bend = rng.range(-0.25f, 0.25f);
            vec2 p0{0.5f, 0.97f};
            auto twigAt = [&](float t) { float a = fan * (0.6f + 0.4f * t) + bend * t * t; return p0 + vec2(std::sin(a), -std::cos(a)) * (t * len); };
            for (int i = 0; i < 10; i++) twig.push_back({twigAt(i / 10.f), twigAt((i + 1) / 10.f), 0.011f * (1.f - i / 12.f) + 0.004f});
            int np = pairs * (tw == 1 ? 1 : 1);
            for (int i = 0; i < np * 2; i++) {
                float t = 0.2f + 0.8f * (i / 2) / (float)np + rng.range(-0.02f, 0.02f);
                vec2 b = twigAt(t), tg = normalize(twigAt(t + 0.02f) - b);
                float side = (i % 2) ? 1.f : -1.f;
                float ang = std::atan2(tg.x, -tg.y) + side * rng.range(0.6f, 1.15f) * (1.f - t * 0.4f);   // leaves near the tip point forwards
                leaves.push_back({b, vec2(std::sin(ang), -std::cos(ang)), rng.range(Lmin, Lmax) * (1.f - 0.2f * t), wr * rng.range(0.85f, 1.15f), rng.range(0.1f, 1.f)});
                if (cell == 3 && i % 2 == 0) {   // the dense kind: a second leaf off a short side twiglet
                    vec2 d0{std::sin(ang), -std::cos(ang)}; vec2 sb = b + d0 * 0.06f; float a2 = ang + side * rng.range(-0.5f, 0.3f);
                    twig.push_back({b, sb, 0.005f});
                    leaves.push_back({sb, vec2(std::sin(a2), -std::cos(a2)), rng.range(Lmin, Lmax) * 0.9f, wr, rng.range(0.1f, 1.f)});
                }
            }
            vec2 tip = twigAt(1.f), td = normalize(tip - twigAt(0.95f));
            for (int k = 0; k < 2; k++) { float a = std::atan2(td.x, -td.y) + rng.range(-0.45f, 0.45f); leaves.push_back({tip - td * 0.02f, vec2(std::sin(a), -std::cos(a)), Lmax * rng.range(0.8f, 1.f), wr, rng.range(0.4f, 1.f)}); }
        }
        int ox = (cell % 2) * C, oy = (cell / 2) * C;
        for (int y = 0; y < C; y++)
            for (int x = 0; x < C; x++) {
                float acc = 0, tone = 0, shade = 0, wood = 0;
                for (int sy = 0; sy < 3; sy++)
                    for (int sx = 0; sx < 3; sx++) {
                        // the spray fills the inner 90% of the cell: a margin keeps the mips from bleeding
                        vec2 q{((x + (sx + 0.5f) / 3.f) / C - 0.5f) / 0.9f + 0.5f, ((y + (sy + 0.5f) / 3.f) / C - 0.5f) / 0.9f + 0.5f};
                        bool hit = false;
                        for (int li = (int)leaves.size() - 1; li >= 0 && !hit; li--) {   // later leaves on top
                            const Leaf& l = leaves[li];
                            vec2 r = q - l.b;
                            float s = dot(r, l.d) / l.L, t = (r.x * -l.d.y + r.y * l.d.x) / l.L;
                            if (s < 0.f || s > 1.f) continue;
                            float hw = l.W * 0.5f * std::pow(std::max(std::sin(PI * s), 0.f), 0.7f) * (1.f - 0.25f * s);
                            if (std::fabs(t) > hw) continue;
                            hit = true; acc += 1;
                            float e = std::fabs(t) / std::max(hw, 1e-4f);
                            tone += clampf(l.tone * 0.75f + 0.25f * s, 0.f, 1.f);
                            float mid = std::fabs(t) * l.L < 0.006f ? 0.55f : 1.f;   // the midrib
                            float vein = 0.9f + 0.1f * std::sin((s * 9.f + e * 3.f) * PI);
                            shade += mid * vein * (1.f - 0.3f * e * e);
                        }
                        if (!hit)
                            for (const Seg& g : twig) {
                                vec2 ab = g.b - g.a; float h = clampf(dot(q - g.a, ab) / dot(ab, ab), 0.f, 1.f);
                                if (length(q - (g.a + ab * h)) < g.r) { acc += 1; wood += 1; shade += 0.8f; break; }
                            }
                    }
                uint8_t* p = img.at(ox + x, oy + y);
                if (acc == 0) { p[0] = 140; p[1] = 225; p[2] = 0; p[3] = 0; continue; }   // neutral leaf colour: no dark fringe in the mips
                float n = 1.f / acc;
                p[0] = u8(tone * n); p[1] = u8(shade * n); p[2] = u8(wood * n); p[3] = u8(acc / 9.f);
            }
    }
    return img;
}

ImageRGBA particleAtlas(int C) {
    ImageRGBA img; img.alloc(C * 4, C * 4);
    for (int f = 0; f < 16; f++) {
        int ox = (f % 4) * C, oy = (f / 4) * C;
        for (int y = 0; y < C; y++)
            for (int x = 0; x < C; x++) {
                float u = (x + 0.5f) / C * 2 - 1, v = (y + 0.5f) / C * 2 - 1;  // -1..1
                float r = std::sqrt(u * u + v * v), a = std::atan2(v, u);
                float val = 0; vec3 col{1, 1, 1};
                switch (f) {
                case 0: val = std::pow(saturate(1 - r), 2.f); break;                                   // soft dot
                case 1: {                                                                               // smoke puff
                    float n = tileFbm((u + 1) * 2, (v + 1) * 2, 4, 4, 911) * 0.5f + 0.5f;
                    val = saturate(1 - r * (1.1f - n * 0.5f)) * (0.5f + n * 0.7f);
                    val = smoothstepf(0.f, 0.7f, val);
                    break;
                }
                case 2: val = std::pow(saturate(1 - std::fabs(u) * 6), 2.f) * std::pow(saturate(1 - std::fabs(v)), 1.5f); break;  // spark streak (vertical)
                case 3: {                                                                               // flame tongue
                    float vv = (v + 1) * 0.5f;  // 0 top .. 1 bottom
                    float w = 0.55f * std::pow(vv, 0.7f);
                    float n = tileNoise((u + 1) * 3, (v + 1) * 3, 6, 913);
                    val = saturate(1 - std::fabs(u + n * 0.15f * (1 - vv)) / std::max(w, 0.01f)) * smoothstepf(0.f, 0.3f, vv) * smoothstepf(1.f, 0.75f, vv);
                    break;
                }
                case 4: {                                                                               // leaf
                    float lu = u * 1.7f, lv = v;
                    float shape = 1 - (lu * lu) / std::max(0.01f, (1 - lv * lv) * 0.8f);
                    float vein = smoothstepf(0.08f, 0.f, std::fabs(lu)) * 0.3f;
                    val = smoothstepf(0.f, 0.15f, shape) * (std::fabs(lv) < 0.95f ? 1.f : 0.f);
                    col = vec3(1.f - vein, 1.f - vein, 1.f - vein);
                    break;
                }
                case 5: {                                                                               // snowflake (6 arms)
                    float arm = std::fabs(std::sin(a * 3)) ;
                    val = smoothstepf(0.12f, 0.f, arm * r) * saturate(1 - r) + std::pow(saturate(1 - r * 1.4f), 3.f);
                    break;
                }
                case 6: {                                                                               // star glint
                    val = std::pow(saturate(1 - std::fabs(u) * 8) * saturate(1 - std::fabs(v)), 1.f) + std::pow(saturate(1 - std::fabs(v) * 8) * saturate(1 - std::fabs(u)), 1.f);
                    val = saturate(val + std::pow(saturate(1 - r * 2.5f), 2.f));
                    break;
                }
                case 7: val = std::pow(saturate(1 - std::fabs(r - 0.78f) * 8), 2.f); break;            // ring (shockwave)
                case 8: {                                                                               // rune circle
                    float ring = saturate(1 - std::fabs(r - 0.85f) * 25) + saturate(1 - std::fabs(r - 0.62f) * 30);
                    float glyph = (std::fabs(std::sin(a * 8)) > 0.85f && r > 0.64f && r < 0.84f) ? 1.f : 0.f;
                    float tri = 0;
                    for (int k = 0; k < 3; k++) {
                        float ang = k * TAU / 3 + PI / 2;
                        vec2 p0{std::cos(ang) * 0.6f, std::sin(ang) * 0.6f}, p1{std::cos(ang + TAU / 3) * 0.6f, std::sin(ang + TAU / 3) * 0.6f};
                        vec2 pa = vec2(u, v) - p0, ba = p1 - p0;
                        float hcl = saturate(dot(pa, ba) / dot(ba, ba));
                        tri = std::max(tri, saturate(1 - length(pa - ba * hcl) * 40));
                    }
                    val = saturate(ring + glyph * 0.8f + tri);
                    break;
                }
                case 9: val = saturate(1 - std::fabs(u) * 10) * saturate(1 - std::fabs(v) * 1.05f); break;  // rain streak
                case 10: val = std::pow(saturate(1 - r), 4.f) * 1.5f; break;                                // ember (hot core)
                case 11: {                                                                                   // ice shard
                    float d = std::fabs(u) * 2.2f + std::fabs(v) * 0.9f;
                    val = smoothstepf(1.f, 0.85f, d);
                    col = vec3(0.8f + 0.2f * (u > 0), 0.9f, 1.f);
                    break;
                }
                case 12: {                                                                                   // healing cross / plus
                    float cr = std::max(saturate(1 - std::fabs(u) * 4) * saturate(1 - std::fabs(v) * 1.3f), saturate(1 - std::fabs(v) * 4) * saturate(1 - std::fabs(u) * 1.3f));
                    val = smoothstepf(0.f, 0.3f, cr);
                    break;
                }
                case 13: {                                                                                   // bird silhouette (gull-wing V)
                    float wing = std::fabs(v + 0.25f - std::fabs(u) * 0.55f + u * u * 0.4f);
                    val = smoothstepf(0.12f, 0.04f, wing) * (std::fabs(u) < 0.95f ? 1.f : 0.f);
                    break;
                }
                case 14: {                                                                                   // dust / dirt clump
                    float n = tileFbm((u + 1) * 3, (v + 1) * 3, 6, 3, 917) * 0.5f + 0.5f;
                    val = saturate(1 - r) * smoothstepf(0.35f, 0.7f, n) * 1.4f;
                    break;
                }
                default: {                                                                                   // lightning arc fragment
                    float n = tileNoise((v + 1) * 4, 0.5f, 8, 919);
                    val = std::pow(saturate(1 - std::fabs(u - n * 0.4f) * 9), 2.f) * saturate(1 - std::fabs(v) * 1.02f);
                    break;
                }
                }
                uint8_t* p = img.at(ox + x, oy + y);
                p[0] = u8(col.x); p[1] = u8(col.y); p[2] = u8(col.z); p[3] = u8(saturate(val));
            }
    }
    return img;
}

}  // namespace texgen
}  // namespace agr
