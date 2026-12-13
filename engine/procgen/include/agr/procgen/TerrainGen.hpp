#pragma once
// Procedural terrain: fills a TerrainComponent (agr/scene/Terrain.hpp) from seeded noise
// (fractal, ridged, billow, domain warp, island falloff, terraces), then shapes it like nature
// does: hydraulic erosion by rain droplets (gullies, sediment fans), thermal erosion (scree
// slopes held at the talus angle) and painting by slope and altitude (grass, rock, dirt, sand).
#include <string_view>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/scene/Terrain.hpp"

namespace agr::procgen {

enum class TerrainPreset : u8 { Plains, Hills, Mountains, Island, Canyons, Dunes, Custom };
std::string_view terrainPresetName(TerrainPreset p);  ///< French label for the editor.

struct HydraulicErosionSettings {
    u32 droplets = 0;          ///< Per 128 x 128 vertices (scaled with the resolution); 0 = off.
    i32 maxLifetime = 48;      ///< Steps per droplet.
    float inertia = 0.05f;     ///< 0: follows the slope exactly; 1: keeps its direction.
    float capacity = 4.0f;     ///< Sediment carried per unit of speed and slope.
    float minSlope = 0.01f;
    float erodeSpeed = 0.3f;
    float depositSpeed = 0.3f;
    float evaporateSpeed = 0.01f;
    float gravity = 4.0f;
    i32 radius = 3;            ///< Erosion brush radius in vertices (smooth gullies).
};

struct TerrainGenSettings {
    u32 seed = 1337;
    TerrainPreset preset = TerrainPreset::Hills;
    float baseHeight = 0.0f;     ///< Meters at the lowest point.
    float amplitude = 12.0f;     ///< Meters between the lowest and the highest point.
    float featureSize = 48.0f;   ///< Meters between two big landforms (noise wavelength).
    i32 octaves = 6;
    float lacunarity = 2.0f;
    float gain = 0.5f;
    float ridged = 0.0f;         ///< 0..1: blend toward ridged crests.
    float billow = 0.0f;         ///< 0..1: blend toward rounded bumps.
    float warp = 0.0f;           ///< 0..1: domain warping (twisted, natural shapes).
    float islandFalloff = 0.0f;  ///< 0..1: lowers the borders (island, crater rim when < 0 is not used).
    float valleyDepth = 0.0f;    ///< 0..1: carves a winding river valley through the middle.
    i32 terraces = 0;            ///< Steps (rice fields, mesas); 0 = none.
    float terraceSharpness = 0.6f;
    float exponent = 1.0f;       ///< > 1: flat lowlands and steep peaks; < 1: plateaus.
    HydraulicErosionSettings hydraulic;
    i32 thermalIterations = 0;
    float talusDegrees = 38.0f;  ///< Steeper slopes crumble down (thermal erosion).
    bool autoPaint = true;
    float rockSlopeDegrees = 34.0f;  ///< Layer 1 (rock) above this slope.
    float dirtSlopeDegrees = 20.0f;  ///< Layer 2 (dirt) between this and the rock slope.
    float sandHeight = 0.08f;        ///< Layer 3 (sand) below this fraction of the amplitude.
};

/// Good starting values for a preset (seed and preset kept).
TerrainGenSettings terrainPresetSettings(TerrainPreset preset, u32 seed = 1337);

struct TerrainGenReport {
    float minHeight = 0.0f, maxHeight = 0.0f;  ///< Meters.
    u32 droplets = 0;
    u32 resolution = 0;
    float meanSlopeDegrees = 0.0f;
    double milliseconds = 0.0;
};

/// Replaces the terrain's heights (and its splat when autoPaint) with a generated landscape.
/// Size and resolution are kept. Deterministic for a given (settings, size, resolution).
TerrainGenReport generateTerrain(TerrainComponent& terrain, const TerrainGenSettings& settings);

/// Height fields in meters, row-major n x n (used by generateTerrain, exposed for tests and tools).
void erodeHydraulic(std::vector<float>& heights, u32 n, float spacing, const HydraulicErosionSettings& s, u32 seed);
void erodeThermal(std::vector<float>& heights, u32 n, float spacing, i32 iterations, float talusDegrees);
/// Paints `terrain.splat` from its heights by slope and altitude.
void autoPaintTerrain(TerrainComponent& terrain, const TerrainGenSettings& settings);

} // namespace agr::procgen
