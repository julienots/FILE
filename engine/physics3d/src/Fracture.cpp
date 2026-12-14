#include "agr/physics3d/Fracture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace agr {
namespace {

using math::Vec2;
using math::Vec3;

// ------------------------------------------------------------------ double-precision helpers

struct DVec3 {
    double x = 0, y = 0, z = 0;
};

DVec3 toD(Vec3 v) {
    return {v.x, v.y, v.z};
}
DVec3 operator-(DVec3 a, DVec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
DVec3 operator+(DVec3 a, DVec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
DVec3 operator*(DVec3 a, double s) {
    return {a.x * s, a.y * s, a.z * s};
}
double ddot(DVec3 a, DVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
DVec3 dcross(DVec3 a, DVec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// ------------------------------------------------------------------ deterministic PRNG

/// SplitMix64: identical sequence on every compiler / standard library.
struct SplitMix64 {
    u64 state;
    u64 next() {
        u64 z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    /// Uniform in [0, 1).
    float uniform() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); }
};

// ------------------------------------------------------------------ convex hull

struct HullTri {
    u32 a, b, c;
    DVec3 n;   ///< Unit outward normal.
    double d;  ///< Plane offset: dot(n, x) == d on the face.
};

HullTri makeHullTri(std::span<const Vec3> pts, u32 a, u32 b, u32 c) {
    const DVec3 pa = toD(pts[a]);
    DVec3 n = dcross(toD(pts[b]) - pa, toD(pts[c]) - pa);
    const double len = std::sqrt(ddot(n, n));
    if (len > 0.0) n = n * (1.0 / len);
    return {a, b, c, n, ddot(n, pa)};
}

double boundsDiagonal(std::span<const Vec3> pts) {
    if (pts.empty()) return 0.0;
    Vec3 lo = pts[0], hi = pts[0];
    for (const Vec3& p : pts) {
        lo = math::min(lo, p);
        hi = math::max(hi, p);
    }
    return std::sqrt(ddot(toD(hi - lo), toD(hi - lo)));
}

/// Quickhull in double precision. `pts` should be free of exact duplicates.
/// Points closer than `eps` to a face plane count as inside (coplanar points are not hull vertices).
/// Robustness: the farthest outside point is always added first, the visible region is grown from
/// one face across adjacency, and a point whose horizon is not a single simple loop (possible only
/// for near-coplanar configurations) is skipped instead of corrupting the hull (error below eps).
/// Returns false for fewer than 4 points or a flat / collinear set.
bool buildHull(std::span<const Vec3> pts, double eps, std::vector<HullTri>& out) {
    out.clear();
    const u32 n = static_cast<u32>(pts.size());
    if (n < 4) return false;

    // Initial tetrahedron from the axis extremes.
    std::array<u32, 6> ext{};
    for (u32 i = 1; i < n; ++i) {
        for (usize axis = 0; axis < 3; ++axis) {
            const int ax = static_cast<int>(axis);
            if (pts[i][ax] < pts[ext[axis * 2]][ax]) ext[axis * 2] = i;
            if (pts[i][ax] > pts[ext[axis * 2 + 1]][ax]) ext[axis * 2 + 1] = i;
        }
    }
    u32 i0 = 0, i1 = 0;
    double best = -1.0;
    for (u32 a : ext) {
        for (u32 b : ext) {
            const DVec3 d = toD(pts[a]) - toD(pts[b]);
            if (ddot(d, d) > best) {
                best = ddot(d, d);
                i0 = a;
                i1 = b;
            }
        }
    }
    if (best <= eps * eps) return false;
    const DVec3 p0 = toD(pts[i0]);
    const DVec3 dir = toD(pts[i1]) - p0;
    u32 i2 = 0;
    best = -1.0;
    for (u32 i = 0; i < n; ++i) {
        const DVec3 c = dcross(dir, toD(pts[i]) - p0);
        if (ddot(c, c) > best) {
            best = ddot(c, c);
            i2 = i;
        }
    }
    if (best / ddot(dir, dir) <= eps * eps) return false;
    DVec3 nrm = dcross(dir, toD(pts[i2]) - p0);
    nrm = nrm * (1.0 / std::sqrt(ddot(nrm, nrm)));
    u32 i3 = 0;
    best = -1.0;
    for (u32 i = 0; i < n; ++i) {
        const double dist = std::fabs(ddot(nrm, toD(pts[i]) - p0));
        if (dist > best) {
            best = dist;
            i3 = i;
        }
    }
    if (best <= eps) return false;

    struct Face {
        HullTri tri;
        std::array<u32, 3> nb;  ///< nb[k]: face across edge (v[k], v[k+1]).
        bool alive;
        u32 visit;
    };
    std::vector<Face> faces;
    auto vertexOf = [](const HullTri& t, u32 k) { return k == 0 ? t.a : (k == 1 ? t.b : t.c); };

    const DVec3 center = (toD(pts[i0]) + toD(pts[i1]) + toD(pts[i2]) + toD(pts[i3])) * 0.25;
    const std::array<std::array<u32, 3>, 4> tetra{{{i0, i1, i2}, {i0, i1, i3}, {i0, i2, i3}, {i1, i2, i3}}};
    for (const auto& t : tetra) {
        HullTri f = makeHullTri(pts, t[0], t[1], t[2]);
        if (ddot(f.n, center) - f.d > 0.0) f = makeHullTri(pts, t[0], t[2], t[1]);
        faces.push_back({f, {0, 0, 0}, true, 0});
    }
    for (u32 f = 0; f < 4; ++f) {
        for (u32 k = 0; k < 3; ++k) {
            const u32 a = vertexOf(faces[f].tri, k), b = vertexOf(faces[f].tri, (k + 1) % 3);
            for (u32 g = 0; g < 4; ++g) {
                for (u32 m = 0; m < 3 && g != f; ++m) {
                    if (vertexOf(faces[g].tri, m) == b && vertexOf(faces[g].tri, (m + 1) % 3) == a) faces[f].nb[k] = g;
                }
            }
        }
    }

    // Outside sets: each point remembers one face it is above and its distance to it.
    constexpr u32 kNone = ~0u;
    std::vector<u32> owner(n, kNone);
    std::vector<double> height(n, 0.0);
    auto assign = [&](u32 i, u32 firstFace, u32 endFace) {
        const DVec3 p = toD(pts[i]);
        owner[i] = kNone;
        double h = eps;
        for (u32 f = firstFace; f < endFace; ++f) {
            if (!faces[f].alive) continue;
            const double d = ddot(faces[f].tri.n, p) - faces[f].tri.d;
            if (d > h) {
                h = d;
                owner[i] = f;
            }
        }
        height[i] = h;
    };
    for (u32 i = 0; i < n; ++i) {
        if (i != i0 && i != i1 && i != i2 && i != i3) assign(i, 0, 4);
    }

    std::vector<u32> visible, stack;
    std::vector<std::pair<u32, u32>> horizon;  ///< (face, edge index) of visible faces bordering the horizon.
    u32 visitMark = 0;
    for (;;) {
        u32 eye = kNone;
        double far = 0.0;
        for (u32 i = 0; i < n; ++i) {
            if (owner[i] != kNone && height[i] > far) {
                far = height[i];
                eye = i;
            }
        }
        if (eye == kNone) break;
        const DVec3 p = toD(pts[eye]);

        // Visible region: flood fill from the owner face.
        ++visitMark;
        visible.clear();
        horizon.clear();
        stack.assign(1, owner[eye]);
        faces[owner[eye]].visit = visitMark;
        while (!stack.empty()) {
            const u32 f = stack.back();
            stack.pop_back();
            visible.push_back(f);
            for (u32 k = 0; k < 3; ++k) {
                const u32 g = faces[f].nb[k];
                if (faces[g].visit == visitMark) continue;
                if (ddot(faces[g].tri.n, p) - faces[g].tri.d > eps) {
                    faces[g].visit = visitMark;
                    stack.push_back(g);
                } else {
                    horizon.emplace_back(f, k);
                }
            }
        }
        // A horizon edge can be found twice if its outer face was reached from two visible faces;
        // only edges whose outer face is not visible count.
        horizon.erase(std::remove_if(horizon.begin(), horizon.end(),
                                     [&](const std::pair<u32, u32>& e) {
                                         return faces[faces[e.first].nb[e.second]].visit == visitMark;
                                     }),
                      horizon.end());
        // The horizon must be one simple loop: every vertex starts and ends exactly one edge.
        bool simple = horizon.size() >= 3;
        for (usize x = 0; x < horizon.size() && simple; ++x) {
            const u32 ax = vertexOf(faces[horizon[x].first].tri, horizon[x].second);
            for (usize y = x + 1; y < horizon.size() && simple; ++y) {
                simple = ax != vertexOf(faces[horizon[y].first].tri, horizon[y].second);
            }
        }
        if (!simple) {
            owner[eye] = kNone;  // Skip this (near-coplanar) point.
            continue;
        }

        const u32 firstNew = static_cast<u32>(faces.size());
        for (const auto& [f, k] : horizon) {
            const u32 a = vertexOf(faces[f].tri, k), b = vertexOf(faces[f].tri, (k + 1) % 3);
            const u32 outer = faces[f].nb[k];
            const u32 nf = static_cast<u32>(faces.size());
            faces.push_back({makeHullTri(pts, a, b, eye), {outer, kNone, kNone}, true, 0});
            for (u32 m = 0; m < 3; ++m) {
                if (faces[outer].nb[m] == f) faces[outer].nb[m] = nf;
            }
        }
        const u32 endNew = static_cast<u32>(faces.size());
        for (u32 f = firstNew; f < endNew; ++f) {
            // Edge (b, eye) twins the new face starting at b; edge (eye, a) twins the one ending at a.
            const u32 a = faces[f].tri.a, b = faces[f].tri.b;
            for (u32 g = firstNew; g < endNew; ++g) {
                if (faces[g].tri.a == b) faces[f].nb[1] = g;
                if (faces[g].tri.b == a) faces[f].nb[2] = g;
            }
        }
        for (u32 f : visible) faces[f].alive = false;
        owner[eye] = kNone;
        for (u32 i = 0; i < n; ++i) {
            if (owner[i] != kNone && !faces[owner[i]].alive) assign(i, firstNew, endNew);
        }
    }

    for (const Face& f : faces) {
        if (f.alive) out.push_back(f.tri);
    }
    return out.size() >= 4;
}

/// Sorted unique positions (exact duplicates removed); `source[k]` = first input index of unique point k.
void uniquePoints(std::span<const Vec3> pts, std::span<const u32> candidates, std::vector<Vec3>& out,
                  std::vector<u32>& source) {
    std::vector<u32> order(candidates.begin(), candidates.end());
    std::sort(order.begin(), order.end(), [&](u32 a, u32 b) {
        const Vec3 &pa = pts[a], &pb = pts[b];
        if (pa.x != pb.x) return pa.x < pb.x;
        if (pa.y != pb.y) return pa.y < pb.y;
        if (pa.z != pb.z) return pa.z < pb.z;
        return a < b;
    });
    out.clear();
    source.clear();
    for (u32 idx : order) {
        if (!out.empty() && out.back() == pts[idx]) continue;
        out.push_back(pts[idx]);
        source.push_back(idx);
    }
}

double hullVolume(std::span<const Vec3> pts, const std::vector<HullTri>& faces) {
    const DVec3 ref = toD(pts[faces[0].a]);
    double v = 0.0;
    for (const HullTri& f : faces) {
        v += ddot(toD(pts[f.a]) - ref, dcross(toD(pts[f.b]) - ref, toD(pts[f.c]) - ref));
    }
    return v / 6.0;
}

// ------------------------------------------------------------------ convex polyhedron clipping

struct Vtx {
    Vec3 p;
    Vec2 uv;
};

/// Convex polyhedron as a list of convex polygons (each with its own vertex copies).
struct Poly {
    std::vector<Vtx> verts;
    std::vector<u32> faceStart{0};  ///< faceCount() + 1 entries.

    void clear() {
        verts.clear();
        faceStart.clear();
        faceStart.push_back(0);
    }
    u32 faceCount() const { return static_cast<u32>(faceStart.size()) - 1u; }
};

/// Planar projection on the plane of the dominant axis of `n`, scaled to the mesh's texel density.
Vec2 planarUv(Vec3 p, Vec3 n, float uvPerMeter) {
    const float ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
    if (ax >= ay && ax >= az) return Vec2{p.z, p.y} * uvPerMeter;
    if (ay >= az) return Vec2{p.x, p.z} * uvPerMeter;
    return Vec2{p.x, p.y} * uvPerMeter;
}

struct ClipScratch {
    std::vector<float> dist;
    std::vector<Vtx> cap;
    std::vector<std::pair<float, u32>> angles;
};

enum class ClipResult { Unchanged, Clipped, Empty };

/// Keeps the part of `in` where dot(n, x) <= d and closes the cut with a cap polygon.
ClipResult clipPoly(const Poly& in, Vec3 n, float d, float eps, float uvPerMeter, Poly& out, ClipScratch& sc) {
    sc.dist.resize(in.verts.size());
    bool anyOut = false, anyIn = false;
    for (usize i = 0; i < in.verts.size(); ++i) {
        const float s = math::dot(n, in.verts[i].p) - d;
        sc.dist[i] = s;
        anyOut |= s > eps;
        anyIn |= s < -eps;
    }
    if (!anyOut) return ClipResult::Unchanged;
    if (!anyIn) return ClipResult::Empty;

    out.clear();
    sc.cap.clear();
    for (u32 f = 0; f < in.faceCount(); ++f) {
        const u32 start = in.faceStart[f], count = in.faceStart[f + 1] - start;
        const usize before = out.verts.size();
        for (u32 i = 0; i < count; ++i) {
            const u32 ci = start + i, ni = start + (i + 1) % count;
            const float sc0 = sc.dist[ci], sn = sc.dist[ni];
            if (sc0 <= eps) {
                out.verts.push_back(in.verts[ci]);
                if (sc0 >= -eps) sc.cap.push_back(in.verts[ci]);
            }
            if ((sc0 < -eps && sn > eps) || (sc0 > eps && sn < -eps)) {
                // Interpolate from the inside vertex toward the outside one, so that the two faces
                // sharing this edge compute bit-identical points.
                const u32 ii = sc0 < 0.0f ? ci : ni, oi = sc0 < 0.0f ? ni : ci;
                const float t = sc.dist[ii] / (sc.dist[ii] - sc.dist[oi]);
                const Vtx& a = in.verts[ii];
                const Vtx& b = in.verts[oi];
                const Vtx x{a.p + (b.p - a.p) * t, a.uv + (b.uv - a.uv) * t};
                out.verts.push_back(x);
                sc.cap.push_back(x);
            }
        }
        if (out.verts.size() - before >= 3) {
            out.faceStart.push_back(static_cast<u32>(out.verts.size()));
        } else {
            out.verts.resize(before);
        }
    }

    // Cap: the section of a convex polyhedron is a convex polygon; order its points by angle.
    const float eps2 = eps * eps;
    usize unique = 0;
    for (usize i = 0; i < sc.cap.size(); ++i) {
        bool dup = false;
        for (usize j = 0; j < unique && !dup; ++j) dup = math::lengthSquared(sc.cap[j].p - sc.cap[i].p) <= eps2;
        if (!dup) sc.cap[unique++] = sc.cap[i];
    }
    sc.cap.resize(unique);
    if (unique >= 3) {
        Vec3 c{0.0f};
        for (const Vtx& v : sc.cap) c += v.p;
        c = c / static_cast<float>(unique);
        const Vec3 helper = std::fabs(n.x) < 0.6f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 u = math::normalize(math::cross(n, helper));
        const Vec3 v = math::cross(n, u);  // u x v == n: increasing angle is CCW seen from outside.
        sc.angles.clear();
        for (u32 i = 0; i < unique; ++i) {
            const Vec3 r = sc.cap[i].p - c;
            sc.angles.emplace_back(std::atan2(math::dot(r, v), math::dot(r, u)), i);
        }
        std::sort(sc.angles.begin(), sc.angles.end());
        for (const auto& [angle, idx] : sc.angles) {
            (void)angle;
            const Vec3 p = sc.cap[idx].p;
            out.verts.push_back({p, planarUv(p, n, uvPerMeter)});
        }
        out.faceStart.push_back(static_cast<u32>(out.verts.size()));
    }
    return out.faceCount() >= 4 ? ClipResult::Clipped : ClipResult::Empty;
}

// ------------------------------------------------------------------ piece output

struct PieceScratch {
    std::vector<u32> order;
    std::vector<u32> posId;     ///< Per vertex instance: welded position id.
    std::vector<Vec3> upos;     ///< Welded positions.
    std::vector<i32> firstOut;  ///< Per position id: first output vertex using it (-1 = none).
    std::vector<i32> nextOut;   ///< Per output vertex: next output vertex with the same position.
    std::vector<u32> outPid;    ///< Per output vertex: its position id.
    std::vector<u32> poly;      ///< Instances of the current face after removing repeated positions.
    std::vector<u32> polyOut;   ///< Output vertex of each entry of `poly`.
    std::vector<std::pair<std::array<u32, 3>, u32>> triKeys;
    std::vector<u64> edges;
    std::vector<u32> keep;
    std::vector<HullTri> hull;
    std::vector<Vec3> hullInput;
    std::vector<u32> hullSource;
    std::vector<u32> hullCandidates;
};

/// Triangle as position ids, rotated so that the smallest id comes first.
std::array<u32, 3> canonicalTri(u32 a, u32 b, u32 c) {
    if (a < b && a < c) return {a, b, c};
    if (b < c) return {b, c, a};
    return {c, a, b};
}

/// Removes pairs of opposite triangles (zero-volume fins left by near-degenerate faces).
void removeOppositePairs(FractureMesh& mesh, PieceScratch& ps) {
    const usize triCount = mesh.indices.size() / 3;
    ps.triKeys.clear();
    for (usize t = 0; t < triCount; ++t) {
        const u32 a = ps.outPid[mesh.indices[t * 3]], b = ps.outPid[mesh.indices[t * 3 + 1]],
                  c = ps.outPid[mesh.indices[t * 3 + 2]];
        ps.triKeys.emplace_back(canonicalTri(a, b, c), static_cast<u32>(t));
    }
    std::sort(ps.triKeys.begin(), ps.triKeys.end());
    ps.keep.assign(triCount, 1u);
    bool removed = false;
    for (const auto& [key, t] : ps.triKeys) {
        if (!ps.keep[t]) continue;
        const std::array<u32, 3> reversed = canonicalTri(key[0], key[2], key[1]);
        auto it = std::lower_bound(ps.triKeys.begin(), ps.triKeys.end(), std::make_pair(reversed, 0u));
        for (; it != ps.triKeys.end() && it->first == reversed; ++it) {
            if (ps.keep[it->second] && it->second != t) {
                ps.keep[it->second] = 0u;
                ps.keep[t] = 0u;
                removed = true;
                break;
            }
        }
    }
    if (!removed) return;
    usize w = 0;
    for (usize t = 0; t < triCount; ++t) {
        if (!ps.keep[t]) continue;
        for (usize k = 0; k < 3; ++k) mesh.indices[w * 3 + k] = mesh.indices[t * 3 + k];
        ++w;
    }
    mesh.indices.resize(w * 3);
}

/// True when every directed edge (in position ids) is used once and its twin exists.
bool isClosedManifold(const FractureMesh& mesh, PieceScratch& ps) {
    ps.edges.clear();
    for (usize t = 0; t + 2 < mesh.indices.size(); t += 3) {
        for (usize k = 0; k < 3; ++k) {
            const u32 a = ps.outPid[mesh.indices[t + k]], b = ps.outPid[mesh.indices[t + (k + 1) % 3]];
            ps.edges.push_back((u64(a) << 32) | b);
        }
    }
    std::sort(ps.edges.begin(), ps.edges.end());
    for (usize i = 0; i < ps.edges.size(); ++i) {
        if (i + 1 < ps.edges.size() && ps.edges[i + 1] == ps.edges[i]) return false;
        const u64 twin = (ps.edges[i] << 32) | (ps.edges[i] >> 32);
        if (!std::binary_search(ps.edges.begin(), ps.edges.end(), twin)) return false;
    }
    return !ps.edges.empty();
}

/// UV of point `p` on face `f` of `poly`: the affine map defined by three spread-out face vertices.
Vec2 faceUv(const Poly& poly, u32 f, Vec3 p) {
    const u32 start = poly.faceStart[f], end = poly.faceStart[f + 1];
    const Vtx& a = poly.verts[start];
    u32 bi = start;
    float best = -1.0f;
    for (u32 i = start; i < end; ++i) {
        const float d = math::lengthSquared(poly.verts[i].p - a.p);
        if (d > best) {
            best = d;
            bi = i;
        }
    }
    const Vtx& b = poly.verts[bi];
    u32 ci = start;
    best = -1.0f;
    for (u32 i = start; i < end; ++i) {
        const float d = math::lengthSquared(math::cross(b.p - a.p, poly.verts[i].p - a.p));
        if (d > best) {
            best = d;
            ci = i;
        }
    }
    const Vtx& c = poly.verts[ci];
    const Vec3 n = math::cross(b.p - a.p, c.p - a.p);
    const float nn = math::dot(n, n);
    if (!(nn > 0.0f)) return a.uv;
    const float wa = math::dot(math::cross(c.p - b.p, p - b.p), n) / nn;
    const float wb = math::dot(math::cross(a.p - c.p, p - c.p), n) / nn;
    return a.uv * wa + b.uv * wb + c.uv * (1.0f - wa - wb);
}

/// Welds, triangulates and measures a polyhedron. For a convex polyhedron whose polygon soup does not
/// weld into a closed surface (near-degenerate slivers), the surface is rebuilt from the convex hull of
/// its vertices, with UVs taken from the matching face. Returns the volume (<= 0 when degenerate).
double buildPiece(const Poly& poly, float eps, bool convex, PieceScratch& ps, FracturePiece& piece) {
    const u32 nv = static_cast<u32>(poly.verts.size());
    piece = FracturePiece{};
    if (nv < 4) return 0.0;

    // Weld positions: sweep along x, merge points within eps (deterministic order).
    ps.order.resize(nv);
    std::iota(ps.order.begin(), ps.order.end(), 0u);
    std::sort(ps.order.begin(), ps.order.end(), [&](u32 a, u32 b) {
        const float xa = poly.verts[a].p.x, xb = poly.verts[b].p.x;
        return xa != xb ? xa < xb : a < b;
    });
    ps.posId.assign(nv, ~0u);
    ps.upos.clear();
    const float eps2 = eps * eps;
    for (u32 k = 0; k < nv; ++k) {
        const u32 i = ps.order[k];
        if (ps.posId[i] != ~0u) continue;
        const u32 id = static_cast<u32>(ps.upos.size());
        const Vec3 p = poly.verts[i].p;
        ps.upos.push_back(p);
        ps.posId[i] = id;
        for (u32 m = k + 1; m < nv; ++m) {
            const u32 j = ps.order[m];
            if (poly.verts[j].p.x - p.x > eps) break;
            if (ps.posId[j] == ~0u && math::lengthSquared(poly.verts[j].p - p) <= eps2) ps.posId[j] = id;
        }
    }
    const u32 weldedCount = static_cast<u32>(ps.upos.size());
    ps.firstOut.assign(weldedCount, -1);
    ps.nextOut.clear();
    ps.outPid.clear();

    FractureMesh& mesh = piece.mesh;
    const std::vector<Vec3>* positionSource = &ps.upos;
    // Output vertex for (position id, uv): shared when the uv matches (no seam).
    auto outVertex = [&](u32 pid, Vec2 uv) -> u32 {
        for (i32 o = ps.firstOut[pid]; o >= 0; o = ps.nextOut[static_cast<usize>(o)]) {
            const Vec2 q = mesh.uvs[static_cast<usize>(o)];
            if (std::fabs(q.x - uv.x) <= 1e-6f && std::fabs(q.y - uv.y) <= 1e-6f) return static_cast<u32>(o);
        }
        const u32 o = static_cast<u32>(mesh.positions.size());
        mesh.positions.push_back((*positionSource)[pid]);
        mesh.uvs.push_back(uv);
        ps.nextOut.push_back(ps.firstOut[pid]);
        ps.outPid.push_back(pid);
        ps.firstOut[pid] = static_cast<i32>(o);
        return o;
    };
    auto emitTri = [&](u32 a, u32 b, u32 c) {
        if (ps.outPid[a] == ps.outPid[b] || ps.outPid[b] == ps.outPid[c] || ps.outPid[a] == ps.outPid[c]) return;
        mesh.indices.push_back(a);
        mesh.indices.push_back(b);
        mesh.indices.push_back(c);
    };

    for (u32 f = 0; f < poly.faceCount(); ++f) {
        ps.poly.clear();
        for (u32 i = poly.faceStart[f]; i < poly.faceStart[f + 1]; ++i) {
            if (ps.poly.empty() || ps.posId[ps.poly.back()] != ps.posId[i]) ps.poly.push_back(i);
        }
        while (ps.poly.size() > 1 && ps.posId[ps.poly.back()] == ps.posId[ps.poly.front()]) ps.poly.pop_back();
        const usize k = ps.poly.size();
        if (k < 3) continue;
        // Collinear vertices (e.g. a cut crossing the diagonal of a quad) make a vertex fan degenerate.
        bool collinear = false;
        for (usize m = 0; m < k && !collinear; ++m) {
            const Vec3 a = ps.upos[ps.posId[ps.poly[(m + k - 1) % k]]];
            const Vec3 b = ps.upos[ps.posId[ps.poly[m]]];
            const Vec3 c = ps.upos[ps.posId[ps.poly[(m + 1) % k]]];
            const Vec3 e1 = b - a, e2 = c - b;
            collinear =
                math::lengthSquared(math::cross(e1, e2)) <= 1e-8f * math::lengthSquared(e1) * math::lengthSquared(e2);
        }
        ps.polyOut.clear();
        for (u32 inst : ps.poly) ps.polyOut.push_back(outVertex(ps.posId[inst], poly.verts[inst].uv));
        if (!collinear) {
            for (usize m = 1; m + 1 < k; ++m) emitTri(ps.polyOut[0], ps.polyOut[m], ps.polyOut[m + 1]);
        } else {
            // Fan around the face centroid (strictly inside a convex polygon).
            Vec3 c{0.0f};
            Vec2 uv{0.0f};
            for (u32 inst : ps.poly) {
                c += ps.upos[ps.posId[inst]];
                uv += poly.verts[inst].uv;
            }
            c = c / static_cast<float>(k);
            uv = uv / static_cast<float>(k);
            const u32 cid = static_cast<u32>(ps.upos.size());
            ps.upos.push_back(c);
            ps.firstOut.push_back(-1);
            const u32 co = outVertex(cid, uv);
            for (usize m = 0; m < k; ++m) emitTri(co, ps.polyOut[m], ps.polyOut[(m + 1) % k]);
        }
    }
    removeOppositePairs(mesh, ps);

    // Collider: extreme vertices only (points on faces / edges are dropped by the hull).
    ps.hullCandidates.resize(weldedCount);
    std::iota(ps.hullCandidates.begin(), ps.hullCandidates.end(), 0u);
    uniquePoints(std::span<const Vec3>(ps.upos.data(), weldedCount), ps.hullCandidates, ps.hullInput, ps.hullSource);
    const double scale = boundsDiagonal(ps.hullInput);
    const bool hullOk = buildHull(ps.hullInput, scale * 1e-6, ps.hull);

    if (convex && hullOk && !isClosedManifold(mesh, ps)) {
        // Fallback: the hull triangles, each textured by the polygon face it lies on.
        mesh = FractureMesh{};
        positionSource = &ps.hullInput;
        ps.firstOut.assign(ps.hullInput.size(), -1);
        ps.nextOut.clear();
        ps.outPid.clear();
        for (const HullTri& t : ps.hull) {
            const Vec3 tn{static_cast<float>(t.n.x), static_cast<float>(t.n.y), static_cast<float>(t.n.z)};
            const Vec3 tc = (ps.hullInput[t.a] + ps.hullInput[t.b] + ps.hullInput[t.c]) / 3.0f;
            u32 bestFace = 0;
            float bestScore = 1e30f;
            for (u32 f = 0; f < poly.faceCount(); ++f) {
                // Newell normal of the face polygon.
                Vec3 fn{0.0f};
                const u32 start = poly.faceStart[f], end = poly.faceStart[f + 1];
                for (u32 i = start; i < end; ++i) {
                    const Vec3 a = poly.verts[i].p, b = poly.verts[i + 1 < end ? i + 1 : start].p;
                    fn += Vec3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
                }
                fn = math::normalize(fn);
                const float score = (1.0f - math::dot(fn, tn)) * static_cast<float>(scale) +
                                    std::fabs(math::dot(fn, tc - poly.verts[start].p));
                if (score < bestScore) {
                    bestScore = score;
                    bestFace = f;
                }
            }
            const u32 o0 = outVertex(t.a, faceUv(poly, bestFace, ps.hullInput[t.a]));
            const u32 o1 = outVertex(t.b, faceUv(poly, bestFace, ps.hullInput[t.b]));
            const u32 o2 = outVertex(t.c, faceUv(poly, bestFace, ps.hullInput[t.c]));
            emitTri(o0, o1, o2);
        }
    }
    if (mesh.indices.empty()) return 0.0;

    // Volume and centroid (tetrahedra from a reference vertex, in double).
    const DVec3 ref = toD(mesh.positions[mesh.indices[0]]);
    double vol = 0.0;
    DVec3 acc{};
    for (usize t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const DVec3 a = toD(mesh.positions[mesh.indices[t]]) - ref;
        const DVec3 b = toD(mesh.positions[mesh.indices[t + 1]]) - ref;
        const DVec3 c = toD(mesh.positions[mesh.indices[t + 2]]) - ref;
        const double v = ddot(a, dcross(b, c));
        vol += v;
        acc = acc + (a + b + c) * v;
    }
    vol /= 6.0;
    if (!(vol > 0.0)) return vol;
    const DVec3 cen = ref + acc * (1.0 / (24.0 * vol));
    piece.center = Vec3{static_cast<float>(cen.x), static_cast<float>(cen.y), static_cast<float>(cen.z)};
    piece.volume = static_cast<float>(vol);
    for (Vec3& p : mesh.positions) p -= piece.center;

    if (hullOk) {
        ps.hullCandidates.clear();
        for (const HullTri& t : ps.hull) {
            ps.hullCandidates.push_back(t.a);
            ps.hullCandidates.push_back(t.b);
            ps.hullCandidates.push_back(t.c);
        }
        std::sort(ps.hullCandidates.begin(), ps.hullCandidates.end());
        ps.hullCandidates.erase(std::unique(ps.hullCandidates.begin(), ps.hullCandidates.end()),
                                ps.hullCandidates.end());
        for (u32 i : ps.hullCandidates) piece.hull.push_back(ps.hullInput[i] - piece.center);
    } else {
        for (const Vec3& p : ps.hullInput) piece.hull.push_back(p - piece.center);
    }
    return vol;
}

// ------------------------------------------------------------------ solid preparation

struct Solid {
    Poly poly;                  ///< Convex solid to fracture (input faces, or its convex hull).
    std::vector<Vec3> hullPts;  ///< Unique points of the input (hull indices refer to them).
    std::vector<HullTri> hullFaces;
    Vec3 lo{0.0f}, hi{0.0f};
    float scale = 0.0f;  ///< Bounds diagonal.
    float uvPerMeter = 1.0f;
    double volume = 0.0;  ///< Volume of `poly`.
    bool convexified = false;
};

struct InputTris {
    std::vector<std::array<u32, 3>> tris;  ///< Valid triangles, oriented outward.
    bool hasUv = false;
};

/// Valid triangles of `mesh` (indices in range), flipped if the mesh is inside-out.
void collectTriangles(const FractureMesh& mesh, InputTris& out) {
    out.tris.clear();
    out.hasUv = !mesh.uvs.empty() && mesh.uvs.size() == mesh.positions.size();
    const usize n = mesh.positions.size();
    for (usize t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const u32 a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
        if (a < n && b < n && c < n) out.tris.push_back({a, b, c});
    }
    if (meshVolume(mesh) < 0.0f) {
        for (auto& t : out.tris) std::swap(t[1], t[2]);
    }
}

Vtx inputVertex(const FractureMesh& mesh, const InputTris& in, u32 idx, Vec3 faceNormal, float uvPerMeter) {
    const Vec3 p = mesh.positions[idx];
    return {p, in.hasUv ? mesh.uvs[idx] : planarUv(p, faceNormal, uvPerMeter)};
}

bool prepareSolid(const FractureMesh& mesh, Solid& solid) {
    InputTris in;
    collectTriangles(mesh, in);
    if (in.tris.empty()) return false;

    std::vector<u32> used;
    used.reserve(in.tris.size() * 3);
    for (const auto& t : in.tris) used.insert(used.end(), t.begin(), t.end());
    std::vector<u32> source;
    uniquePoints(mesh.positions, used, solid.hullPts, source);
    solid.lo = solid.hi = solid.hullPts[0];
    for (const Vec3& p : solid.hullPts) {
        solid.lo = math::min(solid.lo, p);
        solid.hi = math::max(solid.hi, p);
    }
    solid.scale = math::length(solid.hi - solid.lo);
    if (!(solid.scale > 0.0f) || !std::isfinite(solid.scale)) return false;
    if (!buildHull(solid.hullPts, solid.scale * 1e-6, solid.hullFaces)) return false;
    const double hullVol = hullVolume(solid.hullPts, solid.hullFaces);
    if (!(hullVol > 0.0)) return false;

    // Texel density of the input, reused for the cut faces.
    if (in.hasUv) {
        double uvArea = 0.0, worldArea = 0.0;
        for (const auto& t : in.tris) {
            const Vec3 e1 = mesh.positions[t[1]] - mesh.positions[t[0]];
            const Vec3 e2 = mesh.positions[t[2]] - mesh.positions[t[0]];
            worldArea += math::length(math::cross(e1, e2));
            uvArea += std::fabs(math::cross(mesh.uvs[t[1]] - mesh.uvs[t[0]], mesh.uvs[t[2]] - mesh.uvs[t[0]]));
        }
        const double ratio = worldArea > 0.0 ? std::sqrt(uvArea / worldArea) : 0.0;
        solid.uvPerMeter = ratio > 0.0 && std::isfinite(ratio) ? static_cast<float>(ratio) : 1.0f;
    }

    // Convex if every hull vertex lies behind every input face, and the mesh encloses the hull's volume
    // (rejects open meshes).
    const double convexEps = static_cast<double>(solid.scale) * 1e-4;
    const double meshVol = std::fabs(static_cast<double>(meshVolume(mesh)));
    bool convex = std::fabs(meshVol - hullVol) <= 1e-3 * hullVol;
    std::vector<u32> hullVerts;
    for (const HullTri& f : solid.hullFaces) hullVerts.insert(hullVerts.end(), {f.a, f.b, f.c});
    std::sort(hullVerts.begin(), hullVerts.end());
    hullVerts.erase(std::unique(hullVerts.begin(), hullVerts.end()), hullVerts.end());
    for (usize t = 0; t < in.tris.size() && convex; ++t) {
        const auto& tri = in.tris[t];
        const DVec3 a = toD(mesh.positions[tri[0]]);
        DVec3 n = dcross(toD(mesh.positions[tri[1]]) - a, toD(mesh.positions[tri[2]]) - a);
        const double len = std::sqrt(ddot(n, n));
        if (len <= 1e-12 * static_cast<double>(solid.scale) * static_cast<double>(solid.scale)) continue;
        n = n * (1.0 / len);
        for (u32 h : hullVerts) {
            if (ddot(n, toD(solid.hullPts[h]) - a) > convexEps) {
                convex = false;
                break;
            }
        }
    }

    solid.poly.clear();
    if (convex) {
        for (const auto& t : in.tris) {
            const Vec3 nrm = math::normalize(
                math::cross(mesh.positions[t[1]] - mesh.positions[t[0]], mesh.positions[t[2]] - mesh.positions[t[0]]));
            for (u32 idx : t) solid.poly.verts.push_back(inputVertex(mesh, in, idx, nrm, solid.uvPerMeter));
            solid.poly.faceStart.push_back(static_cast<u32>(solid.poly.verts.size()));
        }
        solid.volume = meshVol;
    } else {
        // Non-convex input: fracture its convex hull. Hull vertices are input vertices and keep their UV.
        for (const HullTri& f : solid.hullFaces) {
            const Vec3 nrm{static_cast<float>(f.n.x), static_cast<float>(f.n.y), static_cast<float>(f.n.z)};
            for (u32 h : {f.a, f.b, f.c})
                solid.poly.verts.push_back(inputVertex(mesh, in, source[h], nrm, solid.uvPerMeter));
            solid.poly.faceStart.push_back(static_cast<u32>(solid.poly.verts.size()));
        }
        solid.volume = hullVol;
        solid.convexified = true;
    }
    return true;
}

bool insideHull(const Solid& solid, Vec3 p) {
    const DVec3 q = toD(p);
    for (const HullTri& f : solid.hullFaces) {
        if (ddot(f.n, q) - f.d > 0.0) return false;
    }
    return true;
}

// ------------------------------------------------------------------ Voronoi cells

FractureResult fractureSolid(const Solid& solid, std::span<const Vec3> rawSites, float minPieceVolume) {
    FractureResult result;
    result.inputVolume = static_cast<float>(solid.volume);
    result.convexified = solid.convexified;

    // Merge duplicate sites (their bisector is undefined).
    const float siteEps2 = (solid.scale * 1e-5f) * (solid.scale * 1e-5f);
    std::vector<Vec3> sites;
    sites.reserve(rawSites.size());
    for (const Vec3& s : rawSites) {
        if (!std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.z)) continue;
        bool dup = false;
        for (const Vec3& k : sites) dup = dup || math::lengthSquared(k - s) <= siteEps2;
        if (!dup) sites.push_back(s);
    }
    if (sites.empty()) sites.push_back((solid.lo + solid.hi) * 0.5f);

    const float eps = solid.scale * 1e-5f;      // Welding distance.
    const float clipEps = solid.scale * 2e-6f;  // Plane classification: tighter, keeps cut faces flat.
    Poly a, b;
    ClipScratch clipScratch;
    PieceScratch pieceScratch;
    std::vector<std::pair<float, u32>> neighbors;
    neighbors.reserve(sites.size());
    double dropped = 0.0;

    for (u32 i = 0; i < sites.size(); ++i) {
        const Vec3 si = sites[i];
        neighbors.clear();
        for (u32 j = 0; j < sites.size(); ++j) {
            if (j != i) neighbors.emplace_back(math::length(sites[j] - si), j);
        }
        std::sort(neighbors.begin(), neighbors.end());

        a = solid.poly;
        float maxR = 0.0f;
        for (const Vtx& v : a.verts) maxR = std::max(maxR, math::lengthSquared(v.p - si));
        maxR = std::sqrt(maxR);
        bool empty = false;
        for (const auto& [dist, j] : neighbors) {
            // Sorted by distance: once the bisector is beyond the farthest cell vertex, no other cuts.
            if (dist * 0.5f > maxR + eps) break;
            const Vec3 n = (sites[j] - si) / dist;
            const float d = math::dot(n, (sites[j] + si) * 0.5f);
            const ClipResult r = clipPoly(a, n, d, clipEps, solid.uvPerMeter, b, clipScratch);
            if (r == ClipResult::Empty) {
                empty = true;
                break;
            }
            if (r == ClipResult::Clipped) {
                std::swap(a, b);
                maxR = 0.0f;
                for (const Vtx& v : a.verts) maxR = std::max(maxR, math::lengthSquared(v.p - si));
                maxR = std::sqrt(maxR);
            }
        }
        if (empty) continue;

        FracturePiece piece;
        const double vol = buildPiece(a, eps, true, pieceScratch, piece);
        if (vol < static_cast<double>(minPieceVolume) || piece.hull.size() < 4) {
            dropped += std::max(vol, 0.0);
            continue;
        }
        result.pieces.push_back(std::move(piece));
    }
    result.droppedVolume = static_cast<float>(dropped);
    return result;
}

}  // namespace

// ------------------------------------------------------------------ public API

float meshVolume(const FractureMesh& mesh) {
    const usize n = mesh.positions.size();
    if (n == 0) return 0.0f;
    const DVec3 ref = toD(mesh.positions[0]);
    double v = 0.0;
    for (usize t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const u32 a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
        if (a >= n || b >= n || c >= n) continue;
        v += ddot(toD(mesh.positions[a]) - ref, dcross(toD(mesh.positions[b]) - ref, toD(mesh.positions[c]) - ref));
    }
    return static_cast<float>(v / 6.0);
}

FractureMesh convexHullMesh(std::span<const math::Vec3> points) {
    FractureMesh out;
    std::vector<u32> all(points.size());
    std::iota(all.begin(), all.end(), 0u);
    std::vector<Vec3> pts;
    std::vector<u32> source;
    uniquePoints(points, all, pts, source);
    std::vector<HullTri> faces;
    if (!buildHull(pts, boundsDiagonal(pts) * 1e-6, faces)) return out;
    std::vector<i32> remap(pts.size(), -1);
    for (const HullTri& f : faces) {
        for (u32 v : {f.a, f.b, f.c}) {
            if (remap[v] < 0) {
                remap[v] = static_cast<i32>(out.positions.size());
                out.positions.push_back(pts[v]);
            }
            out.indices.push_back(static_cast<u32>(remap[v]));
        }
    }
    return out;
}

FractureResult fractureMeshWithSites(const FractureMesh& mesh, std::span<const math::Vec3> sites,
                                     float minPieceVolume) {
    Solid solid;
    if (!prepareSolid(mesh, solid)) return {};
    return fractureSolid(solid, sites, minPieceVolume);
}

FractureResult fractureMesh(const FractureMesh& mesh, const FractureSettings& s) {
    Solid solid;
    if (!prepareSolid(mesh, solid)) return {};
    const u32 count = std::clamp(s.pieces, 1u, 256u);

    if (count == 1) {
        // The whole input (even non-convex) as a single piece.
        FractureResult result;
        InputTris in;
        collectTriangles(mesh, in);
        Poly poly;
        for (const auto& t : in.tris) {
            const Vec3 nrm = math::normalize(
                math::cross(mesh.positions[t[1]] - mesh.positions[t[0]], mesh.positions[t[2]] - mesh.positions[t[0]]));
            for (u32 idx : t) poly.verts.push_back(inputVertex(mesh, in, idx, nrm, solid.uvPerMeter));
            poly.faceStart.push_back(static_cast<u32>(poly.verts.size()));
        }
        PieceScratch ps;
        FracturePiece piece;
        const double vol = buildPiece(poly, solid.scale * 1e-5f, !solid.convexified, ps, piece);
        result.inputVolume = static_cast<float>(std::max(vol, 0.0));
        if (vol < static_cast<double>(s.minPieceVolume) || piece.hull.size() < 4) {
            result.droppedVolume = result.inputVolume;
        } else {
            result.pieces.push_back(std::move(piece));
        }
        return result;
    }

    SplitMix64 rng{(static_cast<u64>(s.seed) << 32) ^ 0xA0761D6478BD642Full};
    const Vec3 extent = solid.hi - solid.lo;
    auto uniformInBounds = [&]() {
        const float x = rng.uniform(), y = rng.uniform(), z = rng.uniform();
        return solid.lo + extent * Vec3{x, y, z};
    };
    auto clustered = [&]() {
        Vec3 d{0.0f};
        for (int attempt = 0; attempt < 16; ++attempt) {
            const float x = rng.uniform(), y = rng.uniform(), z = rng.uniform();
            const Vec3 c = Vec3{x, y, z} * 2.0f - Vec3{1.0f};
            if (math::lengthSquared(c) <= 1.0f) {
                d = c;
                break;
            }
        }
        return s.impactPoint + d * std::max(s.clusterRadius, 0.0f);
    };

    std::vector<Vec3> sites;
    sites.reserve(count);
    constexpr int kAttempts = 32;
    for (u32 k = 0; k < count; ++k) {
        const bool cluster = rng.uniform() < s.clusterAtPoint;
        Vec3 p{0.0f};
        bool found = false;
        if (cluster) {
            for (int attempt = 0; attempt < kAttempts && !found; ++attempt) {
                p = clustered();
                found = insideHull(solid, p);
            }
        }
        // Uniform sampling (also the fallback when the impact ball misses the solid).
        for (int attempt = 0; attempt < kAttempts && !found; ++attempt) {
            p = uniformInBounds();
            found = insideHull(solid, p);
        }
        sites.push_back(p);
    }
    return fractureSolid(solid, sites, s.minPieceVolume);
}

}  // namespace agr
