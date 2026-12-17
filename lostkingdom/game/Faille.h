// LOST KINGDOM 3.12.0 — La Faille du Roi Perdu: a deep sandstone gorge cut into a high plateau of the Scarlet
// Canyons, a river at the bottom, a waterfall at its head, and a fortress standing on a rock spur in the middle of
// the gorge, joined to both rims by stone bridges. Pure functions of (x, z): the terrain, the water and the chunk
// builders all ask the same questions and get the same answers (thread-safe, no state).
#pragma once
#include "../engine/core/Math.h"

namespace lk {
using namespace agr;
}

namespace lk {
namespace faille {

constexpr float PILLAR_X = 5950.f, PILLAR_Z = 6780.f;   // the spur that carries the fortress
constexpr float PILLAR_R = 31.f;                        // radius of its flat top (+ ~3 m of cliff)
constexpr float TOP = 70.f;                             // plateau rims and spur top near the fortress (m)
constexpr float HEAD_X = 5905.f, HEAD_Z = 6300.f;       // the closed head of the gorge (cirque) under the falls

inline vec2 pillar() { return {PILLAR_X, PILLAR_Z}; }

// Cheap reject: true when (x, z) can be touched by the zone (plateau included).
inline bool near(float x, float z) { return x > 5520.f && x < 6420.f && z > 5900.f && z < 7650.f; }

// Terrain: the wild ground h0 (regions blended, before the coast) -> the zone's ground.
float applyTerrain(float x, float z, float h0);
// River surface in the gorge (flow = downstream direction * speed 0..1), or -1e9 outside the water.
float waterSurface(float x, float z, vec2* flow);
// inside the gorge upstream of its mouth: the coast's sea level must not flood the floor (it lies below 0 m)
bool blocksSea(float x, float z);
// 0 outside, 1 on the gorge floor: distance-based, for ambience (river roar) and spawn rules.
float gorgeFloorAmount(float x, float z);
// Perpendicular distance to the gorge axis (m), and the arclength along it (m from the head).
float axisDistance(float x, float z, float* s = nullptr);
// The rock strata colour multiplier for sandstone at height y (bands of light and dark beds).
vec3 strataTint(float x, float y, float z);

// The two bridges: deck ends (spur side a, rim side b) at deck height TOP + 0.6.
struct Bridge { vec2 a, b; };
const Bridge& bridge(int i);   // 0 west, 1 east
constexpr float BRIDGE_HALF_W = 2.6f;
float bridgeDeckY();
// Walkable deck height over (x, z) or -1e9 when not on a bridge.
float deckAt(float x, float z);

// The falls: a curved sheet of water from a cleft in the head wall down to the plunge pool.
struct Falls { vec2 c; float radius, a0, a1, lipY, poolY, lipD, footD; };
const Falls& falls();

}  // namespace faille
}  // namespace lk
