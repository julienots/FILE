#include "agr/twod/TwoDPlugin.hpp"

#include "agr/runtime/Engine.hpp"
#include "agr/twod/SpriteAnimator.hpp"
#include "agr/twod/Csg.hpp"
#include "agr/twod/GridMap.hpp"
#include "agr/twod/Paths.hpp"

namespace agr {

PluginInfo TwoDPlugin::info() const {
    return {"2D", "0.4.0", "Sprite animation and 2D particles.", "Superessence Studio", {"Render"}};
}

Status TwoDPlugin::onLoad(Engine& engine) {
    registerRenderComponents();
    registerSpriteAnimatorComponent();
    registerPathComponents();
    registerCsgComponents();
    registerGridMapComponents();
    engine.registerService<TwoDPlugin>(this);
    return {};
}

void TwoDPlugin::onUnload(Engine& engine) { engine.registerService<TwoDPlugin>(nullptr); }

void TwoDPlugin::onUpdate(Engine& engine, const FrameTime& time) {
    const float dt = static_cast<float>(time.deltaSeconds);
    if (auto* sheets = engine.service<SpriteSheetLibrary>()) updateSpriteAnimators(engine.scene(), *sheets, dt);
    const float particleDt = (dt == 0.0f && m_preview) ? static_cast<float>(time.unscaledDeltaSeconds) : dt;
    m_stats = simulateParticles2D(engine.scene(), particleDt);
    const ParticleStats2D s3 = simulateParticles3D(engine.scene(), particleDt);
    m_stats.emitters += s3.emitters;
    m_stats.particles += s3.particles;
    m_stats.spawned += s3.spawned;
    m_stats.collisions += s3.collisions;
    m_trailPoints = updateTrails(engine.scene(), particleDt);
    updateCsg(engine.scene());  // edit mode too: the block-out follows the gizmos
    if (dt > 0.0f && updatePathFollowers(engine.scene(), dt) > 0) engine.scene().updateTransforms();
}

} // namespace agr
