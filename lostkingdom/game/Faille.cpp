// LOST KINGDOM 3.12.0 — La Faille du Roi Perdu (see Faille.h).
//
// Shape of the place (a section across the gorge, from the axis outwards):
//   river bed (deepest on the axis) -> gravel banks and talus at the wall foot -> a sandstone wall that rises in
//   near-vertical beds with thin ledges -> the rim -> the high plateau, which comes down in steps to the wild
//   canyon land 170-330 m away. Near the fortress the gorge swells into an oval basin and a spur rises from the
//   river to the height of the rims: the water splits around it.
#include "Faille.h"
#include "../engine/core/Noise.h"
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

namespace lk {
namespace faille {

namespace {

constexpr float Z0 = 6300.f, Z1 = 7640.f, DZ = 2.f;   // the axis table runs along z (the gorge flows south to the sea)

struct Axis {
    std::vector<float> x, s, k;   // centre x, arclength from the head, dx/dz
    float sPillar = 0, sMouth = 0;
    Axis() {
        // control points of the axis, north (head) to south (sea); it meanders gently
        static const vec2 cp[] = {{5905, 6230}, {5905, 6300}, {5926, 6405}, {5900, 6515}, {5926, 6640}, {PILLAR_X, PILLAR_Z},
                                  {5984, 6915}, {5956, 7045}, {6002, 7178}, {5986, 7300}, {6016, 7420}, {6030, 7540}, {6036, 7700}};
        const int n = (int)(sizeof(cp) / sizeof(cp[0]));
        // dense Catmull-Rom samples, then a table x(z) at a fixed z step (z is monotonic along the axis)
        std::vector<vec2> dense;
        for (int i = 0; i + 1 < n; i++) {
            vec2 p0 = cp[std::max(0, i - 1)], p1 = cp[i], p2 = cp[i + 1], p3 = cp[std::min(n - 1, i + 2)];
            for (int k = 0; k < 40; k++) {
                float t = k / 40.f, t2 = t * t, t3 = t2 * t;
                dense.push_back((p1 * 2.f + (p2 - p0) * t + (p0 * 2.f - p1 * 5.f + p2 * 4.f - p3) * t2 + (p1 * 3.f - p0 - p2 * 3.f + p3) * t3) * 0.5f);
            }
        }
        dense.push_back(cp[n - 1]);
        int N = (int)((Z1 - Z0) / DZ) + 1;
        x.resize(N); s.resize(N); k.resize(N);
        size_t j = 0;
        for (int i = 0; i < N; i++) {
            float z = Z0 + i * DZ;
            while (j + 2 < dense.size() && dense[j + 1].y < z) j++;
            vec2 a = dense[j], b = dense[j + 1];
            float t = clampf((z - a.y) / std::max(1e-3f, b.y - a.y), 0.f, 1.f);
            x[i] = lerpf(a.x, b.x, t);
        }
        for (int i = 0; i < N; i++) {
            int i0 = std::max(0, i - 2), i1 = std::min(N - 1, i + 2);
            k[i] = (x[i1] - x[i0]) / ((i1 - i0) * DZ);
            s[i] = i == 0 ? 0.f : s[i - 1] + std::sqrt(DZ * DZ + (x[i] - x[i - 1]) * (x[i] - x[i - 1]));
        }
        sPillar = sampleS(PILLAR_Z);
        sMouth = sampleS(7440.f);
    }
    float idx(float z) const { return clampf((z - Z0) / DZ, 0.f, (float)(x.size() - 1) - 0.001f); }
    float sampleX(float z) const { float f = idx(z); int i = (int)f; return lerpf(x[i], x[i + 1], f - i); }
    float sampleK(float z) const { float f = idx(z); int i = (int)f; return lerpf(k[i], k[i + 1], f - i); }
    float sampleS(float z) const { float f = idx(z); int i = (int)f; return lerpf(s[i], s[i + 1], f - i); }
};

const Axis& axis() { static const Axis a; return a; }   // thread-safe static init (C++11)

// river surface along the axis: the plunge pool under the falls, then down to the sea
float surfAt(float s) {
    const Axis& A = axis();
    float t = clampf(s / std::max(1.f, A.sMouth), 0.f, 1.f);
    return lerpf(9.f, 0.35f, t) + 0.25f * std::sin(s * 0.021f) * (1.f - t);   // gentle pools and riffles
}

// Floor half-width (axis to wall foot). The basin around the spur is wide enough for two channels.
float floorHalfWidth(float s) {
    float fw = 15.f + 5.f * fbm2(s * 0.012f, 3.7f, 2, 3301);
    float k = 1.f - smoothstepf(30.f, 125.f, std::fabs(s - axis().sPillar));
    return lerpf(fw, PILLAR_R + 5.5f + 17.f, k);
}

float plateauTop(float x, float z) {
    float n = fbm2(x * 0.004f, z * 0.004f, 3, 3302);
    float p = TOP - 3.f + 9.f * n;
    // stepped like the rest of the canyons, but flat around the fortress so both bridgeheads are level
    float stepped = std::floor(p / 3.f) * 3.f + 3.f * smoothstepf(0.35f, 0.65f, p / 3.f - std::floor(p / 3.f));
    float kp = 1.f - smoothstepf(70.f, 170.f, length(vec2(x, z) - pillar()));
    return lerpf(stepped, TOP, kp);
}

float terraceF(float h, float step, float sharp) {
    float k = h / step, f = k - std::floor(k);
    return (std::floor(k) + smoothstepf(0.5f - sharp, 0.5f + sharp, f)) * step;
}

// all the shape numbers of a point, shared by the terrain and the water
struct Sample { float d, dn, s, fw, wr, surf, dp, noiseAmp; };
Sample sample(float x, float z) {
    Sample q;
    q.d = axisDistance(x, z, &q.s);
    q.fw = floorHalfWidth(q.s);
    q.wr = 8.f + 4.f * (fbm2(q.s * 0.02f, 9.1f, 2, 3303) * 0.5f + 0.5f);
    // erosion: alcoves, buttresses and fallen corners along the walls; quiet where the bridges land
    q.noiseAmp = smoothstepf(5.f, 18.f, std::fabs(q.s - axis().sPillar));
    q.dn = q.d + q.noiseAmp * (3.5f * fbm2(x * 0.035f, z * 0.035f, 3, 3304) + 1.2f * fbm2(x * 0.13f, z * 0.13f, 2, 3305));
    q.surf = surfAt(q.s);
    q.dp = length(vec2(x, z) - pillar());
    return q;
}

}  // namespace

float axisDistance(float x, float z, float* s) {
    const Axis& A = axis();
    if (z < HEAD_Z) {   // the closed head: a round cirque under the falls
        vec2 h(A.sampleX(HEAD_Z), HEAD_Z);
        if (s) *s = 0.f;
        return length(vec2(x, z) - h);
    }
    float cx = A.sampleX(z), k = A.sampleK(z);
    float inv = 1.f / std::sqrt(1.f + k * k);
    if (s) *s = A.sampleS(z) + (x - cx) * k * inv * inv;
    return std::fabs(x - cx) * inv;
}

float applyTerrain(float x, float z, float h0) {
    if (!near(x, z)) return h0;
    Sample q = sample(x, z);
    // the high plateau: full within ~170 m of the gorge, stepping down to the wild land by ~330 m
    float dPlat = q.d + 35.f * fbm2(x * 0.006f, z * 0.006f, 2, 3306);
    float M = 1.f - smoothstepf(170.f, 330.f, dPlat);
    if (M <= 0.f) return h0;
    float top = plateauTop(x, z);
    float hp = lerpf(h0, lerpf(std::max(h0, top), top, 1.f - smoothstepf(60.f, 140.f, q.d)), M);
    if (q.d > q.fw + q.wr + 8.f && q.dp > PILLAR_R + 12.f) return hp;
    // ---- gorge
    float foot = q.surf + 1.7f;   // top of the talus at the wall foot
    float h;
    if (q.dn >= q.fw + q.wr) h = hp;
    else if (q.dn > q.fw) {
        float u = (q.dn - q.fw) / q.wr;
        u = u * u * (3.f - 2.f * u) * 0.35f + u * 0.65f;   // softened toe and rim, straight face between
        h = foot + terraceF((hp - foot) * u, 7.5f, 0.3f);   // beds of sandstone: risers and thin ledges
        h = std::min(h, hp);
    } else {
        float edge = q.fw - q.dn;   // distance to the wall foot
        float pe = q.dp - (PILLAR_R + 5.5f);
        edge = std::min(edge, pe);
        if (edge < 3.5f) h = q.surf + 0.15f + (3.5f - std::max(edge, 0.f)) * 0.45f + 0.35f * fbm2(x * 0.3f, z * 0.3f, 2, 3307);   // gravel and talus
        else h = q.surf - 0.25f - std::min(2.6f, (edge - 3.5f) * 0.42f) - (q.s < 30.f ? 1.5f : 0.f);   // the bed (deeper plunge pool)
    }
    // ---- the spur of the fortress
    if (q.dp < PILLAR_R + 14.f) {
        // eroded flanks: buttresses and hollows, except where the two viaducts land
        vec2 tg = normalize(vec2(axis().sampleK(PILLAR_Z), 1.f));
        float offLine = std::fabs(dot(vec2(x, z) - pillar(), tg));
        float amp = smoothstepf(5.f, 13.f, offLine);
        float ang = std::atan2(z - PILLAR_Z, x - PILLAR_X);
        float gully = std::fabs(fbm2(ang * 7.f, 1.7f, 2, 3322)) * 2.f - 0.6f;   // vertical ravines and ribs down the flanks
        float dpn = q.dp + amp * clampf(4.2f * fbm2(x * 0.04f, z * 0.04f, 3, 3320) + 1.2f * fbm2(x * 0.17f, z * 0.17f, 2, 3321) + 2.4f * gully, -4.f, 6.f);   // never closer than 4 m: the channels stay open
        float t = q.dp <= PILLAR_R ? 0.f : clampf((dpn - PILLAR_R) / (5.5f + 3.f * amp), 0.f, 1.f);
        float hs = TOP + 0.15f * (1.f - (q.dp / PILLAR_R) * (q.dp / PILLAR_R));
        if (t > 0.f) hs = foot + terraceF((TOP - foot) * (1.f - std::pow(t, 0.85f)), 7.5f, 0.3f);
        if (t < 1.f) h = std::max(h, hs);
    }
    return h;
}

float waterSurface(float x, float z, vec2* flow) {
    if (flow) *flow = vec2(0, 0);
    if (!near(x, z) || z > 7600.f) return -1e9f;
    Sample q = sample(x, z);
    if (q.dn > q.fw + 1.f || q.dp < PILLAR_R + 4.f) return -1e9f;
    if (flow) {
        float k = axis().sampleK(z);
        vec2 dir = normalize(vec2(k, 1.f));
        float narrow = 1.f - smoothstepf(30.f, 110.f, std::fabs(q.s - axis().sPillar));   // squeezed around the spur
        float sp = (0.45f + 0.3f * narrow) * (q.s < 25.f ? 0.4f : 1.f);   // still in the plunge pool
        *flow = dir * sp;
    }
    return q.surf;
}

bool blocksSea(float x, float z) {
    if (!near(x, z)) return false;
    float s;
    float d = axisDistance(x, z, &s);
    if (d > floorHalfWidth(s) + 45.f) return false;   // the plateau and the open land around
    return s < axis().sMouth - 25.f;
}

float gorgeFloorAmount(float x, float z) {
    if (!near(x, z)) return 0.f;
    float s;
    float d = axisDistance(x, z, &s);
    return 1.f - smoothstepf(floorHalfWidth(s), floorHalfWidth(s) + 30.f, d);
}

vec3 strataTint(float x, float y, float z) {
    // beds of 0.6-3 m: a warped stack of light, dark and pale-cream layers (sandstone, mudstone, ash)
    float w = y + 2.2f * fbm2(x * 0.008f, z * 0.008f, 2, 3310) + 0.6f * fbm2(x * 0.05f, z * 0.05f, 2, 3311);
    float b1 = std::sin(w * 1.15f) * 0.5f + 0.5f, b2 = std::sin(w * 0.37f + 1.3f) * 0.5f + 0.5f, b3 = std::sin(w * 2.9f) * 0.5f + 0.5f;
    vec3 c = lerp(vec3(0.84f, 0.7f, 0.64f), vec3(1.08f, 1.0f, 0.92f), smoothstepf(0.2f, 0.8f, b1));
    c = lerp(c, vec3(1.22f, 1.14f, 1.02f), smoothstepf(0.86f, 0.97f, b2) * 0.8f);   // pale beds
    c *= 0.94f + 0.08f * b3;
    return c;
}

const Bridge& bridge(int i) {
    static const std::array<Bridge, 2> b = [] {
        std::array<Bridge, 2> r;
        float k = axis().sampleK(PILLAR_Z);
        vec2 t = normalize(vec2(k, 1.f));
        vec2 perp(t.y, -t.x);   // points east (+x)
        vec2 c = pillar();
        r[0] = {c - perp * (PILLAR_R - 4.f), c - perp * 72.f};   // west
        r[1] = {c + perp * (PILLAR_R - 4.f), c + perp * 72.f};   // east
        return r;
    }();
    return b[i & 1];
}

float bridgeDeckY() { return TOP + 0.3f; }

float deckAt(float x, float z) {
    if (std::fabs(z - PILLAR_Z) > 26.f || std::fabs(x - PILLAR_X) > 80.f) return -1e9f;
    for (int i = 0; i < 2; i++) {
        const Bridge& b = bridge(i);
        vec2 ab = b.b - b.a;
        float L = length(ab);
        vec2 d = ab / L;
        vec2 p = vec2(x, z) - b.a;
        float along = p.x * d.x + p.y * d.y, across = p.x * d.y - p.y * d.x;
        if (along > -1.f && along < L + 1.f && std::fabs(across) < BRIDGE_HALF_W) return bridgeDeckY();
    }
    return -1e9f;
}

const Falls& falls() {
    static const Falls f = [] {
        Falls r;
        r.c = vec2(axis().sampleX(HEAD_Z), HEAD_Z);
        r.a0 = -PI / 2 - 0.2f; r.a1 = -PI / 2 + 0.16f;   // a cleft in the north wall of the cirque
        r.lipY = 52.f;
        r.poolY = surfAt(0.f);
        // where the wall reaches the lip height along the middle of the sheet
        float am = (r.a0 + r.a1) * 0.5f;
        vec2 dir(std::cos(am), std::sin(am));
        r.lipD = 30.f;
        for (float d = 5.f; d < 60.f; d += 0.25f) { vec2 p = r.c + dir * d; if (applyTerrain(p.x, p.y, 0.f) > r.lipY) { r.lipD = d - 0.6f; break; } }
        r.footD = floorHalfWidth(0.f) - 5.f;
        r.radius = r.lipD;
        return r;
    }();
    return f;
}

}  // namespace faille
}  // namespace lk
