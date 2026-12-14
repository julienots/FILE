#include "agr/render/RenderPlugin.hpp"
#include "agr/render/GIVolume.hpp"

#include "agr/core/Platform.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/runtime/Events.hpp"

namespace agr {

RenderPlugin::RenderPlugin() = default;
RenderPlugin::~RenderPlugin() = default;

PluginInfo RenderPlugin::info() const {
    return {"Render", "0.2.0", "GPU device, asset manager and forward renderer.", "Superessence Studio", {}};
}

Status RenderPlugin::onLoad(Engine& engine) {
    registerRenderComponents();
    // Mobile: the window surface is destroyed in the background and recreated on return.
    m_lifecycle = engine.events().subscribe<AppLifecycleEvent>([this](const AppLifecycleEvent& e) {
        if (!m_device) return;
        if (e.state == LifecycleState::DidEnterBackground) m_device->releaseSurface();
        else if (e.state == LifecycleState::DidEnterForeground)
            if (Status s = m_device->restoreSurface(); !s) AGR_LOG_ERROR("Render", "{}", s.error().message);
    });
    PlatformLayer& platform = engine.platform();
    const GraphicsApi api = platform.graphicsApi();
#if defined(AGR_PLATFORM_MOBILE)
    constexpr GraphicsApi kGLFallback = GraphicsApi::OpenGLES;
#else
    constexpr GraphicsApi kGLFallback = GraphicsApi::OpenGL;
#endif
    auto createDevice = [&](GraphicsApi which) -> Result<std::unique_ptr<rhi::Device>> {
        if (which == GraphicsApi::Vulkan) {
            rhi::VulkanPlatform vp;
            vp.appName = engine.config().appName;
            vp.instanceExtensions = platform.vulkanInstanceExtensions();
            vp.getInstanceProcAddr = platform.vulkanGetInstanceProcAddr();
            vp.createSurface = [&platform](void* instance) { return platform.createVulkanSurface(instance); };
            vp.vsync = engine.config().window.vsync;
            vp.validation = engine.config().window.graphicsValidation;
            return rhi::createVulkanDevice(vp);
        }
        return rhi::createOpenGLDevice([&platform](const char* name) { return platform.graphicsProcAddress(name); },
                                       which == GraphicsApi::OpenGLES);
    };

    if (api != GraphicsApi::None) {
        auto device = createDevice(api);
        if (!device && api == GraphicsApi::Vulkan) {
            // Vulkan is preferred, never required: fall back to OpenGL (ES) on the same window.
            AGR_LOG_WARN("Render", "Vulkan device unavailable ({}); falling back to {}", device.error().message,
                         enumName(kGLFallback));
            if (Status s = platform.setGraphicsApi(kGLFallback); !s) return s;
            device = createDevice(kGLFallback);
        }
        if (!device) return device.error();
        m_device = std::move(device.value());
    } else {
        AGR_LOG_INFO("Render", "no graphics context: assets are decoded on the CPU only");
    }

    m_assets = std::make_unique<AssetManager>(engine.vfs(), engine.jobs(), m_device.get());
    engine.registerService<AssetManager>(m_assets.get());
    m_sheets = std::make_unique<SpriteSheetLibrary>(engine.vfs());
    engine.registerService<SpriteSheetLibrary>(m_sheets.get());
    m_models = std::make_unique<ModelLibrary>(engine.vfs(), engine.jobs(), m_device.get());
    engine.registerService<ModelLibrary>(m_models.get());
    m_materials = std::make_unique<MaterialLibrary>(engine.vfs());
    engine.registerService<MaterialLibrary>(m_materials.get());
    m_particleCurves = std::make_unique<ParticleCurvesLibrary>(engine.vfs());
    engine.registerService<ParticleCurvesLibrary>(m_particleCurves.get());
    m_shaders = std::make_unique<ShaderLibrary>(engine.vfs());
    engine.registerService<ShaderLibrary>(m_shaders.get());
    m_environments = std::make_unique<EnvironmentLibrary>(engine.vfs(), engine.jobs(), m_device.get());
    engine.registerService<EnvironmentLibrary>(m_environments.get());
    m_gi = std::make_unique<GIVolumes>(engine.vfs(), &engine.jobs(), m_models.get(), m_materials.get(), m_environments.get());

    if (m_device) {
        m_renderer = std::make_unique<Renderer>(*m_device, *m_assets);
        m_renderer->setSpriteSheets(m_sheets.get());
        m_renderer->setModels(m_models.get());
        m_renderer->setMaterials(m_materials.get());
        m_renderer->setParticleCurves(m_particleCurves.get());
        m_renderer->setShaders(m_shaders.get());
        m_renderer->setEnvironments(m_environments.get());
        m_renderer->setGIVolumes(&m_gi->volumes());
        if (Status s = m_renderer->initialize(); !s) {
            m_renderer.reset();
            return s;
        }
        GraphicsTier tier;
        if (engine.config().graphicsProfile == "auto") {
#if defined(AGR_PLATFORM_MOBILE)
            constexpr bool mobile = true;
#else
            constexpr bool mobile = false;
#endif
            tier = recommendGraphicsTier(m_device->info(), mobile);
        } else if (auto parsed = parseGraphicsTier(engine.config().graphicsProfile)) {
            tier = parsed.value();
        } else {
            AGR_LOG_WARN("Render", "{}; using 'high'", parsed.error().message);
            tier = GraphicsTier::High;
        }
        applyProfile(engine, tier);
        engine.registerService<rhi::Device>(m_device.get());
        engine.registerService<Renderer>(m_renderer.get());
    }
    engine.registerService<RenderPlugin>(this);
    return {};
}

GraphicsProfile RenderPlugin::applyProfile(Engine& engine, GraphicsTier tier) {
    GraphicsProfile p = graphicsProfile(tier);
    if (m_device) p.maxTextureSize = std::min(p.maxTextureSize, m_device->info().maxTextureSize);
    if (m_renderer) m_renderer->setProfile(p);
    if (m_environments) m_environments->setMaxWidth(std::clamp<u32>(p.maxTextureSize, 512, 2048));  // next loads
    if (m_assets) {
        m_assets->setMaxTextureSize(p.maxTextureSize);
        m_assets->setUploadBudget(p.uploadBudgetBytes);
    }
    // The profile frame cap applies unless the project configured its own.
    if (engine.config().targetFps == 0 || engine.config().targetFps == m_appliedFpsCap) {
        engine.setTargetFps(p.targetFps);
        m_appliedFpsCap = p.targetFps;
    }
    AGR_LOG_INFO("Render", "graphics profile '{}': scale {:.2f}, MSAA x{}, max texture {}, fps cap {}", p.name,
                 p.renderScale, p.msaaSamples, p.maxTextureSize, p.targetFps ? std::to_string(p.targetFps) : "none");
    return p;
}

void RenderPlugin::setHotReload(bool enabled, f64 intervalSeconds) {
    m_hotReload = enabled;
    m_hotReloadInterval = intervalSeconds > 0.05 ? intervalSeconds : 0.05;
}

void RenderPlugin::onUpdate(Engine& engine, const FrameTime& time) {
    if (!m_assets) return;
    m_clock += time.unscaledDeltaSeconds;  // water keeps moving in the editor too
    if (m_renderer) m_renderer->setTime(m_clock);
    if (m_hotReload) {
        m_hotReloadTimer += time.unscaledDeltaSeconds;
        if (m_hotReloadTimer >= m_hotReloadInterval) {
            m_hotReloadTimer = 0.0;
            m_assets->reloadChanged();
            m_sheets->reloadChanged();
            m_models->reloadChanged();
            m_materials->reloadChanged();
            m_particleCurves->reloadChanged();
            m_shaders->reloadChanged();
            m_environments->reloadChanged();
        }
    }
    m_assets->update();
    m_models->update();
    m_environments->update();
    if (m_gi) m_gi->update(engine.scene(), time.unscaledDeltaSeconds);
}

void RenderPlugin::onRender(Engine& engine, const FrameTime&) {
    if (!m_renderer || !m_autoRender) return;
    const math::Vec2 fb = engine.platform().framebufferSize();
    const u32 w = static_cast<u32>(fb.x), h = static_cast<u32>(fb.y);
    m_renderer->render(engine.scene(), w, h);

    if (!m_screenshotUri.empty() && w > 0 && h > 0) {
        std::vector<u8> pixels;
        if (Status s = m_device->readBackbuffer(0, 0, w, h, pixels); !s) {
            AGR_LOG_ERROR("Render", "screenshot failed: {}", s.error().message);
        } else if (auto png = encodePng(w, h, pixels); !png) {
            AGR_LOG_ERROR("Render", "screenshot encoding failed: {}", png.error().message);
        } else if (Status w2 = engine.vfs().writeBytes(m_screenshotUri, png.value().data(), png.value().size()); !w2) {
            AGR_LOG_ERROR("Render", "screenshot write failed: {}", w2.error().message);
        } else {
            AGR_LOG_INFO("Render", "screenshot saved to {} ({}x{})", m_screenshotUri, w, h);
        }
        m_screenshotUri.clear();
    }
}

void RenderPlugin::onUnload(Engine& engine) {
    engine.events().unsubscribe(m_lifecycle);
    engine.registerService<RenderPlugin>(nullptr);
    engine.registerService<Renderer>(nullptr);
    engine.registerService<rhi::Device>(nullptr);
    engine.registerService<AssetManager>(nullptr);
    engine.registerService<SpriteSheetLibrary>(nullptr);
    engine.registerService<ModelLibrary>(nullptr);
    engine.registerService<EnvironmentLibrary>(nullptr);
    engine.registerService<MaterialLibrary>(nullptr);
    engine.registerService<ParticleCurvesLibrary>(nullptr);
    engine.registerService<ShaderLibrary>(nullptr);
    m_renderer.reset();
    m_gi.reset();  // joins a running bake (it reads the libraries)
    m_models.reset();  // before the device: owns GPU buffers
    m_environments.reset();
    m_materials.reset();
    m_particleCurves.reset();
    m_shaders.reset();
    m_sheets.reset();
    m_assets.reset();
    m_device.reset();
}

} // namespace agr
