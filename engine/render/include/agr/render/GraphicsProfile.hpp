#pragma once
#include <string_view>

#include "agr/core/Result.hpp"
#include "agr/rhi/Rhi.hpp"

namespace agr {

/// Quality tiers, cheapest first.
enum class GraphicsTier : i32 { UltraMobile = 0, Low = 1, Medium = 2, High = 3, Ultra = 4 };

/// Every setting here is consumed by the renderer today. New costly features
/// (shadows, SSAO, bloom...) must add a field and stay off on low tiers.
struct GraphicsProfile {
    GraphicsTier tier = GraphicsTier::High;
    const char* name = "high";
    float renderScale = 1.0f;    ///< 3D resolution relative to the screen (enlarged as `sharpUpscale` says).
    u32 msaaSamples = 4;         ///< Clamped to the device maximum.
    u32 maxTextureSize = 4096;   ///< Larger textures are downscaled at load time.
    u32 targetFps = 0;           ///< Frame cap (0 = vsync / uncapped).
    u64 uploadBudgetBytes = 16ull * 1024 * 1024;  ///< Texture bytes uploaded per frame at most.
    u32 shadowMapSize = 2048;    ///< Directional light shadow map (0 = no shadows).
    bool softShadows = true;     ///< 3x3 PCF filtering (9 taps) instead of 1 tap.
    u32 maxLights = 8;           ///< Point / spot lights shading each pixel (nearest to the camera first), <= 8.
    bool bloom = true;           ///< PostProcess bloom allowed (glow of bright areas).
    bool fxaa = true;            ///< PostProcess FXAA allowed (anti-aliasing filter).
    u32 shadowCascades = 3;      ///< Directional shadow cascades (1..4).
    bool ssao = true;            ///< PostProcess ambient occlusion allowed (half resolution).
    bool atmosphere = true;      ///< PostProcess height fog and light shafts allowed (full-screen pass).
    bool depthOfField = true;    ///< PostProcess depth of field allowed (32 taps per pixel).
    bool ssr = true;             ///< PostProcess screen-space reflections allowed (ray march per pixel).
    bool taa = true;             ///< PostProcess temporal anti-aliasing allowed (history buffer).
    bool sharpUpscale = true;    ///< Below 1: Catmull-Rom bicubic upscale + contrast-adaptive sharpening (else bilinear).
    float upscaleSharpness = 0.5f;  ///< 0..1: sharpening strength of that upscale.
};

GraphicsProfile graphicsProfile(GraphicsTier tier);
/// "ultra", "high", "medium", "low", "ultra-mobile".
Result<GraphicsTier> parseGraphicsTier(std::string_view name);
/// Heuristic choice from device capabilities. Documented in docs/RENDERING.md.
GraphicsTier recommendGraphicsTier(const rhi::DeviceInfo& device, bool mobilePlatform);

} // namespace agr
