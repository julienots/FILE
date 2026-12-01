#pragma once
// Mobile performance budget of a scene (beyond Godot, which has no such report): what the scene
// costs against the budget of a mid-range Android phone, with the cause of each overrun and how
// to fix it. Static checks (lights, shadows, post-processing, particles, textures, scripts) plus
// the renderer's numbers of the last frame when available (draw calls, triangles, GPU memory).
#include <string>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/core/Uuid.hpp"

namespace agr {
class Scene;
struct RenderStats;
}

namespace agr::editor {

class Project;

/// Limits of the target device class (defaults: a 2021 mid-range phone, 60 FPS).
struct MobileBudgetLimits {
    u32 drawCalls = 150;
    u64 triangles = 300'000;
    u64 textureMemoryMB = 256;
    u32 localLights = 4;        ///< Point + spot lights.
    u32 shadowedLights = 1;     ///< Lights casting shadows besides the sun.
    u32 particles = 3'000;      ///< Sum of maxParticles.
    u32 updateScripts = 200;    ///< Script instances (onUpdate runs every frame).
    u32 maxTextureSide = 2048;
};

struct MobileBudgetIssue {
    enum class Severity : u8 { Info, Warning, Critical } severity = Severity::Warning;
    std::string category;  ///< "Lumières", "Textures"...
    std::string message;   ///< What exceeds the budget (French).
    std::string advice;    ///< How to fix it.
    Uuid entity;           ///< The entity concerned, or null.
    std::string asset;     ///< The asset concerned (assets://...), or empty.
};

struct MobileBudgetMetric {
    std::string name;
    double value = 0.0, budget = 0.0;
    std::string unit;
    bool measured = true;  ///< false: not available (no rendered frame yet).
};

struct MobileBudgetReport {
    std::vector<MobileBudgetMetric> metrics;
    std::vector<MobileBudgetIssue> issues;  ///< Most severe first.
    int score = 100;                        ///< 0..100: 100 = within every budget.
};

/// `stats` = the renderer's last frame of this scene (nullptr: the measured metrics are skipped).
/// Textures: the images the scene references, directly or through its materials, sized from
/// their headers; with Android texture compression (export settings) they count 1 byte / pixel.
MobileBudgetReport analyzeMobileBudget(const Scene& scene, const Project& project, const RenderStats* stats,
                                       const MobileBudgetLimits& limits = {});

} // namespace agr::editor
