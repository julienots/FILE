#include "agr/animation/ControlRig3D.hpp"
#include "agr/editor/ProcGenTools.hpp"
#include "agr/procgen/TerrainGen.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/twod/GridMap.hpp"
#include "agr/scene/Prefab.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/editor/ui/EditorApp.hpp"

#include <SDL3/SDL.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <ImGuizmo.h>

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

#include "agr/editor/SceneTemplates.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/runtime/Events.hpp"
#include "agr/render/ModelLibrary.hpp"
#include "agr/navigation/NavigationPlugin.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/runtime/GameplayState.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include "agr/render/Skin2D.hpp"
#include "agr/editor/ParticlePresets.hpp"
#include "agr/assets/Image.hpp"
#include "agr/render/SpriteSheet.hpp"
#include "agr/script/ScriptComponent.hpp"
#include "agr/animation/AnimationPlugin.hpp"
#include "agr/audio/AudioPlugin.hpp"
#include "agr/ui/UIPlugin.hpp"
#include "agr/ui/UIComponents.hpp"
#include "agr/twod/SpriteAnimator.hpp"
#include "agr/twod/Csg.hpp"
#include "agr/editor/GridMapEditing.hpp"
#include "agr/scene/DynamicMesh.hpp"

namespace agr::editor {

namespace {
} // namespace

std::span<const std::pair<const char*, CreateKind>> createMenuItems() {
    // nullptr label = separator
    static const std::pair<const char*, CreateKind> items[] = {
        {"Entité vide", CreateKind::Empty}, {nullptr, {}}, {"Cube", CreateKind::Cube}, {"Sphère", CreateKind::Sphere},
        {"Plan", CreateKind::Plane}, {"Quad", CreateKind::Quad}, {nullptr, {}}, {"Sprite", CreateKind::Sprite},
        {"Tilemap", CreateKind::Tilemap}, {"Particules 2D", CreateKind::Particles2D}, {"Lumière 2D", CreateKind::Light2D}, {"Ligne 2D", CreateKind::Line2D}, {"Polygone 2D", CreateKind::Polygon2D},
        {"Couche de parallaxe", CreateKind::ParallaxLayer}, {"Squelette 2D", CreateKind::Skeleton2D}, {nullptr, {}}, {"Caméra", CreateKind::Camera},
        {"Lumière directionnelle", CreateKind::DirectionalLight}, {"Lumière ponctuelle", CreateKind::PointLight},
        {"Projecteur (spot)", CreateKind::SpotLight}, {"Environnement", CreateKind::Environment}, {"Terrain", CreateKind::Terrain},
        {"Eau", CreateKind::Water}, {"Particules 3D", CreateKind::Particles3D}, {"Décalque", CreateKind::Decal}, {"Véhicule", CreateKind::Vehicle}, {"Tissu (corps mou)", CreateKind::Cloth}, {"Balle molle", CreateKind::SoftBall}, {"Chemin (Path)", CreateKind::Path}, {"Forme CSG (boîte)", CreateKind::CsgBox}, {"GridMap (grille 3D)", CreateKind::GridMap},
        {"Sonde de réflexion", CreateKind::ReflectionProbe}, {nullptr, {}}, {"UI : Canvas", CreateKind::UICanvas},
        {"UI : Panneau", CreateKind::UIPanel}, {"UI : Texte", CreateKind::UIText}, {"UI : Bouton", CreateKind::UIButton},
        {"UI : Curseur", CreateKind::UISlider}, {"UI : Colonne", CreateKind::UIColumn}, {"UI : Case à cocher", CreateKind::UIToggle},
        {"UI : Champ de saisie", CreateKind::UIInputField}, {"UI : Zone défilante", CreateKind::UIScrollView},
        {"UI : Barre de progression", CreateKind::UIProgressBar}, {"UI : Liste déroulante", CreateKind::UIDropdown},
        {"UI : Onglets", CreateKind::UITabs}, {"UI : Liste / arbre", CreateKind::UIItemList}, {"UI : Boîte de dialogue", CreateKind::UIDialog},
        {"UI : Sélecteur de couleur", CreateKind::UIColorPicker}, {nullptr, {}}, {"Source audio", CreateKind::AudioSource}, {"Zone audio", CreateKind::AudioZone}};
    return items;
}

namespace {
std::string smokeCoinScript() {
    return "local Coin = { properties = { spin = 90 } }\n"
           "function Coin:onUpdate(dt)\n"
           "    self.entity:rotate(0, self.spin * dt, 0)\n"
           "end\n"
           "return Coin\n";
}
} // namespace


namespace fs = std::filesystem;

namespace {

std::string readText(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeText(const fs::path& p, const std::string& text) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary) << text;
}

std::string defaultProjectsFolder() {
#if defined(AGR_PLATFORM_ANDROID)
    if (char* pref = SDL_GetPrefPath("Superessence Studio", "AGR Editor")) {  // the app's internal storage
        const std::string out = (fs::path(pref) / "Projects").string();
        SDL_free(pref);
        return out;
    }
#endif
    const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    const fs::path base = docs ? fs::path(docs) : fs::current_path();
    return (base / "AGR Projects").string();
}

const char* modeLabel(ProjectMode m) {
    switch (m) {
        case ProjectMode::Mode2D: return "2D";
        case ProjectMode::Mode25D: return "2.5D";
        case ProjectMode::Mode3D: return "3D";
    }
    return "";
}

const char* modeDescription(ProjectMode m) {
    switch (m) {
        case ProjectMode::Mode2D: return "Sprites, caméra orthographique.\nPlateforme, puzzle, cartes, idle...";
        case ProjectMode::Mode25D: return "Monde 3D vu de haut, sprites.\nStratégie, tower defense, RPG...";
        case ProjectMode::Mode3D: return "Maillages, lumières, caméra libre.\nAction, course, simulation...";
    }
    return "";
}

} // namespace

EditorApp::EditorApp(SdlPlatform* platform, EditorOptions options) : m_platform(platform), m_options(std::move(options)) {}
EditorApp::~EditorApp() = default;

// ================================================================== startup
Status EditorApp::onStart(Engine& engine) {
    m_engine = &engine;
    auto* render = engine.service<RenderPlugin>();
    if (!m_platform || !render || !render->device())
        return makeError(Error::Code::Unsupported, "the editor needs a window and a GPU device");
    render->setAutoRender(false);  // the editor drives frames: scene view target, then UI
    render->setHotReload(true);

    m_ctx = std::make_unique<EditorContext>(engine);
    // Asset edits undone / redone through the libraries, so the scene shows them at once.
    m_ctx->setAssetWriter([this](const std::string& uri, const std::string& content) {
        if (uri.size() > 7 && uri.compare(uri.size() - 7, 7, ".agrmat") == 0 && m_shared && m_shared->materials())
            if (auto mat = parseMaterial(content)) {
                (void)m_shared->materials()->save(uri, mat.value());
                return;
            }
        (void)m_engine->vfs().writeText(uri, content);
    });
    m_shared = std::make_unique<EditorShared>(EditorShared{engine, *m_ctx});
    m_shared->platform = m_platform;
    m_shared->render = render;
    m_shared->twod = engine.service<TwoDPlugin>();
    m_shared->audio = engine.service<AudioPlugin>();
    m_shared->ui = engine.service<UIPlugin>();
    m_shared->animation = engine.service<AnimationPlugin>();
    if (m_shared->audio) m_shared->audio->setRunning(false);  // sources play in play mode only
    if (m_shared->ui) m_shared->ui->setRunning(false);
    if (m_shared->animation) m_shared->animation->setRunning(false);
    if (m_shared->twod) m_shared->twod->setPreviewWhilePaused(true);  // particles animate in edit mode
    if (auto* scripts = engine.service<ScriptPlugin>()) {
        scripts->setRunning(false);  // scripts run in play mode only
        scripts->setHotReload(true);
    }

    // Settings live in the per-user preference folder.
    if (char* pref = SDL_GetPrefPath("Superessence Studio", "AGR Editor")) {
        m_settingsDir = pref;
        SDL_free(pref);
    } else {
        m_settingsDir = (fs::temp_directory_path() / "agr_editor").string();
    }
    if (!m_options.smokeTestDir.empty()) m_settingsDir = (fs::path(m_options.smokeTestDir) / "settings").string() + "/";
    if (!m_options.galleryDir.empty()) m_settingsDir = (fs::path(m_options.galleryDir) / "settings").string() + "/";
    if (!m_options.mobileTestDir.empty()) {
        m_options.mobile = true;
        m_settingsDir = (fs::path(m_options.mobileTestDir) / "settings").string() + "/";
    }
    m_shared->mobile = m_options.mobile;
    m_iniPath = m_settingsDir + (m_options.mobile ? "imgui_mobile.ini" : "imgui.ini");  // each layout kept separately
    loadSettings();
    m_wizard.location = defaultProjectsFolder();
    setupMcp();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = m_iniPath.c_str();
    m_layoutBuilt = fs::exists(m_iniPath);
    ImGui_ImplSDL3_InitForOther(m_platform->window());
    m_platform->setRawEventHook([](const void* e) { ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event*>(e)); });
    float dpi = SDL_GetWindowDisplayScale(m_platform->window());
    if (dpi <= 0.0f) dpi = 1.0f;
#if defined(AGR_PLATFORM_ANDROID)
    dpi *= 0.8f;  // phones and tablets: a little denser than the system scale, to fit the panels
    ImGui::GetStyle().TouchExtraPadding = {4.0f * dpi, 4.0f * dpi};  // easier to hit with a finger
#endif
    m_shared->fonts = applyAgrTheme(m_options.resourcesDir + "/fonts", dpi);
    m_docs.setDirectory(m_options.resourcesDir + "/docs");
    m_shared->resourcesDir = m_options.resourcesDir;
    if (m_options.mobile) applyTouchStyle(dpi);

    m_imgui = std::make_unique<ImGuiRenderer>(*render->device());
    if (Status s = m_imgui->initialize(); !s) return s;

    engine.events().subscribe<FileDroppedEvent>([this](const FileDroppedEvent& e) {
        if (m_ctx->hasProject()) m_assets.importFiles(*m_shared, {e.path});
    });
    engine.setCloseRequestHandler([this] {
        if (!m_ctx->hasProject() || !m_shared->anyTabDirty()) return true;
        m_shared->runGuardedAllTabs([this] { m_engine->requestQuit(); });
        return false;  // the "unsaved changes" dialog decides
    });

    if (!m_options.smokeTestDir.empty()) {
        ProjectSettings settings;
        settings.name = "Smoke Test";
        auto project = Project::create(fs::path(m_options.smokeTestDir) / "SmokeProject", settings, SceneTemplate::Empty3D,
                                       m_options.resourcesDir + "/templates/assets");
        if (!project) return project.error();
        openProject(project.value().root().string());
    } else if (!m_options.mobileTestDir.empty()) {
        ProjectSettings settings;
        settings.name = "Mobile Test";
        auto project = Project::create(fs::path(m_options.mobileTestDir) / "MobileProject", settings, SceneTemplate::Showcase3D,
                                       m_options.resourcesDir + "/templates/assets");
        if (!project) return project.error();
        openProject(project.value().root().string());
    } else if (!m_options.galleryDir.empty()) {
        ProjectSettings settings;
        settings.name = "Template Gallery";
        auto project = Project::create(fs::path(m_options.galleryDir) / "GalleryProject", settings, SceneTemplate::Empty2D,
                                       m_options.resourcesDir + "/templates/assets");
        if (!project) return project.error();
        openProject(project.value().root().string());
    } else if (!m_options.projectPath.empty()) {
        openProject(m_options.projectPath);
    }
    AGR_LOG_INFO("Editor", "AGR Editor ready ({} UI on {})", ImGui::GetVersion(), rhi::enumName(render->device()->info().backend));
    return {};
}

void EditorApp::loadSettings() {
    m_recent = RecentProjects::fromJson(readText(fs::path(m_settingsDir) / "editor_settings.json"));
    const auto prefs = nlohmann::json::parse(readText(fs::path(m_settingsDir) / "editor_prefs.json"), nullptr, false);
    if (prefs.is_object()) {
        m_autosaveSeconds = std::max(0.0, prefs.value("autosaveSeconds", m_autosaveSeconds));
        if (prefs.contains("mcp")) m_mcp.fromJson(prefs["mcp"]);
    }
    if (m_ctx) m_ctx->setAutosaveInterval(m_autosaveSeconds);
}

void EditorApp::saveSettings() {
    writeText(fs::path(m_settingsDir) / "editor_settings.json", m_recent.toJson());
    writeText(fs::path(m_settingsDir) / "editor_prefs.json", nlohmann::json{{"autosaveSeconds", m_autosaveSeconds}, {"mcp", m_mcp.toJson()}}.dump(2));
}

Status EditorApp::openProject(const std::string& path) {
    auto project = Project::open(path);
    if (!project) {
        m_shared->notify("Projet introuvable : " + project.error().message);
        m_recent.remove(path);
        saveSettings();
        return project.error();
    }
    m_shared->releaseThumbnails();
    m_shared->assetFolder.clear();
    if (Status s = m_ctx->openProject(std::move(project.value())); !s) {
        m_shared->notify("Ouverture impossible : " + s.error().message);
        return s;
    }
    m_recent.touch(fs::absolute(path).string());
    saveSettings();
    m_ctx->setAutosaveInterval(m_autosaveSeconds);
    m_recoveries = m_ctx->pendingRecoveries();  // the editor stopped without saving them
    m_openRecoveryPopup = !m_recoveries.empty();
    if (kDesktopFileAccess) m_packages.loadProjectPlugins(*m_shared);
    m_shared->notify("Projet ouvert : " + m_ctx->project().settings().name);
    return {};
}

void EditorApp::createProject() {
    Wizard& w = m_wizard;
    w.error.clear();
    if (w.name.empty() || w.name.find_first_of("/\\:*?\"<>|") != std::string::npos) {
        w.error = "Nom invalide (caractères interdits : / \\ : * ? \" < > |).";
        return;
    }
    if (!w.desktop && !w.android) {
        w.error = "Choisissez au moins une plateforme cible.";
        return;
    }
    ProjectSettings settings;
    settings.name = w.name;
    settings.mode = w.mode;
    settings.targetDesktop = w.desktop;
    settings.targetAndroid = w.android;
    const fs::path folder = fs::path(w.location) / w.name;
    auto project = Project::create(folder, settings, w.tmpl, m_options.resourcesDir + "/templates/assets");
    if (!project) {
        w.error = project.error().message;
        return;
    }
    (void)openProject(folder.string());
}

void EditorApp::onShutdown(Engine&) {
    if (!ImGui::GetCurrentContext()) return;
    m_viewport.release(*m_shared);
    m_materialPreview.release(*m_shared);
    m_shaderPreview.release(*m_shared);
    m_shared->releaseThumbnails();
    m_imgui->shutdown();
    m_imgui.reset();  // GPU objects must go while the device still exists (plugins unload after onShutdown)
    ImGui_ImplSDL3_Shutdown();
    if (m_platform) m_platform->setRawEventHook(nullptr);
    ImGui::DestroyContext();
    saveSettings();
}

// =================================================================== frame
void EditorApp::onUpdate(Engine&, const FrameTime& time) {
    ++m_frame;
    if (auto* scripts = m_engine->service<ScriptPlugin>()) {  // scripts follow the play state
        if (scripts->scripts() && scripts->scripts() != m_debuggedScripts) {
            m_debuggedScripts = scripts->scripts();
            m_debuggedScripts->setBreakHandler([this](const ScriptBreak& b) { return onScriptBreak(b); });
        }
        if (m_stopAfterBreak) {
            m_stopAfterBreak = false;
            stopPlay();
        }
        const PlayState ps = m_ctx->playState();
        if (scripts->running() != (ps != PlayState::Edit)) scripts->setRunning(ps != PlayState::Edit);
        scripts->setPaused(ps == PlayState::Paused);
    }
    {  // audio, animation and UI input follow the play state too
        const PlayState ps = m_ctx->playState();
        const bool playing = ps != PlayState::Edit;
        if (auto* a = m_engine->service<AudioPlugin>()) {
            a->setRunning(playing);
            a->setPaused(ps == PlayState::Paused);
        }
        if (auto* an = m_engine->service<AnimationPlugin>()) an->setRunning(playing);  // paused: time scale 0 freezes it
        // 2D skeletons: in edit mode the pose of the bones is the rest pose of their skins.
        if (!playing && m_ctx->hasProject() && !m_animation.previewing()) captureBone2DRest(m_ctx->scene());
        if (auto* ui = m_engine->service<UIPlugin>()) ui->setRunning(ps == PlayState::Playing && m_viewport.gameView);
    }
    if (m_closeProjectRequested) {
        m_closeProjectRequested = false;
        m_viewport.release(*m_shared);
        m_materialPreview.release(*m_shared);
        m_shaderPreview.release(*m_shared);
        m_shared->releaseThumbnails();
        RenderPlugin* render = m_shared->render;
        const EditorFonts fonts = m_shared->fonts;
        m_ctx = std::make_unique<EditorContext>(*m_engine);
        m_shared = std::make_unique<EditorShared>(EditorShared{*m_engine, *m_ctx});
        m_shared->platform = m_platform;
        m_shared->render = render;
        m_shared->twod = m_engine->service<TwoDPlugin>();
        m_shared->audio = m_engine->service<AudioPlugin>();
        m_shared->ui = m_engine->service<UIPlugin>();
        m_shared->animation = m_engine->service<AnimationPlugin>();
        m_shared->fonts = fonts;
    }
    m_viewport.beginFrame(*m_shared);
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();
    if (m_options.mobile) {
        m_touch.update();
        throttleFrameRate();
    }
    {  // native folder dialog results (may arrive from another thread)
        std::lock_guard lock(m_dialogMutex);
        if (!m_dialogFolder.empty()) {
            if (m_dialogTarget == 1) m_wizard.location = m_dialogFolder;
            else if (m_dialogTarget == 2) {
                const std::string path = m_dialogFolder;
                m_shared->runGuarded([this, path] { (void)openProject(path); });
            }
            m_dialogFolder.clear();
        }
    }
    m_mcp.poll();  // AI clients: their tool calls run here, before the frame is drawn
    if (!m_mcpFrameSteps.empty()) {  // timed actions; a step may add another
        auto steps = std::move(m_mcpFrameSteps);
        m_mcpFrameSteps.clear();
        for (auto& stepFn : steps)
            if (stepFn(time.unscaledDeltaSeconds)) m_mcpFrameSteps.push_back(std::move(stepFn));
    }
    if (m_ctx->hasProject()) {
        m_ctx->update();
        drawEditor(time);
    } else {
        drawHub();
    }
    drawModals();
    drawHistory();
    drawCommandPalette();
    if (m_showDemo) ImGui::ShowDemoWindow(&m_showDemo);
    if (!m_options.smokeTestDir.empty()) smokeTest(time);
    if (!m_options.galleryDir.empty()) templateGallery();
    if (!m_options.mobileTestDir.empty()) mobileTest();
    if (!m_options.screenshot.empty() && m_frame == 40) captureNextFrame(m_options.screenshot);
    if (!m_options.screenshot.empty() && m_frame == 44) m_engine->requestQuit();
    if (!m_options.hubScreenshot.empty() && m_frame == 8) captureNextFrame(m_options.hubScreenshot);
    if (!m_options.hubScreenshot.empty() && m_frame == 10) m_engine->requestQuit();
    ImGui::Render();
    updateWindowTitle();
}

void EditorApp::onRender(Engine& engine, const FrameTime&) {
    rhi::Device* device = m_shared->device();
    if (!device) return;
    const math::Vec2 fb = engine.platform().framebufferSize();
    const u32 w = static_cast<u32>(fb.x), h = static_cast<u32>(fb.y);
    if (w == 0 || h == 0) return;
    device->beginFrame(w, h);
    if (m_ctx->hasProject()) {
        m_materialPreview.render(*m_shared, m_shared->previewMaterial);  // before the scene view: the stats panel shows the scene's frame
        m_shaderPreview.render(*m_shared, m_shared->shaderPreviewMaterial);
        m_viewport.renderScene(*m_shared);
    }
    m_imgui->render(ImGui::GetDrawData(), true);
    device->endFrame();
    if (!m_mcpShots.empty()) takeMcpShots(*device, w, h);
    if (!m_capturePath.empty()) {
        std::vector<u8> pixels;
        if (device->readBackbuffer(0, 0, w, h, pixels)) {
            if (auto png = encodePng(w, h, pixels)) {
                writeText(m_capturePath, std::string(png.value().begin(), png.value().end()));
                AGR_LOG_INFO("Editor", "screenshot saved to {}", m_capturePath);
            }
        }
        m_capturePath.clear();
    }
}

// =================================================================== MCP (AI clients)
void EditorApp::setupMcp() {
    McpEditorHooks hooks;
    hooks.context = [this]() -> EditorContext* { return m_ctx.get(); };
    hooks.openProject = [this](const std::string& folder) -> Status {
        if (m_ctx->playState() != PlayState::Edit) stopPlay();
        return openProject(folder);
    };
    hooks.play = [this] {
        if (m_ctx->playState() == PlayState::Edit) startPlay();
    };
    hooks.stop = [this] {
        if (m_ctx->playState() != PlayState::Edit) stopPlay();
    };
    hooks.screenshot = [this](const McpScreenshot& req, std::function<void(Result<std::string>)> done) {
        m_mcpShots.push_back({req, std::move(done)});
    };
    hooks.everyFrame = [this](std::function<bool(f64)> step) { m_mcpFrameSteps.push_back(std::move(step)); };
    hooks.templateAssets = fs::path(m_options.resourcesDir) / "templates" / "assets";
    if (const char* base = SDL_GetBasePath()) {  // the editor itself, for the Claude Desktop configuration
#ifdef _WIN32
        m_mcp.executable = (fs::path(base) / "agr_editor.exe").string();
#else
        m_mcp.executable = (fs::path(base) / "agr_editor").string();
#endif
    }
    m_mcp.init(std::move(hooks), [] { return static_cast<f64>(SDL_GetTicks()) / 1000.0; });
    if (m_options.mcpPort > 0 && m_options.mcpPort < 65536) m_mcp.port = static_cast<u16>(m_options.mcpPort);
    if (m_options.mcp || m_mcp.autoStart) {
        if (Status s = m_mcp.start(); !s) AGR_LOG_WARN("MCP", "MCP server not started: {}", s.error().message);
    }
}

void EditorApp::takeMcpShots(rhi::Device& device, u32 w, u32 h) {
    std::vector<McpShot> ready;
    for (auto it = m_mcpShots.begin(); it != m_mcpShots.end();) {
        if (it->request.waitFrames > 0) {
            --it->request.waitFrames;  // this frame was rendered after the request: one less to wait
            ++it;
        } else {
            ready.push_back(std::move(*it));
            it = m_mcpShots.erase(it);
        }
    }
    if (ready.empty()) return;
    std::vector<u8> pixels;
    if (!device.readBackbuffer(0, 0, w, h, pixels) || pixels.size() < static_cast<usize>(w) * h * 4) {
        for (auto& shot : ready) shot.done(makeError(Error::Code::Unsupported, "this graphics backend cannot read the frame back"));
        return;
    }
    for (auto& shot : ready) {
        // Window region: the scene (or game) view, converted from ImGui units to framebuffer pixels.
        u32 x0 = 0, y0 = 0, cw = w, ch = h;
        if (shot.request.sceneViewOnly && m_ctx->hasProject()) {
            const ImVec4 r = m_viewport.lastRect();
            const ImVec2 display = ImGui::GetIO().DisplaySize;
            if (r.z > 8.0f && r.w > 8.0f && display.x > 0.0f && display.y > 0.0f) {
                const float sx = static_cast<float>(w) / display.x, sy = static_cast<float>(h) / display.y;
                const float fx0 = std::clamp(r.x * sx, 0.0f, static_cast<float>(w)), fy0 = std::clamp(r.y * sy, 0.0f, static_cast<float>(h));
                const float fx1 = std::clamp((r.x + r.z) * sx, 0.0f, static_cast<float>(w)), fy1 = std::clamp((r.y + r.w) * sy, 0.0f, static_cast<float>(h));
                if (fx1 - fx0 >= 8.0f && fy1 - fy0 >= 8.0f) {
                    x0 = static_cast<u32>(fx0);
                    y0 = static_cast<u32>(fy0);
                    cw = static_cast<u32>(fx1) - x0;
                    ch = static_cast<u32>(fy1) - y0;
                }
            }
        }
        Image img;
        img.width = cw;
        img.height = ch;
        img.pixels.resize(static_cast<usize>(cw) * ch * 4);
        for (u32 y = 0; y < ch; ++y)
            std::copy_n(pixels.data() + (static_cast<usize>(y0 + y) * w + x0) * 4, static_cast<usize>(cw) * 4, img.pixels.data() + static_cast<usize>(y) * cw * 4);
        for (usize i = 3; i < img.pixels.size(); i += 4) img.pixels[i] = 255;  // the back buffer's alpha is not meaningful
        fitToMaxSize(img, std::max<u32>(64, shot.request.maxSize));
        auto png = encodePng(img.width, img.height, img.pixels);
        if (!png) shot.done(png.error());
        else shot.done(std::string(png.value().begin(), png.value().end()));
    }
}

void EditorApp::updateWindowTitle() {
    std::string title = "AGR ENGINE";
    if (m_ctx->hasProject()) {
        title += " — " + m_ctx->project().settings().name + " — ";
        title += m_ctx->scenePath().empty() ? std::string("(scène non enregistrée)") : fs::path(m_ctx->scenePath()).stem().string();
        if (m_ctx->dirty()) title += " *";
    }
    if (title != m_title && m_platform) {
        m_title = title;
        m_platform->setTitle(title);
    }
}

// ============================================================= project hub
void EditorApp::drawHub() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::toVec4(palette::kGraphite950));
    ImGui::Begin("##hub", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleColor();
    const float pad = 40.0f;
    ImGui::SetCursorPos({pad, pad});
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 logoPos = ImGui::GetCursorScreenPos();
    icons::drawAgrMark(dl, logoPos, 64.0f);
    ImGui::SetCursorPos({pad + 80.0f, pad + 4.0f});
    ImGui::PushFont(m_shared->fonts.semibold, 30.0f);
    ImGui::TextUnformatted("AGR ENGINE");
    ImGui::PopFont();
    ImGui::SetCursorPos({pad + 82.0f, pad + 42.0f});
    ImGui::TextColored(palette::toVec4(palette::kAmber), "BUILD BEYOND LIMITS.");
    ImGui::SameLine();
    ImGui::TextDisabled("  Superessence Studio — version %d.%d.%d", AGR_VERSION_MAJOR, AGR_VERSION_MINOR, AGR_VERSION_PATCH);

    ImGui::SetCursorPos({pad, pad + 100.0f});
    const float columnH = ImGui::GetContentRegionAvail().y - pad;
    // ---- recent projects
    ImGui::BeginChild("##recent", {std::max(320.0f, ImGui::GetContentRegionAvail().x * 0.36f), columnH}, ImGuiChildFlags_Borders);
    ImGui::PushFont(m_shared->fonts.semibold, 0.0f);
    ImGui::TextUnformatted("Projets récents");
    ImGui::PopFont();
    ImGui::Separator();
    if (m_recent.paths.empty()) ImGui::TextDisabled("Aucun projet récent.");
    std::string toOpen, toForget;
    for (const std::string& p : m_recent.paths) {
        ImGui::PushID(p.c_str());
        const std::string name = fs::path(p).filename().string();
        if (ImGui::Selectable("##p", false, ImGuiSelectableFlags_AllowDoubleClick, {0, 40})) toOpen = p;
        const ImVec2 a = ImGui::GetItemRectMin();
        icons::draw(ImGui::GetWindowDrawList(), icons::Kind::Folder, {a.x + 18, a.y + 20}, 18, palette::kAmber);
        ImGui::GetWindowDrawList()->AddText({a.x + 38, a.y + 3}, palette::kText, name.c_str());
        ImGui::GetWindowDrawList()->AddText({a.x + 38, a.y + 21}, palette::kTextMuted, p.c_str());
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem("Retirer de la liste")) toForget = p;
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (!toOpen.empty()) (void)openProject(toOpen);
    if (!toForget.empty()) {
        m_recent.remove(toForget);
        saveSettings();
    }
    ImGui::Spacing();
    if (ImGui::Button("Ouvrir un projet...", {-FLT_MIN, 0})) {
        m_dialogTarget = 2;
        SDL_ShowOpenFolderDialog(
            [](void* user, const char* const* files, int) {
                auto* app = static_cast<EditorApp*>(user);
                if (files && files[0]) {
                    std::lock_guard lock(app->m_dialogMutex);
                    app->m_dialogFolder = files[0];
                }
            },
            this, m_platform->window(), nullptr, false);
    }
    ImGui::EndChild();

    // ---- new project wizard
    ImGui::SameLine(0, 24.0f);
    ImGui::BeginChild("##wizard", {0, columnH}, ImGuiChildFlags_Borders);
    ImGui::PushFont(m_shared->fonts.semibold, 0.0f);
    ImGui::TextUnformatted("Nouveau projet");
    ImGui::PopFont();
    ImGui::Separator();
    Wizard& w = m_wizard;
    ImGui::TextDisabled("1. Type de jeu");
    const float cardW = (ImGui::GetContentRegionAvail().x - 2 * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
    for (ProjectMode m : {ProjectMode::Mode2D, ProjectMode::Mode25D, ProjectMode::Mode3D}) {
        ImGui::PushID(static_cast<int>(m));
        const bool sel = w.mode == m;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##card", {cardW, 96})) {
            w.mode = m;
            w.tmpl = defaultTemplateFor(m);
        }
        ImDrawList* cdl = ImGui::GetWindowDrawList();
        cdl->AddRectFilled(p, {p.x + cardW, p.y + 96}, ImGui::IsItemHovered() ? palette::kGraphite700 : palette::kGraphite800, 6.0f);
        if (sel) cdl->AddRect(p, {p.x + cardW, p.y + 96}, palette::kAmber, 6.0f, 2.0f);
        cdl->AddText(m_shared->fonts.semibold, 26.0f, {p.x + 14, p.y + 10}, sel ? palette::kAmber : palette::kText, modeLabel(m));
        cdl->AddText({p.x + 14, p.y + 48}, palette::kTextMuted, modeDescription(m));
        ImGui::PopID();
        ImGui::SameLine();
    }
    ImGui::NewLine();
    ImGui::Spacing();
    ImGui::TextDisabled("2. Modèle");
    for (SceneTemplate t : templatesFor(w.mode))
        if (ImGui::Selectable(templateName(t), w.tmpl == t)) w.tmpl = t;
    ImGui::TextWrapped("%s", templateDescription(w.tmpl));
    ImGui::TextDisabled("Les modèles « Jeu : » sont des jeux complets et jouables, à modifier librement.");
    ImGui::Spacing();
    ImGui::TextDisabled("3. Nom et emplacement");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##name", &w.name);
    ImGui::SetNextItemWidth(-110.0f);
    ImGui::InputText("##location", &w.location);
    ImGui::SameLine();
    ImGui::BeginDisabled(!kDesktopFileAccess);
    const bool browse = ImGui::Button("Parcourir...", {-FLT_MIN, 0});
    ImGui::EndDisabled();
    if (!kDesktopFileAccess && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Sur Android, les projets sont dans le stockage de l'application");
    if (browse) {
        m_dialogTarget = 1;
        SDL_ShowOpenFolderDialog(
            [](void* user, const char* const* files, int) {
                auto* app = static_cast<EditorApp*>(user);
                if (files && files[0]) {
                    std::lock_guard lock(app->m_dialogMutex);
                    app->m_dialogFolder = files[0];
                }
            },
            this, m_platform->window(), w.location.c_str(), false);
    }
    ImGui::TextDisabled("Dossier du projet : %s", (fs::path(w.location) / w.name).string().c_str());
    ImGui::Spacing();
    ImGui::TextDisabled("4. Plateformes cibles");
    ImGui::Checkbox("Windows / Linux", &w.desktop);
    ImGui::SameLine();
    ImGui::Checkbox("Android", &w.android);
    if (w.android) ImGui::TextColored(palette::toVec4(palette::kWarning), "Export APK / AAB : Fichier > Exporter le jeu (éditeur sur ordinateur).");
    ImGui::Spacing();
    if (!w.error.empty()) ImGui::TextColored(palette::toVec4(palette::kError), "%s", w.error.c_str());
    ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kAmber));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.72f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kGraphite950));
    if (ImGui::Button("Créer et ouvrir", {220, 38})) createProject();
    ImGui::PopStyleColor(3);
    ImGui::EndChild();
    ImGui::End();
}

// ================================================================== editor
void EditorApp::buildDefaultLayout(unsigned int dockspace) {
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetWindowSize());  // the dock host, below the toolbar and tabs
    ImGuiID center = dockspace;
    if (m_options.mobile) {  // small screens: the scene view, and every panel as a tab on the right
        const ImGuiID side = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.40f, nullptr, &center);
        for (const char* w : {"Statistiques", "Profileur", "Console", "Assets", "Animation", "Machine à états", "Mixeur audio", "Budget mobile",
                              "Historique", "Débogueur de scripts", "Effets de particules", "Entrées", "Localisation", "Hiérarchie", "Inspecteur"})
            ImGui::DockBuilderDockWindow(w, side);
        ImGui::DockBuilderDockWindow("Logique visuelle", center);
        ImGui::DockBuilderDockWindow("Documentation", center);
        ImGui::DockBuilderDockWindow("Shader", center);
        ImGui::DockBuilderDockWindow("Script", center);
        ImGui::DockBuilderDockWindow("Scène", center);
        ImGui::DockBuilderFinish(dockspace);
        return;
    }
    const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
    const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, nullptr, &center);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.30f, nullptr, &center);
    ImGui::DockBuilderDockWindow("Hiérarchie", left);
    ImGui::DockBuilderDockWindow("Inspecteur", right);
    ImGui::DockBuilderDockWindow("Statistiques", right);
    ImGui::DockBuilderDockWindow("Profileur", right);
    ImGui::DockBuilderDockWindow("Assets", bottom);
    ImGui::DockBuilderDockWindow("Console", bottom);
    ImGui::DockBuilderDockWindow("Animation", bottom);
    ImGui::DockBuilderDockWindow("Machine à états", bottom);
    ImGui::DockBuilderDockWindow("Mixeur audio", bottom);
    ImGui::DockBuilderDockWindow("Shader", center);
    ImGui::DockBuilderDockWindow("Script", center);
    ImGui::DockBuilderDockWindow("Logique visuelle", center);
    ImGui::DockBuilderDockWindow("Documentation", center);
    ImGui::DockBuilderDockWindow("Scène", center);
    ImGui::DockBuilderFinish(dockspace);
}

void EditorApp::drawEditor(const FrameTime& time) {
    drawMenuBar();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float toolbarH = ImGui::GetFrameHeight() + 14.0f, statusH = ImGui::GetFrameHeight() + 4.0f;
    const float tabsH = ImGui::GetFrameHeight() + 6.0f;
    drawToolbar(toolbarH);
    drawSceneTabs(vp->WorkPos.y + toolbarH, tabsH);

    ImGui::SetNextWindowPos({vp->WorkPos.x, vp->WorkPos.y + toolbarH + tabsH});
    ImGui::SetNextWindowSize({vp->WorkSize.x, vp->WorkSize.y - toolbarH - tabsH - statusH});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("##dockhost", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoDocking);
    ImGui::PopStyleVar();
    const ImGuiID dockspace = ImGui::GetID("AgrDockspace");
    // Phones: the window starts in one orientation and turns, and a layout saved on another
    // screen does not fit: rebuild it when the usable size changes a lot (and once at start).
    if (m_options.mobile && vp->WorkSize.y > 200.0f) {
        const ImVec2 now = vp->WorkSize;
        const bool changed = std::fabs(now.x - m_layoutSize.x) > 0.15f * now.x || std::fabs(now.y - m_layoutSize.y) > 0.15f * now.y;
        if (changed) {
            m_resetLayout = true;
            m_layoutSize = now;
        }
    }
    if (!m_layoutBuilt || m_resetLayout) {
        buildDefaultLayout(dockspace);
        m_layoutBuilt = true;
        m_resetLayout = false;
    }
    ImGui::DockSpace(dockspace);
    ImGui::End();

    m_viewport.draw(*m_shared, time);
    m_hierarchy.draw(*m_shared);
    m_shared->previewMaterial.clear();  // the inspector sets it again while it shows a material
    m_inspector.draw(*m_shared, m_materialPreview);
    m_shared->shaderPreviewMaterial.clear();  // the shader editor sets it again while it is visible
    m_shaderEditor.draw(*m_shared, m_shaderPreview);
    m_scriptEditor.draw(*m_shared);
    m_assets.draw(*m_shared);
    m_console.draw(*m_shared);
    m_stats.draw(*m_shared, time);
    m_mixer.draw(*m_shared, time);
    m_inputPanel.draw(*m_shared);
    m_localizationPanel.draw(*m_shared);
    m_animation.draw(*m_shared, time);
    m_stateMachine.draw(*m_shared);
    m_logic.draw(*m_shared);
    m_shaderGraph.draw(*m_shared, m_shaderPreview);
    m_docs.draw(*m_shared);
    m_packages.draw(*m_shared);
    m_profiler.draw(*m_shared);
    m_network.draw(*m_shared);
    m_scriptDebugger.draw(*m_shared);
    m_particles.draw(*m_shared, m_options.resourcesDir + "/templates/assets");
    m_sheetEditor.draw(*m_shared);
    m_physicsLayers.draw(*m_shared);
    m_export.draw(*m_shared, std::filesystem::path(m_options.resourcesDir).parent_path().string());
    m_projectSettings.draw(*m_shared);
    m_mobileBudget.draw(*m_shared);
    m_procGen.draw(*m_shared);
    m_controlRig.draw(*m_shared);
    m_gameplay.draw(*m_shared);
    m_mcp.draw(*m_shared);
    if (m_mcp.settingsChanged) {
        m_mcp.settingsChanged = false;
        saveSettings();
    }
    if (m_projectSettings.autosaveChanged) {
        m_projectSettings.autosaveChanged = false;
        m_autosaveSeconds = m_ctx->autosaveInterval();
        saveSettings();
        updateWindowTitle();
    }
    drawRecoveryModal();
    drawStatusBar(statusH);
    handleShortcuts();
}

void EditorApp::startPlay() {
    m_animation.endPreview(*m_shared);  // the game starts from the edited values
    if (m_ctx->playState() == PlayState::Edit) {
        m_gameViewBeforePlay = m_viewport.gameView;
        m_viewport.gameView = true;
    }
    m_ctx->play();
}

ScriptDebugAction EditorApp::onScriptBreak(const ScriptBreak& b) {
    // Scripts run in the plugins' update, before the editor's ImGui frame; anything else
    // (no window, a script run from inside a frame) cannot show the debugger: keep going.
    rhi::Device* device = m_shared ? m_shared->device() : nullptr;
    if (!device || !m_imgui || ImGui::GetCurrentContext()->WithinFrameScope || m_ctx->playState() == PlayState::Edit)
        return ScriptDebugAction::Continue;
    AGR_LOG_INFO("Debug", "script arrêté ({}) : {}:{}", b.reason == ScriptBreak::Reason::Error ? "erreur" : "débogueur", b.source, b.line);
    m_shared->showScriptDebugger = true;
    m_scriptDebugger.beginBreak(b);
    Engine& engine = *m_engine;
    int frames = 0;
    for (;;) {
        if (!engine.platform().pollEvents(engine.events(), engine.input())) {
            engine.requestQuit();
            m_stopAfterBreak = true;
            return ScriptDebugAction::Stop;
        }
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const std::optional<ScriptDebugAction> action = m_scriptDebugger.drawBreak(*m_shared, b);
        ImGui::Render();
        const math::Vec2 fb = engine.platform().framebufferSize();
        if (fb.x > 0.0f && fb.y > 0.0f) {
            device->beginFrame(static_cast<u32>(fb.x), static_cast<u32>(fb.y));
            m_imgui->render(ImGui::GetDrawData(), true);
            device->endFrame();
        }
        if (action) {
            if (*action == ScriptDebugAction::Stop) m_stopAfterBreak = true;
            return *action;
        }
        // Automated runs never wait for a user: a few frames of the break view, then continue.
        const bool automated = !m_options.smokeTestDir.empty() || !m_options.galleryDir.empty() || !m_options.mobileTestDir.empty() ||
                               !m_options.screenshot.empty();
        if (automated && ++frames >= 3) {
            ++m_debugBreaks;
            if (!m_options.smokeTestDir.empty() && m_debugBreaks == 1) {
                std::vector<u8> pixels;
                const u32 w = static_cast<u32>(fb.x), h = static_cast<u32>(fb.y);
                if (device->readBackbuffer(0, 0, w, h, pixels))
                    if (auto png = encodePng(w, h, pixels))
                        writeText((fs::path(m_options.smokeTestDir) / "editor_debugger.png").string(), std::string(png.value().begin(), png.value().end()));
            }
            return ScriptDebugAction::Continue;
        }
    }
}

void EditorApp::stopPlay() {
    if (m_ctx->playState() == PlayState::Edit) return;
    // Scripts get onDestroy while the played scene still exists, before it is restored.
    if (auto* scripts = m_engine->service<ScriptPlugin>()) scripts->setRunning(false);
    if (auto* a = m_engine->service<AudioPlugin>()) a->setRunning(false);
    if (auto* an = m_engine->service<AnimationPlugin>()) an->setRunning(false);
    if (auto* ui = m_engine->service<UIPlugin>()) ui->setRunning(false);
    m_ctx->stop();
    m_viewport.gameView = m_gameViewBeforePlay;
}

void EditorApp::saveOrSaveAs() {
    m_animation.endPreview(*m_shared);  // previewed values are not part of the scene
    if (m_ctx->playState() != PlayState::Edit) {
        m_shared->notify("Arrêtez le jeu avant d'enregistrer.");
        return;
    }
    if (m_ctx->scenePath().empty()) {
        m_saveAsName = m_ctx->scene().name();
        m_shared->openSaveAsPopup = true;
        return;
    }
    if (Status s = m_ctx->saveScene(); !s) m_shared->notify("Enregistrement impossible : " + s.error().message);
    else m_shared->notify("Scène enregistrée : " + m_ctx->scenePath());
}

void EditorApp::drawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    EditorContext& ctx = *m_ctx;
    if (ImGui::BeginMenu("Fichier")) {
        if (ImGui::BeginMenu("Nouvelle scène")) {
            for (SceneTemplate t : allTemplates())
                if (ImGui::MenuItem(templateName(t))) m_ctx->newSceneInNewTab(t);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Ouvrir une scène")) {
            for (const std::string& scene : ctx.project().listScenes())
                if (ImGui::MenuItem(scene.c_str(), nullptr, scene == ctx.scenePath()))
                    m_shared->openSceneTab(scene);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Enregistrer", "Ctrl+S")) saveOrSaveAs();
        if (ImGui::MenuItem("Enregistrer sous...", "Ctrl+Maj+S")) {
            m_saveAsName = ctx.scene().name();
            m_shared->openSaveAsPopup = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exporter le jeu...", nullptr, false, ctx.playState() == PlayState::Edit && kDesktopFileAccess)) m_export.open = true;
        if (!kDesktopFileAccess && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("L'export (PC, APK, AAB) se fait avec l'éditeur sur ordinateur (SDK Android, JDK, Gradle)");
        ImGui::Separator();
        // Applied at the start of the next frame: panels still use the context this frame.
        if (ImGui::MenuItem("Fermer la scène", "Ctrl+W")) closeSceneTab(m_ctx->activeTab());
        if (ImGui::MenuItem("Paramètres du projet...")) m_projectSettings.open = true;
        ImGui::Separator();
        if (ImGui::MenuItem("Fermer le projet")) m_shared->runGuardedAllTabs([this] { m_closeProjectRequested = true; });
        if (ImGui::MenuItem("Quitter")) m_shared->runGuardedAllTabs([this] { m_engine->requestQuit(); });
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Édition")) {
        const std::string undoLabel = "Annuler " + ctx.undoStack().undoLabel();
        const std::string redoLabel = "Rétablir " + ctx.undoStack().redoLabel();
        if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, ctx.undoStack().canUndo())) ctx.undo();
        if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, ctx.undoStack().canRedo())) ctx.redo();
        ImGui::Separator();
        const bool any = !ctx.selection().empty();
        if (ImGui::MenuItem("Dupliquer", "Ctrl+D", false, any)) ctx.duplicateSelection();
        if (ImGui::MenuItem("Grouper", "Ctrl+G", false, any)) ctx.groupSelection();
        if (ImGui::MenuItem("Supprimer", "Suppr", false, any)) ctx.deleteSelection();
        if (ImGui::MenuItem("Renommer", "F2", false, any)) m_shared->renameSelection = true;
        if (ImGui::MenuItem("Tout sélectionner", "Ctrl+A")) ctx.selectAll();
        if (ImGui::MenuItem("Cadrer la sélection", "F", false, any)) ctx.focusSelection();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Créer")) {
        auto createItem = [&](const char* label, CreateKind kind) {
            if (!ImGui::MenuItem(label)) return;
            // A CSG shape created with a CSG shape selected becomes its operand (child).
            ecs::Entity parent{};
            if (kind == CreateKind::CsgBox && !ctx.selection().empty()) {
                const ecs::Entity sel = ctx.scene().findByUuid(ctx.selection().primary());
                if (!sel.isNull() && ctx.scene().registry().has<CsgShapeComponent>(sel)) parent = sel;
            }
            ctx.create(kind, parent);
        };
        if (!m_options.mobile) {
            for (const auto& [label, kind] : createMenuItems()) {
                if (!label) ImGui::Separator();
                else createItem(label, kind);
            }
        } else {
            // Phones: one short submenu per group (a long menu does not fit the screen height and
            // a finger cannot scroll it reliably), at most 9 entries each.
            static const char* kGroups[] = {"Entité", "Formes 3D", "2D", "3D", "Interface (UI)", "Audio"};
            std::vector<std::vector<std::pair<const char*, CreateKind>>> groups(1);
            for (const auto& item : createMenuItems()) {
                if (!item.first) groups.emplace_back();
                else groups.back().push_back(item);
            }
            for (usize gi = 0; gi < groups.size(); ++gi) {
                const auto& g = groups[gi];
                const std::string name = gi < std::size(kGroups) ? kGroups[gi] : "Autres";
                const usize parts = (g.size() + 8) / 9;
                for (usize part = 0; part < parts; ++part) {
                    const std::string title = parts > 1 ? name + " (" + std::to_string(part + 1) + "/" + std::to_string(parts) + ")" : name;
                    if (g.size() == 1 && parts == 1) {
                        createItem(g[0].first, g[0].second);
                        continue;
                    }
                    if (ImGui::BeginMenu(title.c_str())) {
                        for (usize k = part * 9; k < std::min(g.size(), (part + 1) * 9); ++k) createItem(g[k].first, g[k].second);
                        ImGui::EndMenu();
                    }
                }
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Affichage")) {
        if (ImGui::MenuItem("Réinitialiser la disposition")) m_resetLayout = true;
        ImGui::MenuItem("Vue jeu", nullptr, &m_viewport.gameView);
        ImGui::Separator();
        ImGui::MenuItem("Animation (timeline)", nullptr, &m_shared->showAnimation);
        ImGui::MenuItem("Machine à états", nullptr, &m_shared->showStateMachine);
        ImGui::MenuItem("Mixeur audio", nullptr, &m_shared->showMixer);
        ImGui::MenuItem("Entrées (actions)", nullptr, &m_shared->showInput);
        ImGui::MenuItem("Localisation (traductions)", nullptr, &m_shared->showLocalization);
        ImGui::MenuItem("Éditeur de shaders", nullptr, &m_shared->showShaderEditor);
        ImGui::MenuItem("Éditeur de scripts", nullptr, &m_shared->showScriptEditor);
        ImGui::MenuItem("Logique visuelle", nullptr, &m_shared->showLogic);
        ImGui::MenuItem("Graphe de shader", nullptr, &m_shared->showShaderGraph);
        ImGui::MenuItem("Plugins et paquets", nullptr, &m_shared->showPackages);
        ImGui::MenuItem("Profileur", nullptr, &m_shared->showProfiler);
        ImGui::MenuItem("Budget mobile", nullptr, &m_shared->showMobileBudget);
        ImGui::MenuItem("Génération procédurale", nullptr, &m_shared->showProcGen);
        ImGui::MenuItem("Control rig", nullptr, &m_shared->showControlRig);
        ImGui::MenuItem("Progression du jeu", nullptr, &m_shared->showGameplay);
        ImGui::MenuItem("Serveur MCP (IA)", nullptr, &m_shared->showMcp);
        ImGui::MenuItem("Réseau (profileur)", nullptr, &m_shared->showNetwork);
        ImGui::MenuItem("Débogueur de scripts", nullptr, &m_shared->showScriptDebugger);
        ImGui::MenuItem("Effets de particules", nullptr, &m_shared->showParticles);
        ImGui::MenuItem("Feuilles de sprites", nullptr, &m_shared->showSheetEditor);
        ImGui::MenuItem("Couches de collision", nullptr, &m_shared->showPhysicsLayers);
        ImGui::MenuItem("Historique (annuler)", nullptr, &m_showHistory);
        if (ImGui::MenuItem("Palette de commandes...", "Ctrl+Maj+P")) {
            m_paletteOpen = m_paletteFocus = true;
            m_paletteQuery.clear();
            m_paletteSelected = 0;
            m_paletteCommands = buildCommands();
        }
        ImGui::Separator();
        ImGui::MenuItem("Grille", nullptr, &m_viewport.showGrid);
        ImGui::MenuItem("Démo Dear ImGui (référence des widgets)", nullptr, &m_showDemo);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Graphismes")) {
        if (auto* r = m_shared->renderer()) {
            for (int t = 4; t >= 0; --t) {
                const auto tier = static_cast<GraphicsTier>(t);
                const GraphicsProfile p = graphicsProfile(tier);
                if (ImGui::MenuItem(p.name, nullptr, r->profile().tier == tier)) m_shared->render->applyProfile(*m_engine, tier);
            }
            ImGui::Separator();
            if (const rhi::Device* d = m_shared->device()) ImGui::TextDisabled("Backend : %s", rhi::enumName(d->info().backend));
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Aide")) {
        ImGui::TextDisabled("Raccourcis");
        ImGui::BulletText("Clic droit + WASD / ZQSD, E / C : survol de la vue");
        ImGui::BulletText("Alt + clic gauche : orbite   Molette : zoom   Clic molette : panoramique");
        ImGui::BulletText("W / E / R : déplacer / pivoter / échelle   F : cadrer");
        ImGui::BulletText("Ctrl+Z / Ctrl+Y : annuler / rétablir   Ctrl+D : dupliquer   Ctrl+G : grouper   Suppr : supprimer");
        ImGui::BulletText("Ctrl+P : jouer / arrêter   Ctrl+S : enregistrer   F12 : capture de l'éditeur");
        ImGui::Separator();
        if (ImGui::MenuItem("Documentation", "F1")) m_shared->showDocs = true;
        if (ImGui::BeginMenu("Guides")) {
            const char* guides[][2] = {{"Tutoriel : jeu 2D", "TUTORIAL_2D.md"}, {"Tutoriel : jeu 3D", "TUTORIAL_3D.md"}, {"Tutorial (English): 2D game", "TUTORIAL_2D_EN.md"}, {"Tutorial (English): 3D game", "TUTORIAL_3D_EN.md"}, {"Éditeur", "EDITOR.md"},          {"Scripts Lua", "SCRIPTING.md"}, {"Référence de l'API", "API.md"}, {"Logique visuelle", "LOGIC.md"},
                                       {"Rendu 3D", "3D.md"},            {"2D", "2D.md"},                 {"Physique", "PHYSICS.md"},
                                       {"Animation", "ANIMATION.md"},    {"Interface (UI)", "UI.md"},     {"Audio", "AUDIO.md"},
                                       {"Export PC / Android", "EXPORT.md"}, {"Plugins", "PLUGINS.md"},  {"Paquets", "PACKAGES.md"}};
            for (const auto& g : guides)
                if (ImGui::MenuItem(g[0])) m_shared->openDocRequest = g[1];
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void EditorApp::drawToolbar(float height) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize({vp->WorkSize.x, height});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::toVec4(palette::kGraphite950));
    ImGui::Begin("##toolbar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    icons::drawAgrMark(ImGui::GetWindowDrawList(), {ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - 2}, height - 12.0f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + height);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(m_ctx->project().settings().name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("/ %s%s", m_ctx->scenePath().empty() ? "scène non enregistrée" : m_ctx->scenePath().c_str(),
                        m_ctx->dirty() ? " *" : "");

    const float btn = ImGui::GetFrameHeight();
    ImGui::SameLine(vp->WorkSize.x * 0.5f - btn * 1.5f);
    const PlayState ps = m_ctx->playState();
    if (icons::button("##play", icons::Kind::Play, btn, ps == PlayState::Playing ? palette::kAmber : palette::kText,
                      "Jouer (Ctrl+P)", ps == PlayState::Playing))
        startPlay();
    ImGui::SameLine(0, 2);
    if (icons::button("##pause", icons::Kind::Pause, btn, ps == PlayState::Paused ? palette::kAmber : palette::kText, "Pause",
                      ps == PlayState::Paused))
        m_ctx->pause();
    ImGui::SameLine(0, 2);
    ImGui::BeginDisabled(ps == PlayState::Edit);
    if (icons::button("##stop", icons::Kind::Stop, btn, palette::kText, "Arrêter et restaurer la scène")) stopPlay();
    ImGui::EndDisabled();
    ImGui::End();
}

void EditorApp::drawStatusBar(float height) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - height});
    ImGui::SetNextWindowSize({vp->WorkSize.x, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 2});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::toVec4(palette::kGraphite950));
    ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::AlignTextToFramePadding();
    if (!m_shared->status.empty() && ImGui::GetTime() - m_shared->statusTime < 6.0) ImGui::TextUnformatted(m_shared->status.c_str());
    else ImGui::TextDisabled("Prêt");
    char right[200];
    const auto* device = m_shared->device();
    std::snprintf(right, sizeof right, "%s  ·  %s  ·  %.0f FPS  ·  %zu entités", device ? rhi::enumName(device->info().backend) : "-",
                  device ? device->info().renderer.c_str() : "-", m_engine->stats().fps, m_ctx->scene().entityCount());
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(right).x - 14.0f);
    ImGui::TextDisabled("%s", right);
    ImGui::End();
}

void EditorApp::drawSceneTabs(float y, float height) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x, y});
    ImGui::SetNextWindowSize({vp->WorkSize.x, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 3});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::toVec4(palette::kGraphite950));
    ImGui::Begin("##scenetabs", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    EditorContext& ctx = *m_ctx;
    const auto tabs = ctx.sceneTabs();
    usize toSelect = tabs.size(), toClose = tabs.size();
    if (ImGui::BeginTabBar("##scenes", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll |
                                           ImGuiTabBarFlags_TabListPopupButton)) {
        for (usize i = 0; i < tabs.size(); ++i) {
            bool keep = true;
            ImGuiTabItemFlags flags = tabs[i].dirty ? ImGuiTabItemFlags_UnsavedDocument : 0;
            // The active tab is forced selected only when it changed outside the tab bar (menus,
            // shortcuts, recovery); otherwise clicks drive the selection.
            if (i == ctx.activeTab() && m_tabsShownActive != i) flags |= ImGuiTabItemFlags_SetSelected;
            const std::string label = tabs[i].title + "###scene" + (tabs[i].path.empty() ? "untitled" + std::to_string(tabs[i].untitledId) : tabs[i].path);
            if (ImGui::BeginTabItem(label.c_str(), &keep, flags)) {
                if (i != ctx.activeTab() && m_tabsShownActive == ctx.activeTab()) toSelect = i;
                ImGui::EndTabItem();
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("%s", tabs[i].path.empty() ? "Scène non enregistrée" : tabs[i].path.c_str());
            if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) keep = false;
            if (!keep) toClose = i;
        }
        if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip))
            ctx.newSceneInNewTab(m_ctx->hasProject() ? defaultTemplateFor(ctx.project().settings().mode) : SceneTemplate::Empty3D);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Nouvelle scène (onglet)");
        ImGui::EndTabBar();
    }
    ImGui::End();
    m_tabsShownActive = ctx.activeTab();
    if (toClose < tabs.size()) {
        closeSceneTab(toClose);
    } else if (toSelect < tabs.size()) {
        if (Status st = ctx.switchTab(toSelect); !st) m_shared->notify(st.error().message);
        m_tabsShownActive = ctx.activeTab();
    }
}

void EditorApp::closeSceneTab(usize index) {
    EditorContext& ctx = *m_ctx;
    if (index >= ctx.tabCount()) return;
    if (!ctx.sceneTabs()[index].dirty) {
        (void)ctx.closeTab(index);
        return;
    }
    if (Status st = ctx.switchTab(index); !st) {  // show it while asking
        m_shared->notify(st.error().message);
        return;
    }
    m_shared->runGuarded([this] { (void)m_ctx->closeTab(m_ctx->activeTab()); });
}

void EditorApp::drawRecoveryModal() {
    if (m_openRecoveryPopup) {
        ImGui::OpenPopup("Récupérer les scènes non enregistrées");
        m_openRecoveryPopup = false;
    }
    if (!ImGui::BeginPopupModal("Récupérer les scènes non enregistrées", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("L'éditeur s'est fermé sans enregistrer ces scènes.");
    ImGui::TextDisabled("Une copie automatique plus récente que le fichier existe :");
    ImGui::Spacing();
    for (const auto& r : m_recoveries) {
        std::error_code ec;
        const auto when = fs::last_write_time(r.autosave, ec);
        const auto age = std::chrono::duration_cast<std::chrono::minutes>(fs::file_time_type::clock::now() - when).count();
        ImGui::BulletText("%s  (il y a %lld min)", r.scenePath.empty() ? "Scène sans nom" : r.scenePath.c_str(), static_cast<long long>(age));
    }
    ImGui::Spacing();
    if (ImGui::Button("Récupérer", {150, 0})) {
        u32 restored = 0;
        for (const auto& r : m_recoveries) {
            if (Status st = m_ctx->restoreRecovery(r); st) ++restored;
            else m_shared->notify("Récupération impossible : " + st.error().message);
        }
        m_shared->notify(std::to_string(restored) + " scène(s) récupérée(s) : enregistrez-les pour garder les changements");
        m_recoveries.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Supprimer les copies", {170, 0})) {
        for (const auto& r : m_recoveries) m_ctx->discardRecovery(r);
        m_recoveries.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Plus tard", {110, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {  // offered again next time
        m_recoveries.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::handleShortcuts() {
    EditorContext& ctx = *m_ctx;
    const ImGuiInputFlags global = ImGuiInputFlags_RouteGlobal;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, global)) saveOrSaveAs();
    if (ImGui::Shortcut(ImGuiKey_F1, global)) m_shared->showDocs = !m_shared->showDocs;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, global)) {
        m_saveAsName = ctx.scene().name();
        m_shared->openSaveAsPopup = true;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_W, global)) closeSceneTab(ctx.activeTab());
    if (ctx.tabCount() > 1) {  // Ctrl+Tab / Ctrl+Shift+Tab: next / previous scene tab
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Tab, global)) (void)ctx.switchTab((ctx.activeTab() + 1) % ctx.tabCount());
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Tab, global))
            (void)ctx.switchTab((ctx.activeTab() + ctx.tabCount() - 1) % ctx.tabCount());
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, global)) ctx.undo();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, global)) ctx.redo();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, global)) {
        if (ctx.playState() == PlayState::Edit) startPlay();
        else stopPlay();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P, global) || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_K, global)) {
        m_paletteOpen = true;
        m_paletteFocus = true;
        m_paletteQuery.clear();
        m_paletteSelected = 0;
        m_paletteCommands = buildCommands();
    }
    if (ImGui::Shortcut(ImGuiKey_F12, global)) {
        const auto stamp = static_cast<long long>(SDL_GetTicks());
        captureNextFrame((ctx.project().root() / "screenshots" / ("editor-" + std::to_string(stamp) + ".png")).string());
    }
    if (ImGui::GetIO().WantTextInput) return;  // the keys below are text while typing
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, global)) ctx.duplicateSelection();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G, global)) ctx.groupSelection();
    if (ImGui::Shortcut(ImGuiKey_Delete, global)) ctx.deleteSelection();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_A, global)) ctx.selectAll();
    if (ImGui::Shortcut(ImGuiKey_F2, global)) m_shared->renameSelection = true;
}

void EditorApp::drawModals() {
    EditorShared& s = *m_shared;
    if (s.openUnsavedPopup) {
        ImGui::OpenPopup("Modifications non enregistrées");
        s.openUnsavedPopup = false;
    }
    if (ImGui::BeginPopupModal("Modifications non enregistrées", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("La scène « %s » contient des modifications non enregistrées.", m_ctx->scene().name().c_str());
        ImGui::Spacing();
        if (ImGui::Button("Enregistrer", {150, 0})) {
            ImGui::CloseCurrentPopup();
            if (m_ctx->scenePath().empty()) {
                m_runPendingAfterSaveAs = true;
                m_saveAsName = m_ctx->scene().name();
                s.openSaveAsPopup = true;
            } else if (Status st = m_ctx->saveScene(); st) {
                if (s.pendingAction) s.pendingAction();
                s.pendingAction = nullptr;
            } else {
                s.notify("Enregistrement impossible : " + st.error().message);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Ne pas enregistrer", {150, 0})) {
            ImGui::CloseCurrentPopup();
            if (s.pendingAction) s.pendingAction();
            s.pendingAction = nullptr;
        }
        ImGui::SameLine();
        if (ImGui::Button("Annuler", {150, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
            s.pendingAction = nullptr;
        }
        ImGui::EndPopup();
    }

    if (s.openSaveAsPopup) {
        ImGui::OpenPopup("Enregistrer la scène sous");
        s.openSaveAsPopup = false;
    }
    if (ImGui::BeginPopupModal("Enregistrer la scène sous", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320);
        const bool enter = ImGui::InputText("##name", &m_saveAsName, ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string path = "scenes/" + m_saveAsName + ".agrscene";
        ImGui::TextDisabled("%s", path.c_str());
        const bool valid = !m_saveAsName.empty() && m_saveAsName.find_first_of("/\\:*?\"<>|") == std::string::npos;
        std::error_code ec;
        if (valid && m_ctx->hasProject() && fs::exists(m_ctx->project().root() / path, ec) && path != m_ctx->scenePath())
            ImGui::TextColored(palette::toVec4(palette::kWarning), "Ce fichier existe déjà et sera remplacé.");
        ImGui::BeginDisabled(!valid);
        if (ImGui::Button("Enregistrer", {150, 0}) || (enter && valid)) {
            if (Status st = m_ctx->saveSceneAs(path); !st) {
                s.notify("Enregistrement impossible : " + st.error().message);
            } else {
                s.notify("Scène enregistrée : " + path);
                if (m_runPendingAfterSaveAs && s.pendingAction) s.pendingAction();
                s.pendingAction = nullptr;
            }
            m_runPendingAfterSaveAs = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Annuler", {150, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            m_runPendingAfterSaveAs = false;
            s.pendingAction = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// ============================================================== smoke test
void EditorApp::pushMouse(u32 type, ImVec2 pos) {
    SDL_Event e{};
    e.type = type;
    const SDL_WindowID window = SDL_GetWindowID(m_platform->window());
    if (type == SDL_EVENT_MOUSE_MOTION) {
        e.motion.windowID = window;
        e.motion.x = pos.x;
        e.motion.y = pos.y;
    } else {
        e.button.windowID = window;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.clicks = 1;
        e.button.x = pos.x;
        e.button.y = pos.y;
    }
    SDL_PushEvent(&e);
}

void EditorApp::pushKey(u32 key, u32 scancode, u16 mod, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.windowID = SDL_GetWindowID(m_platform->window());
    e.key.key = key;
    e.key.scancode = static_cast<SDL_Scancode>(scancode);
    e.key.mod = mod;
    e.key.down = down;
    SDL_PushEvent(&e);
}

void EditorApp::check(bool condition, const char* what) {
    if (!condition) {
        m_failures.emplace_back(what);
        AGR_LOG_ERROR("SmokeTest", "FAILED: {}", what);
    }
}

/// Scripted end-to-end session driven through the same calls as the UI, with a
/// screenshot of the real editor window. Used by CI on every graphics backend.
/// Mobile mode: full frame rate while the user touches the screen or the game plays, 15 FPS
/// when nothing happens (battery and heat), back to full speed at the next touch.
void EditorApp::throttleFrameRate() {
    const ImGuiIO& io = ImGui::GetIO();
    const f64 now = ImGui::GetTime();
    const bool input = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsAnyMouseDown() || io.InputQueueCharacters.Size > 0 ||
                       !m_engine->input().touches().empty() || ImGui::IsAnyItemActive();
    if (input || m_ctx->playState() == PlayState::Playing) m_lastActivity = now;
    m_engine->setTargetFps(now - m_lastActivity < 1.5 ? 60u : 15u);
}

/// --mobile-test: the touch interface, scripted (layout, long press, finger scrolling, pinch).
namespace {
/// Largest vertical scroll among a window and its child windows (lists live in child windows).
float treeScroll(ImGuiWindow* root, float* maxOut = nullptr) {
    float scroll = 0.0f, maxScroll = 0.0f;
    for (ImGuiWindow* w : GImGui->Windows)
        if (w->RootWindow == root) {
            scroll = std::max(scroll, w->Scroll.y);
            maxScroll = std::max(maxScroll, w->ScrollMax.y);
        }
    if (maxOut) *maxOut = maxScroll;
    return scroll;
}
} // namespace

void EditorApp::mobileTest() {
    static float distance0 = 0.0f;
    static f32 scroll0 = 0.0f;
    static ImVec2 hierarchyPos, hierarchySize, viewPos, viewSize;
    auto finger = [this](u32 type, u64 id, ImVec2 p) {
        int w = 0, h = 0;
        SDL_GetWindowSize(m_platform->window(), &w, &h);
        SDL_Event e{};
        e.type = type;
        e.tfinger.touchID = 1;
        e.tfinger.fingerID = id;
        e.tfinger.x = p.x / static_cast<float>(w);
        e.tfinger.y = p.y / static_cast<float>(h);
        e.tfinger.pressure = 1.0f;
        e.tfinger.windowID = SDL_GetWindowID(m_platform->window());
        SDL_PushEvent(&e);
    };
    if (!m_ctx->hasProject()) return;
    switch (m_frame) {
        case 20: {
            ImGuiWindow* insp = ImGui::FindWindowByName("Inspecteur");
            ImGuiWindow* hier = ImGui::FindWindowByName("Hiérarchie");
            ImGuiWindow* view = ImGui::FindWindowByName("Scène");
            check(insp && hier && view && insp->DockNode && insp->DockNode == hier->DockNode, "mobile layout: panels share one tab bar");
            check(view && insp && view->DockNode != insp->DockNode, "mobile layout: the scene view has its own area");
            check(ImGui::GetStyle().ScrollbarSize >= 20.0f, "touch-sized scrollbars");
            if (hier) ImGui::FocusWindow(hier);  // the hierarchy tab in front
            if (view) viewPos = view->Pos, viewSize = view->Size;
            break;
        }
        case 24: {
            ImGuiWindow* hier = ImGui::FindWindowByName("Hiérarchie");
            if (hier) hierarchyPos = hier->Pos, hierarchySize = hier->Size;
            float maxScroll = 0.0f;
            scroll0 = hier ? treeScroll(hier, &maxScroll) : 0.0f;
            check(maxScroll > 0.0f, "the hierarchy of the showcase is long enough to scroll");
            // Finger drag upwards in the middle of the hierarchy.
            pushMouse(SDL_EVENT_MOUSE_MOTION, {hierarchyPos.x + hierarchySize.x * 0.5f, hierarchyPos.y + hierarchySize.y * 0.75f});
            break;
        }
        case 25: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, {hierarchyPos.x + hierarchySize.x * 0.5f, hierarchyPos.y + hierarchySize.y * 0.75f}); break;
        case 26: case 27: case 28: case 29: case 30: case 31:
            pushMouse(SDL_EVENT_MOUSE_MOTION, {hierarchyPos.x + hierarchySize.x * 0.5f,
                                               hierarchyPos.y + hierarchySize.y * (0.75f - 0.07f * static_cast<float>(m_frame - 25))});
            break;
        case 32: pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, {hierarchyPos.x + hierarchySize.x * 0.5f, hierarchyPos.y + hierarchySize.y * 0.33f}); break;
        case 34: {
            ImGuiWindow* hier = ImGui::FindWindowByName("Hiérarchie");
            check(hier && treeScroll(hier) > scroll0 + 20.0f, "a finger drag scrolls the hierarchy");
            // Long press on an entity row: its context menu.
            m_touch.longPressSeconds = 0.0f;  // frames are slow under the software renderer: any hold counts
            pushMouse(SDL_EVENT_MOUSE_MOTION, {hierarchyPos.x + hierarchySize.x * 0.4f, hierarchyPos.y + hierarchySize.y * 0.5f});
            break;
        }
        case 35: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, {hierarchyPos.x + hierarchySize.x * 0.4f, hierarchyPos.y + hierarchySize.y * 0.5f}); break;
        case 40: {
            check(m_touch.longPresses >= 1, "a long press is recognized");
            check(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), "a long press opens the context menu");
            pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, {hierarchyPos.x + hierarchySize.x * 0.4f, hierarchyPos.y + hierarchySize.y * 0.5f});
            m_touch.longPressSeconds = 0.55f;
            break;
        }
        case 42: pushKey(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE, true); break;
        case 43: pushKey(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE, false); break;
        case 45: {
            // Pinch in the scene view: two fingers moving apart zoom in.
            distance0 = m_ctx->camera().distance;
            const ImVec2 c{viewPos.x + viewSize.x * 0.5f, viewPos.y + viewSize.y * 0.55f};
            finger(SDL_EVENT_FINGER_DOWN, 1, {c.x - 40.0f, c.y});
            finger(SDL_EVENT_FINGER_DOWN, 2, {c.x + 40.0f, c.y});
            break;
        }
        case 46: case 47: case 48: case 49: case 50: {
            const ImVec2 c{viewPos.x + viewSize.x * 0.5f, viewPos.y + viewSize.y * 0.55f};
            const float d = 40.0f + 30.0f * static_cast<float>(m_frame - 45);
            finger(SDL_EVENT_FINGER_MOTION, 1, {c.x - d, c.y});
            finger(SDL_EVENT_FINGER_MOTION, 2, {c.x + d, c.y});
            break;
        }
        case 51: {
            const ImVec2 c{viewPos.x + viewSize.x * 0.5f, viewPos.y + viewSize.y * 0.55f};
            finger(SDL_EVENT_FINGER_UP, 1, {c.x - 190.0f, c.y});
            finger(SDL_EVENT_FINGER_UP, 2, {c.x + 190.0f, c.y});
            break;
        }
        case 53: {
            check(m_ctx->camera().distance < distance0 * 0.8f, "pinching zooms the scene view");
            check(m_ctx->selection().entities(m_ctx->scene()).size() <= 1, "two fingers do not box-select");
            break;
        }
        case 55: captureNextFrame((fs::path(m_options.mobileTestDir) / "editor_mobile_touch.png").string()); break;
        case 58: {
            m_exitCode = m_failures.empty() ? 0 : 1;
            AGR_LOG_INFO("MobileTest", "{} ({} failure(s))", m_failures.empty() ? "MOBILE TEST PASSED" : "MOBILE TEST FAILED", m_failures.size());
            m_engine->requestQuit();
            break;
        }
        default: break;
    }
}

/// --template-gallery: each game template is opened, played for two seconds and its game view
/// captured (visual check of the templates), then the editor quits.
void EditorApp::templateGallery() {
    static std::vector<SceneTemplate> games;
    if (games.empty()) {
        for (SceneTemplate t : allTemplates())
            if (isGameTemplate(t)) games.push_back(t);
        if (const char* only = std::getenv("AGR_GALLERY_ONLY")) {  // one template (1-based), for debugging
            const usize i = static_cast<usize>(std::atoi(only));
            if (i >= 1 && i <= games.size()) games = {games[i - 1]};
        }
    }
    constexpr u64 kStart = 10, kPerTemplate = 150;
    if (m_frame < kStart || !m_ctx->hasProject()) return;
    if (m_engine->localization().language() != "fr") m_engine->localization().setLanguage("fr");
    const u64 index = (m_frame - kStart) / kPerTemplate, phase = (m_frame - kStart) % kPerTemplate;
    if (index >= games.size()) {
        if (phase == 5) m_engine->requestQuit();
        return;
    }
    const SceneTemplate t = games[index];
    if (phase == 0) {
        stopPlay();
        m_ctx->newScene(t);
        m_ctx->camera().mode2D = templateMode(t) == ProjectMode::Mode2D;
        m_viewport.gameView = true;
    } else if (phase == 3) {
        startPlay();
    } else if (phase == 20) {
        // Optional Lua run in the game before the capture (e.g. start from a title menu).
        if (const char* code = std::getenv("AGR_GALLERY_LUA"); code && *code)
            if (auto* scripts = m_engine->service<ScriptPlugin>(); scripts && scripts->scripts())
                if (!scripts->scripts()->run(code, &m_ctx->scene())) AGR_LOG_WARN("Gallery", "AGR_GALLERY_LUA failed");
    } else if (phase == 125) {
        std::string name = templateName(t);
        for (char& c : name)
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
        captureNextFrame((fs::path(m_options.galleryDir) / (std::to_string(index + 1) + "_" + name + ".png")).string());
        AGR_LOG_INFO("Gallery", "captured {}", templateName(t));
    }
}

void EditorApp::smokeTest(const FrameTime&) {
    EditorContext& ctx = *m_ctx;
    Scene& scene = ctx.scene();
    static Uuid cubeId, spriteId, s_terrainId;
    // Texts are checked in French, whatever the machine's language (switched to English at the end).
    if (m_frame < 197 && m_engine->localization().language() != "fr") m_engine->localization().setLanguage("fr");
    switch (m_frame) {
        case 3: {
            check(ctx.hasProject(), "project opened");
            const auto cube = ctx.create(CreateKind::Cube);
            scene.registry().get<TransformComponent>(cube).position = {2.0f, 0.5f, 0.0f};
            ctx.rename(cube, "Smoke Cube");
            cubeId = scene.uuidOf(cube);
            check(ctx.addComponent(cube, "Spin") || !ComponentRegistry::instance().find("Spin"), "Spin plugin component added");
            const auto sprite = ctx.createSprite("assets://textures/agr_mark.png", {-2.0f, 1.0f, 0.0f});
            spriteId = scene.uuidOf(sprite);
            break;
        }
        case 6:
            check(ctx.undo(), "undo create sprite");
            check(scene.findByUuid(spriteId).isNull(), "sprite removed by undo");
            check(ctx.redo(), "redo create sprite");
            check(!scene.findByUuid(spriteId).isNull(), "sprite restored by redo");
            ctx.selection().assign({spriteId, cubeId});
            ctx.focusSelection();
            break;
        case 10: startPlay(); break;
        case 40: {
            check(ctx.playState() == PlayState::Playing, "playing");
            const auto cube = scene.findByUuid(cubeId);
            if (ComponentRegistry::instance().find("Spin") && !cube.isNull())
                check(!math::nearlyEqual(scene.registry().get<TransformComponent>(cube).rotation, math::Quat::identity()),
                      "the Spin system ran during play");
            stopPlay();
            check(ctx.playState() == PlayState::Edit, "stopped");
            const auto restored = scene.findByUuid(cubeId);
            check(!restored.isNull() && math::nearlyEqual(scene.registry().get<TransformComponent>(restored).rotation, math::Quat::identity()),
                  "stop restored the edited scene");
            break;
        }
        case 44: check(ctx.saveScene().ok(), "scene saved"); break;
        // ---- Real input path: SDL events -> ImGui -> viewport picking / shortcuts.
        case 46: {
            ctx.selection().clear();
            ImVec2 p;
            const auto cube = scene.findByName("Cube");  // template cube at (0, 0.5, 0)
            check(!cube.isNull() && m_viewport.worldToScreen(*m_shared, {0.0f, 0.5f, 0.0f}, p), "template cube visible in the viewport");
            m_smokeClick = p;
            pushMouse(SDL_EVENT_MOUSE_MOTION, p);
            break;
        }
        case 47: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, m_smokeClick); break;
        case 48: pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, m_smokeClick); break;
        case 50: {
            const auto cube = scene.findByName("Cube");
            check(!cube.isNull() && ctx.selection().primary() == scene.uuidOf(cube), "a click in the viewport selects the cube (picking)");
            m_smokeDeleted = ctx.selection().primary();
            pushKey(SDLK_DELETE, SDL_SCANCODE_DELETE, SDL_KMOD_NONE, true);
            break;
        }
        case 51: pushKey(SDLK_DELETE, SDL_SCANCODE_DELETE, SDL_KMOD_NONE, false); break;
        case 53:
            check(scene.findByUuid(m_smokeDeleted).isNull(), "the Delete key deletes the selection");
            pushKey(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL, true);
            break;
        case 54: pushKey(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL, false); break;
        case 56:
            check(!scene.findByUuid(m_smokeDeleted).isNull(), "Ctrl+Z restores the deleted entity");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor.png").string());
            break;
        case 60: {
            std::error_code ec;
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor.png", ec), "editor screenshot written");
            check(!ctx.dirty(), "no unsaved changes after save");
            // ---- 2D: showcase template, tile painting with real mouse events, animation in play mode.
            ctx.newScene(SceneTemplate::Showcase2D);  // replaces the scene: `scene` is stale from here
            Scene& showcase = ctx.scene();
            ctx.camera().mode2D = true;
            ctx.camera().position2D = {0.0f, 0.0f};
            ctx.camera().orthoSize = 6.0f;
            const auto ground = showcase.findByName("Ground");
            check(!ground.isNull() && showcase.registry().has<TilemapComponent>(ground), "showcase tilemap created");
            ctx.selection().set(showcase.uuidOf(ground));
            m_shared->brush.active = true;
            m_shared->brush.tool = TilemapBrush::Tool::Paint;
            m_shared->brush.tile = 18;  // crate
            // Ground at (-20, -5): cell (x, y) is centered on (x - 19.5, y - 4.5).
            check(m_viewport.worldToScreen(*m_shared, {0.5f, 1.5f, 0.0f}, m_smokeClick), "tile cell visible in the 2D view");
            pushMouse(SDL_EVENT_MOUSE_MOTION, m_smokeClick);
            break;
        }
        case 61: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, m_smokeClick); break;
        case 62: {
            ImVec2 p;
            check(m_viewport.worldToScreen(*m_shared, {2.5f, 1.5f, 0.0f}, p), "second tile cell visible");
            pushMouse(SDL_EVENT_MOUSE_MOTION, p);  // drag: Bresenham fills the cell in between
            m_smokeClick = p;
            break;
        }
        case 63: pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, m_smokeClick); break;
        case 65: {
            const auto& tm = scene.registry().get<TilemapComponent>(scene.findByName("Ground"));
            check(tm.tileAt(20, 6) == 18 && tm.tileAt(21, 6) == 18 && tm.tileAt(22, 6) == 18, "a mouse drag paints a line of tiles");
            check(ctx.undoStack().undoLabel() == "Paint Tiles", "one undo entry per paint stroke");
            check(ctx.selection().primary() == scene.uuidOf(scene.findByName("Ground")), "painting does not change the selection");
            const Renderer* renderer = m_shared->renderer();
            check(renderer && renderer->stats().tilesVisible > 100 && renderer->stats().lights2D >= 1 && renderer->stats().particlesVisible > 0,
                  "tilemap, 2D light and particles rendered");
            check(m_shared->twod && m_shared->twod->particleStats().particles > 0, "particles preview in edit mode");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_2d.png").string());
            break;
        }
        case 67:
            check(ctx.undo(), "undo the paint stroke");
            check(scene.registry().get<TilemapComponent>(scene.findByName("Ground")).tileAt(21, 6) == -1, "undo erases the painted tiles");
            m_shared->brush.active = false;
            startPlay();
            break;
        // Play mode: real key events drive the Lua hero through 2D physics.
        case 72: {
            m_smokeHeroX = scene.registry().get<TransformComponent>(scene.findByName("Hero")).position.x;
            pushKey(SDLK_RIGHT, SDL_SCANCODE_RIGHT, SDL_KMOD_NONE, true);
            // The animation tools draw while the game runs (state machine highlights the current state).
            ctx.selection().set(scene.uuidOf(scene.findByName("Hero")));
            m_shared->showAnimation = m_shared->showStateMachine = m_shared->showMixer = true;
            break;
        }
        case 86: {
            const auto hero = scene.findByName("Hero");
            check(!hero.isNull() && scene.registry().get<SpriteAnimatorComponent>(hero).clip == "run", "the state machine plays the run clip");
            check(m_shared->animation && m_shared->animation->animation().currentState(hero) == "Run", "the hero's Animator is in the Run state");
            const i32 frame = hero.isNull() ? -1 : scene.registry().get<SpriteRendererComponent>(hero).frame;
            check(frame >= 4 && frame <= 9, "the sprite animator shows run frames");
            pushKey(SDLK_RIGHT, SDL_SCANCODE_RIGHT, SDL_KMOD_NONE, false);
            break;
        }
        case 90: {
            const auto hero = scene.findByName("Hero");
            check(!hero.isNull() && scene.registry().get<TransformComponent>(hero).position.x > m_smokeHeroX + 0.5f,
                  "the Right key moves the scripted hero (input -> Lua -> physics)");
            auto* scripts = m_engine->service<ScriptPlugin>();
            check(scripts && scripts->scripts()->stats().instances >= 5 && scripts->scripts()->stats().errors == 0, "scripts run without errors");
            check(m_shared->audio && m_shared->audio->audio().sourcePlaying(scene.findByName("Music")), "the music plays in play mode");
            const Renderer* renderer = m_shared->renderer();
            check(renderer && renderer->stats().overlayQuads > 10, "the game UI (HUD) is drawn in the game view");
            // Real mouse on the on-screen "Jump" button of the HUD.
            const auto jump = scene.findByName("Jump");
            check(!jump.isNull() && m_viewport.uiToScreen({scene.registry().get<UIRectComponent>(jump).screenRect.x + 20.0f,
                                                            scene.registry().get<UIRectComponent>(jump).screenRect.y + 20.0f},
                                                           m_smokeClick),
                  "the Jump button is laid out in the game view");
            m_smokeHeroY = hero.isNull() ? 0.0f : scene.registry().get<TransformComponent>(hero).position.y;
            pushMouse(SDL_EVENT_MOUSE_MOTION, m_smokeClick);
            break;
        }
        case 92: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, m_smokeClick); break;
        case 96: {
            check(m_shared->ui && m_shared->ui->ui().isPressed(scene.findByName("Jump")), "a mouse press holds the UI button");
            check(m_shared->animation && m_shared->animation->animation().currentState(scene.findByName("Hero")) == "Air",
                  "the hero jumps (button -> Lua -> physics) and the state machine switches to Air");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_play_2d.png").string());
            break;
        }
        case 98: pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, m_smokeClick); break;
        case 100: {
            const auto hero = scene.findByName("Hero");
            check(!hero.isNull() && scene.registry().get<TransformComponent>(hero).position.y > m_smokeHeroY + 0.5f, "the hero rose");
            check(m_shared->audio && m_shared->audio->audio().stats().clips >= 2, "music and jump sound decoded");
            // Mobile preview: portrait phone with a notch, the mouse acting as a finger.
            m_viewport.devicePreset = 2;
            m_viewport.simulateTouch = true;
            break;
        }
        case 104: {
            const auto panel = scene.findByName("Score Panel");
            const auto right = scene.findByName("Right");
            const math::Vec4 pr = panel.isNull() ? math::Vec4{} : scene.registry().get<UIRectComponent>(panel).screenRect;
            check(m_shared->ui && m_shared->ui->ui().safeArea().y > 0.0f && pr.y >= m_shared->ui->ui().safeArea().y,
                  "the HUD avoids the simulated notch of the portrait phone");
            const math::Vec4 rr = right.isNull() ? math::Vec4{} : scene.registry().get<UIRectComponent>(right).screenRect;
            check(rr.z > 0.0f && m_viewport.uiToScreen({rr.x + rr.z * 0.5f, rr.y + rr.w * 0.5f}, m_smokeClick), "touch button visible in the preview");
            m_smokeHeroX = scene.registry().get<TransformComponent>(scene.findByName("Hero")).position.x;
            pushMouse(SDL_EVENT_MOUSE_MOTION, m_smokeClick);
            break;
        }
        case 105: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, m_smokeClick); break;
        case 115: {
            check(!m_engine->input().touches().empty(), "the mouse press became a touch");
            check(m_shared->ui && m_shared->ui->ui().isPressed(scene.findByName("Right")), "the simulated finger holds the Right button");
            pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, m_smokeClick);
            break;
        }
        case 117: {
            check(scene.registry().get<TransformComponent>(scene.findByName("Hero")).position.x > m_smokeHeroX + 0.3f,
                  "the touch button moves the hero right");
            check(ctx.selection().primary() == scene.uuidOf(scene.findByName("Hero")), "clicks on the game UI do not select scene objects");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_mobile.png").string());
            break;
        }
        case 121: {
            m_viewport.devicePreset = 0;
            m_viewport.simulateTouch = false;
            stopPlay();
            const auto restored = scene.findByName("Hero");
            check(!restored.isNull() && scene.registry().get<TransformComponent>(restored).position.x == -3.0f,
                  "stop restores the scene (hero back at its start)");
            check(m_shared->audio && !m_shared->audio->audio().sourcePlaying(scene.findByName("Music")), "stop silences the scene's sounds");
            // Animation timeline of a collectible (single clip), shown for the documentation screenshot.
            ctx.selection().set(scene.uuidOf(scene.findByName("Mushroom 2")));
            ImGui::SetWindowFocus("Animation");
            break;
        }
        case 125: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_animation.png").string()); break;
        case 127:
            m_shared->showAnimation = m_shared->showStateMachine = m_shared->showMixer = false;
            m_export.open = true;  // the export window draws (target: Android debug APK)
            break;
        case 131:
            check(!m_export.busy(), "the export window is idle until asked");
            m_export.open = false;
            break;
        case 134: {
            std::error_code ec;
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_2d.png", ec), "2D editor screenshot written");
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_play_2d.png", ec), "2D play screenshot written");
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_mobile.png", ec), "mobile preview screenshot written");
            // ---- 3D: showcase template (glTF models, .agrmat materials, lights, shadows, sky).
            ctx.newScene(SceneTemplate::Showcase3D);
            ctx.camera().mode2D = false;
            m_viewport.gameView = true;  // frame it like the game camera
            break;
        }
        case 162: {
            Renderer* renderer = m_shared->renderer();
            check(renderer && renderer->stats().modelsLoading == 0, "glTF models of the showcase loaded");
            check(renderer && renderer->stats().lights >= 2 && renderer->stats().shadowCasters > 10, "point / spot lights and shadow casters");
            // Instancing itself is covered by the GPU tests: the showcase's spheres all have their own
            // material (roughness / metal ramp), so here batches only must not exceed the meshes drawn.
            check(renderer && renderer->stats().meshBatches > 0 && renderer->stats().meshBatches <= renderer->stats().meshesVisible,
                  "meshes are drawn in batches");
            const ModelAsset* rock = m_shared->models() ? m_shared->models()->load("assets://3d/rock.glb") : nullptr;
            check(rock && rock->state == AssetState::Ready, "model loads through the editor (drag and drop path)");
            if (rock && rock->state == AssetState::Ready) {
                const auto root = ctx.instantiateModel(*rock, {-2.0f, 0.0f, 3.2f});
                check(!root.isNull() && ctx.undoStack().undoLabel() == "Add Model", "model instantiated as one undo step");
            }
            ctx.selection().clear();
            m_shared->inspectedAsset = "assets://3d/gold.agrmat";  // material editor + preview sphere
            break;
        }
        case 164: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_3d.png").string()); break;
        case 166: {
            std::error_code ec;
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_3d.png", ec), "3D editor screenshot written");
            check(static_cast<bool>(m_materialPreview.texture(*m_shared)), "material preview rendered");
            check(ctx.undo(), "undo the added model");
            break;
        }
        case 168: {
            // UI builder: drag the HUD's counter text in the game view (edit mode); a click picks the
            // topmost element (the text over its panel).
            const auto panel = scene.findByName("Counter");
            const math::Vec4 r = panel.isNull() ? math::Vec4{} : scene.registry().get<UIRectComponent>(panel).screenRect;
            check(r.z > 0.0f && m_viewport.uiToScreen({r.x + r.z * 0.5f, r.y + r.w * 0.5f}, m_smokeClick), "HUD laid out in the edit-mode game view");
            m_smokeUiPos = panel.isNull() ? math::Vec2{} : scene.registry().get<UIRectComponent>(panel).position;
            pushMouse(SDL_EVENT_MOUSE_MOTION, m_smokeClick);
            break;
        }
        case 169: pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, m_smokeClick); break;
        case 171: pushMouse(SDL_EVENT_MOUSE_MOTION, {m_smokeClick.x + 60.0f, m_smokeClick.y + 40.0f}); break;
        case 173: pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, {m_smokeClick.x + 60.0f, m_smokeClick.y + 40.0f}); break;
        case 175: {
            const auto panel = scene.findByName("Counter");
            check(!panel.isNull() && ctx.selection().primary() == scene.uuidOf(panel), "a click in the game view selects the UI element");
            const math::Vec2 moved = panel.isNull() ? math::Vec2{} : scene.registry().get<UIRectComponent>(panel).position;
            check(moved.x > m_smokeUiPos.x + 20.0f && moved.y > m_smokeUiPos.y + 10.0f, "dragging moves the UI element (UIRect position)");
            check(ctx.undoStack().undoLabel() == "Move UI Element", "one undo entry per UI drag");
            check(ctx.undo(), "undo the UI move");
            ctx.selection().clear();
            startPlay();
            break;
        }
        case 177: {  // navigation during play: an agent walks on the showcase's navigation mesh
            auto* nav = m_engine->service<NavigationPlugin>();
            const auto agent = scene.createEntity("Smoke Agent");
            scene.registry().get<TransformComponent>(agent).position = {-1.0f, 0.0f, 4.0f};
            scene.registry().emplace<NavAgentComponent>(agent).speed = 30.0f;
            scene.updateTransforms();
            check(nav && nav->navigation().navigateTo(scene, agent, {3.0f, 0.0f, 5.0f}), "a path is found on the 3D navigation mesh");
            check(nav && nav->navigation().stats().meshPolygons > 0, "the navigation mesh is built from the static colliders");
            break;
        }
        case 179: pushKey(SDLK_SPACE, SDL_SCANCODE_SPACE, SDL_KMOD_NONE, true); break;
        case 181: pushKey(SDLK_SPACE, SDL_SCANCODE_SPACE, SDL_KMOD_NONE, false); break;
        case 191: {
            check(!scene.findByName("Ball 1").isNull(), "Space throws a ball (Lua spawns a physics entity)");
            auto* p3 = m_engine->service<Physics3DPlugin>();
            check(p3 && p3->world().stats().bodies > 15, "3D physics bodies are simulated in play mode");
            const auto counter = scene.findByName("Counter");
            check(!counter.isNull() && scene.registry().get<UITextComponent>(counter).text.rfind("Balles : 1", 0) == 0,
                  "the HUD counter is updated by the script");
            const auto cube = scene.findByName("copper");
            check(!cube.isNull() && !math::nearlyEqual(scene.registry().get<TransformComponent>(cube).rotation, math::Quat::identity()),
                  "the spin animation turns the kinematic cube");
            check(m_shared->renderer() && m_shared->renderer()->stats().skinnedMeshes > 0, "the skinned character is drawn (GPU skinning)");
            check(m_shared->renderer() && m_shared->renderer()->stats().imageSky, "the HDR image sky lights the scene");
            {
                const auto agent = scene.findByName("Smoke Agent");
                check(!agent.isNull() && scene.registry().get<TransformComponent>(agent).position.x > -0.5f, "the navigation agent walks");
            }
            if (const Renderer* r = m_shared->renderer()) {
                // Bloom depends on the graphics profile (off on Low / Ultra Mobile, e.g. software GPUs).
                check(r->stats().postProcessing && (r->stats().bloomLevels > 0) == r->profile().bloom,
                      "the camera's post-processing (HDR, bloom per profile) runs");
                AGR_LOG_INFO("SmokeTest", "post-processing: profile {}, HDR {}, bloom levels {}", r->profile().name, r->stats().hdr, r->stats().bloomLevels);
            }
            check(m_shared->animation && m_shared->animation->animation().currentState(scene.findByName("Sprout")) == "Idle",
                  "the character plays its imported Idle clip");
            stopPlay();
            check(scene.findByName("Ball 1").isNull(), "stop removes what the game spawned");
            break;
        }
        case 193: {  // prefabs: a rock of the showcase becomes a prefab, placed a second time
            m_viewport.gameView = false;
            const ecs::Entity rock = scene.findByName("Rock");
            auto uri = rock.isNull() ? Result<std::string>(makeError(Error::Code::NotFound, "no rock")) : ctx.createPrefab(rock);
            check(static_cast<bool>(uri), "an entity becomes a prefab (assets://prefabs/...)");
            if (uri) {
                m_smokePrefab = uri.value();
                auto copy = ctx.instantiatePrefab(uri.value(), {0.0f, 0.0f, 6.0f});
                check(copy && prefab::isInstanceRoot(scene, copy.value()) && scene.registry().has<MeshRendererComponent>(copy.value()) &&
                          scene.registry().has<ColliderComponent>(copy.value()),
                      "the prefab is placed again with its components");
                // A light added to the first rock, then applied: the copy gets it too.
                scene.registry().emplace<PointLightComponent>(scene.findByName("Rock"));
                ctx.commit("Add Component");
            }
            break;
        }
        case 195: {
            const ecs::Entity rock = scene.findByName("Rock");
            check(!rock.isNull() && ctx.applyPrefab(rock), "an instance's changes are applied to its prefab");
            usize lit = 0;
            scene.registry().view<PrefabInstanceComponent, PointLightComponent>().each(
                [&](ecs::Entity, PrefabInstanceComponent& p, PointLightComponent&) { lit += p.prefab == m_smokePrefab; });
            check(lit == 2, "every instance of the prefab follows");
            ctx.selection().set(scene.uuidOf(scene.findByName("Rock")));  // inspector shows the prefab bar
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_prefab.png").string());
            break;
        }
        case 197: {
            for (int i = 0; i < 4; ++i) ctx.undo();  // apply, add component, add prefab, create prefab
            check(!prefab::isInstanceRoot(scene, scene.findByName("Rock")), "undo restores the scene before the prefab");
            check(m_engine->localization().setLanguage("en"), "the template has English texts");
            m_viewport.gameView = true;  // the HUD is laid out in the game view
            break;
        }
        case 198: {
            const auto hint = scene.findByName("Hint");
            check(!hint.isNull() && scene.registry().get<UITextComponent>(hint).text == "Space, click or tap: throw a ball",
                  "texts with a localization key follow the language");
            m_viewport.gameView = false;
            m_engine->localization().setLanguage("fr");
            m_viewport.showNavigation = true;
            break;
        }
        case 199: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_navigation.png").string()); break;
        case 201: {  // terrain: created with the project's layers, sculpted and painted, drawn, collides
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_navigation.png"), "navigation overlay screenshot written");
            m_viewport.showNavigation = false;
            const auto t = ctx.create(CreateKind::Terrain);
            scene.registry().get<TransformComponent>(t).position = {0.0f, 0.0f, -90.0f};
            auto& tc = scene.registry().get<TerrainComponent>(t);
            check(tc.layer1 == "assets://terrain/rock.png", "a new terrain uses the project's terrain textures");
            tc.size = 40.0f;
            tc.resolution = 81;
            terrain::ensureData(tc);
            terrain::BrushSettings b;
            b.radius = 7.0f;
            b.strength = 5.0f;
            terrain::applyBrush(tc, {-6.0f, -4.0f}, b);
            b.radius = 4.0f;
            terrain::applyBrush(tc, {8.0f, 6.0f}, b);
            b.brush = terrain::Brush::Paint;
            b.layer = 1;
            b.radius = 6.0f;
            b.strength = 1.0f;
            terrain::applyBrush(tc, {-6.0f, -4.0f}, b);
            b.layer = 3;
            b.radius = 9.0f;
            terrain::applyBrush(tc, {10.0f, -10.0f}, b);
            {
                const auto fire = ctx.create(CreateKind::Particles3D, t);  // a campfire on the left hill
                scene.registry().get<TransformComponent>(fire).position = {-6.0f, terrain::heightAt(tc, -6.0f, -4.0f), -4.0f};
                scene.registry().get<ParticleEmitter3DComponent>(fire).startSize = 2.0f;
                const auto lake = ctx.create(CreateKind::Water, t);  // a lake between the hills
                scene.registry().get<TransformComponent>(lake).position = {0.0f, 1.2f, 0.0f};
                scene.registry().get<WaterComponent>(lake).size = {38.0f, 38.0f};
            }
            scene.updateTransforms();
            ctx.commit("Sculpt Terrain");
            ctx.selection().set(scene.uuidOf(t));
            ctx.focusSelection();
            s_terrainId = scene.uuidOf(t);
            break;
        }
        case 203: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_terrain.png").string()); break;
        case 205: {
            check(!scene.findByUuid(s_terrainId).isNull() && m_shared->renderer() && m_shared->renderer()->stats().terrains > 0, "the terrain is drawn");
            check(m_shared->renderer() && m_shared->renderer()->stats().waterSurfaces > 0, "the water is drawn");
            check(m_shared->renderer() && m_shared->renderer()->stats().particlesVisible > 0, "3D particles are previewed in edit mode");
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_terrain.png"), "terrain screenshot written");
            // Custom shader: new file from the template, used by a material on a sphere by the lake.
            ShaderLibrary* shaders = m_shared->shaders();
            MaterialLibrary* materials = m_shared->materials();
            check(shaders && materials, "shader and material libraries");
            if (!shaders || !materials) break;
            check(static_cast<bool>(shaders->save("assets://fx/pulse.agrshader", defaultCustomShaderSource())), "new shader saved");
            MaterialData m;
            m.name = "Pulse";
            m.shader = "assets://fx/pulse.agrshader";
            m.shaderParams["tint"] = {0.3f, 0.8f, 1.0f, 1.0f};
            check(static_cast<bool>(materials->save("assets://fx/pulse.agrmat", m)), "material using the shader saved");
            const auto ball = ctx.create(CreateKind::Sphere);
            scene.registry().get<TransformComponent>(ball).position = {0.0f, 3.0f, -90.0f};
            scene.registry().get<TransformComponent>(ball).scale = {3.0f, 3.0f, 3.0f};
            scene.registry().get<MeshRendererComponent>(ball).material = "assets://fx/pulse.agrmat";
            ctx.commit("Shader Sphere");
            m_shared->openShaderRequest = "assets://fx/pulse.agrshader";  // as a click in the asset browser
            break;
        }
        case 207: {
            check(m_shared->showShaderEditor && m_shaderEditor.uri() == "assets://fx/pulse.agrshader", "the shader opens in the shader editor");
            check(m_shaderEditor.status().usable, "the template shader compiles");
            ImGui::SetWindowFocus("Shader");  // tab in front of the scene view
            // A typo: reported on its line, the material falls back to the standard shader.
            std::string broken = defaultCustomShaderSource();
            const usize at = broken.find("s.baseColor *= tint.rgb;");
            check(at != std::string::npos, "template has the tint line");
            if (at != std::string::npos) broken.replace(at, 24, "s.baseColor *= tnit.rgb;");
            m_shaderEditor.edit(*m_shared, broken, true);
            const auto& st = m_shaderEditor.status();
            const u32 expected = static_cast<u32>(std::count(broken.begin(), broken.begin() + static_cast<std::ptrdiff_t>(at), '\n')) + 1;
            check(!st.usable && !st.diagnostics.empty() && st.diagnostics[0].line == expected, "compile error reported on the typo's line");
            check(m_shared->shaderDirty, "unsaved shader changes are tracked");
            break;
        }
        case 209: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_shader_error.png").string()); break;
        case 211: {
            m_shaderEditor.revertChanges(*m_shared);
            check(!m_shared->shaderDirty && m_shaderEditor.status().usable, "revert restores the compiling shader");
            break;
        }
        case 212: {  // script editor: opened like a double click in the asset browser
            check(static_cast<bool>(m_engine->vfs().writeText("assets://scripts/smoke_coin.lua", smokeCoinScript())), "script written");
            m_shared->openScriptRequest = "assets://scripts/smoke_coin.lua";
            break;
        }
        case 213: {
            check(m_shared->showScriptEditor && m_scriptEditor.uri() == "assets://scripts/smoke_coin.lua", "the script opens in the script editor");
            check(!m_scriptEditor.error(), "the script has no syntax error");
            // Completion from the live API, the entity methods and the file's words.
            int start = 0;
            const std::string a = "local p = agr.phy";
            auto sug = ScriptEditorPanel::suggestions(*m_shared, a, static_cast<int>(a.size()), start);
            check(std::find(sug.begin(), sug.end(), "physics2d") != sug.end() && start == 14, "agr.phy completes to physics2d");
            const std::string b = "self.entity:setPo";
            sug = ScriptEditorPanel::suggestions(*m_shared, b, static_cast<int>(b.size()), start);
            check(!sug.empty() && sug[0] == "setPosition", "entity methods complete after ':'");
            const std::string c = "agr.physics2d.ove";
            sug = ScriptEditorPanel::suggestions(*m_shared, c, static_cast<int>(c.size()), start);
            check(std::find(sug.begin(), sug.end(), "overlapCircle") != sug.end(), "nested tables complete");
            const std::string al = "local phys = agr.physics2d\nphys.ove";
            sug = ScriptEditorPanel::suggestions(*m_shared, al, static_cast<int>(al.size()), start);
            check(std::find(sug.begin(), sug.end(), "overlapCircle") != sug.end(), "local aliases of agr tables complete");
            const std::string ent = "local hero = agr.find('Hero')\nhero.setPo";
            sug = ScriptEditorPanel::suggestions(*m_shared, ent, static_cast<int>(ent.size()), start);
            check(!sug.empty() && sug[0] == "setPosition", "locals holding an entity complete its methods");
            const std::string d = "-- agr.phy";
            check(ScriptEditorPanel::suggestions(*m_shared, d, static_cast<int>(d.size()), start).empty(), "no completion in comments");
            const auto tokens = ScriptEditorPanel::tokenize("local x = 1 -- c\nprint('s')");
            check(tokens.size() == 4, "keywords, numbers, comments and strings are colored");
            // A typo is reported on its line; fixing it clears the error.
            m_scriptEditor.edit(*m_shared, "local Coin = {}\nfunction Coin:onUpdate(dt)\n    self.x = = 1\nend\nreturn Coin\n");
            check(m_scriptEditor.error() && m_scriptEditor.error()->line == 3, "syntax error reported on its line");
            check(m_shared->scriptDirty, "unsaved script changes are tracked");
            m_scriptEditor.edit(*m_shared, smokeCoinScript() + "-- edited\n");
            check(!m_scriptEditor.error(), "fixed code checks clean");
            check(m_scriptEditor.save(*m_shared) && !m_shared->scriptDirty, "script saved");
            auto saved = m_engine->vfs().readText("assets://scripts/smoke_coin.lua");
            check(saved && saved.value().find("-- edited") != std::string::npos, "the file has the edit");
            // Find in every script, replace all in the open one.
            const auto& hits = m_scriptEditor.searchProject(*m_shared, "self.spin");
            check(std::any_of(hits.begin(), hits.end(), [](const auto& h) { return h.uri == "assets://scripts/smoke_coin.lua" && h.line == 3; }),
                  "find in files reports the file and line");
            check(m_scriptEditor.replaceAll(*m_shared, "spin", "turn") == 2 && m_shared->scriptDirty, "replace all in the script");
            m_scriptEditor.edit(*m_shared, smokeCoinScript());  // back to the saved text
            // Static checks: a typo is flagged; every script of the game templates is clean.
            m_scriptEditor.edit(*m_shared, "local M = {}\nfunction M:onUpdate(dt)\n    agr.lgo(slef)\nend\nreturn M\n");
            check(m_scriptEditor.warnings().size() == 2 && m_scriptEditor.warnings()[0].line == 3, "unknown names are flagged on their line");
            m_scriptEditor.edit(*m_shared, smokeCoinScript());
            if (auto* sp = m_engine->service<ScriptPlugin>()) {
                usize scripts = 0, warnings = 0;
                std::error_code lintEc;
                const fs::path templates = fs::path(m_options.resourcesDir) / "templates" / "assets";
                for (auto it = fs::recursive_directory_iterator(templates, lintEc); !lintEc && it != fs::recursive_directory_iterator(); it.increment(lintEc)) {
                    if (it->path().extension() != ".lua") continue;
                    std::ifstream in(it->path());
                    const std::string code((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    ++scripts;
                    for (const auto& w : sp->scripts()->lint(code, it->path().filename().string())) {
                        ++warnings;
                        AGR_LOG_WARN("SmokeTest", "{}:{}: {}", it->path().filename().string(), w.line, w.message);
                    }
                }
                check(scripts > 10 && warnings == 0, "the game templates' scripts have no lint warning");
            }
            // Outline and go to definition (in another script: it opens in a second tab).
            const auto defs = ScriptEditorPanel::definitions(smokeCoinScript());
            check(defs.size() == 1 && defs[0].name == "Coin:onUpdate" && defs[0].line == 2, "the outline lists the functions");
            check(static_cast<bool>(m_engine->vfs().writeText("assets://scripts/smoke_util.lua",
                                                               "local U = {}\n\nlocal helper = function() end\nfunction U.clamp01(x)\n  return x\nend\nreturn U\n")),
                  "second script written");
            check(m_scriptEditor.gotoDefinition(*m_shared, "onUpdate") && m_scriptEditor.pendingLine() == 2, "go to a definition in the file");
            check(m_scriptEditor.gotoDefinition(*m_shared, "clamp01") && m_shared->openScriptRequest == "assets://scripts/smoke_util.lua",
                  "go to a definition in another script");
            // Command palette: creation and selection commands; the history panel jumps between states.
            const auto commands = buildCommands();
            auto find = [&](const std::string& label) {
                return std::find_if(commands.begin(), commands.end(), [&](const Command& c) { return c.label == label; });
            };
            const usize states = ctx.undoStack().size();
            const auto cube = find("Créer : Cube");
            check(cube != commands.end(), "the palette offers the Create menu");
            if (cube != commands.end()) cube->run();
            check(ctx.undoStack().size() == states + 1, "a palette command runs (one undo entry)");
            check(find("Ouvrir le script : assets://scripts/smoke_coin.lua") != commands.end(), "the palette opens scripts");
            check(find("Afficher : Historique (annuler)") != commands.end(), "the palette toggles panels");
            const usize created = ctx.undoStack().position();
            check(ctx.jumpToHistory(created - 1) && ctx.undoStack().position() == created - 1, "history jump back");
            check(ctx.jumpToHistory(created) && ctx.undoStack().position() == created, "history jump forward");
            break;
        }
        case 214:
            ImGui::SetWindowFocus("Shader");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_shader.png").string());
            break;
        case 215:
            check(m_scriptEditor.uri() == "assets://scripts/smoke_util.lua" && m_scriptEditor.tabCount() == 2, "the other script opens in a new tab");
            check(m_scriptEditor.pendingLine() == 4 || m_scriptEditor.pendingLine() == 0, "at the definition's line");
            ImGui::SetWindowFocus("Script");
            break;
        case 217: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_script.png").string()); break;
        case 216: {  // visual logic: a new graph, nodes linked, saved, attached to a cube, run in play mode
            check(fs::exists(fs::path(m_options.smokeTestDir) / "editor_shader.png"), "shader editor screenshot written");
            check(static_cast<bool>(m_shaderPreview.texture(*m_shared)), "shader preview sphere rendered");
            const auto cube = ctx.create(CreateKind::Cube);
            ctx.rename(cube, "Logic Cube");
            ctx.scene().registry().get<TransformComponent>(cube).position = {0.0f, 3.0f, 0.0f};
            ctx.selection().set(ctx.scene().uuidOf(cube));
            ctx.commit("Logic Cube");
            check(static_cast<bool>(m_engine->vfs().writeText("assets://logic/smoke.agrlogic", LogicPanel::defaultGraph())), "new logic graph written");
            m_shared->openLogicRequest = "assets://logic/smoke.agrlogic";  // as a click in the asset browser
            break;
        }
        case 218: {
            // Visual shader editor: a new graph, nodes linked, compiled on the GPU, undo, saved as .agrshader.
            {
                const std::string graphUri = "assets://fx/smoke.agrshadergraph";
                check(static_cast<bool>(m_engine->vfs().writeText(graphUri, ShaderGraphPanel::newGraph(ShaderGraph::Target::Surface))), "new shader graph written");
                m_shaderGraph.open(*m_shared, graphUri);
                check(m_shared->showShaderGraph && m_shaderGraph.uri() == graphUri, "the graph opens in the visual shader editor");
                check(m_shaderGraph.result().ok(), "the starter shader graph compiles");
                const int time = m_shaderGraph.addNode(*m_shared, "Time", {40.0f, 300.0f});
                const int sine = m_shaderGraph.addNode(*m_shared, "Sin", {240.0f, 300.0f});
                m_shaderGraph.snapshot();
                check(static_cast<bool>(m_shaderGraph.graph().connect(time, "t", sine, "x")), "shader nodes linked");
                check(static_cast<bool>(m_shaderGraph.graph().connect(sine, "out", m_shaderGraph.graph().nodes[0].id, "emissive")), "into the emission");
                m_shaderGraph.changed(*m_shared);
                check(m_shaderGraph.result().ok() && m_shaderGraph.result().source.find("sin(") != std::string::npos, "the graph compiles to GLSL");
                check(m_shaderGraph.status().usable && m_shaderGraph.status().diagnostics.empty(), "the GPU compiles the generated shader");
                check(m_shaderGraph.undo(*m_shared) && !m_shaderGraph.graph().linkTo(m_shaderGraph.graph().nodes[0].id, "emissive"), "undo removes the shader link");
                check(m_shaderGraph.redo(*m_shared), "redo restores it");
                check(m_shaderGraph.save(*m_shared) && !m_shaderGraph.dirty(), "shader graph saved");
                check(m_engine->vfs().exists("assets://fx/smoke.agrshader"), "the .agrshader is generated next to the graph");
                m_shared->showShaderGraph = false;
            }
            check(m_shared->showLogic && m_logic.uri() == "assets://logic/smoke.agrlogic", "the graph opens in the visual logic editor");
            check(m_logic.result().ok(), "the starter graph compiles");
            const int update = m_logic.addNode("event.update", {40.0f, 220.0f});
            const int move = m_logic.addNode("act.move", {320.0f, 220.0f});
            m_logic.snapshot();
            m_logic.graph().node(move)->values["x"] = "2";
            check(static_cast<bool>(m_logic.graph().connect(update, "next", move, "in")), "nodes linked");
            check(!m_logic.graph().connect(update, "next", move, "x"), "an exec link into a number is refused");
            m_logic.changed();
            check(m_logic.result().ok() && m_logic.result().lua.find("translate") != std::string::npos, "the graph compiles to Lua");
            check(m_logic.undo() && m_logic.graph().linkFrom(update, "next") == nullptr, "undo removes the link");
            check(m_logic.redo() && m_logic.graph().linkFrom(update, "next") != nullptr, "redo restores it");
            check(m_logic.save(*m_shared) && !m_logic.dirty(), "graph saved");
            check(static_cast<bool>(m_logic.attachToSelection(*m_shared)), "graph attached to the selected cube");
            const auto c = ctx.scene().findByName("Logic Cube");
            check(!c.isNull() && ctx.scene().registry().get<ScriptComponent>(c).script == "assets://logic/smoke.agrlogic", "Script component points at the graph");
            break;
        }
        case 220: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_logic.png").string()); break;
        case 222: startPlay(); break;
        case 224: {  // the script debugger stops the running graph, shows its stack, then resumes
            auto* plugin = m_engine->service<ScriptPlugin>();
            check(plugin && plugin->scripts(), "scripts available for the debugger");
            if (plugin && plugin->scripts()) plugin->scripts()->requestPause();
            break;
        }
        case 226:
            check(m_debugBreaks >= 1, "the debugger paused the running script and resumed it");
            check(m_ctx->playState() == PlayState::Playing, "the game keeps playing after the debugger");
            break;
        case 228: {
            const auto c = ctx.scene().findByName("Logic Cube");
            check(!c.isNull() && ctx.scene().registry().get<TransformComponent>(c).position.x > 0.05f, "the graph moves the cube during play");
            stopPlay();
            const auto r = ctx.scene().findByName("Logic Cube");
            check(!r.isNull() && ctx.scene().registry().get<TransformComponent>(r).position.x == 0.0f, "stop restores the cube");
            break;
        }
        case 230: {  // integrated documentation (contextual help from the logic editor)
            check(m_docs.documentCount() >= 20, "the engine's guides ship with the editor");
            m_shared->openDocRequest = "LOGIC.md";
            break;
        }
        case 232: {
            check(m_shared->showDocs && m_docs.currentFile() == "LOGIC.md", "contextual help opens the right guide");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_docs.png").string());
            break;
        }
        case 234: {  // plugins and packages
            m_shared->showDocs = false;
            m_shared->showPackages = true;
            const auto entries = m_engine->plugins().entries();
            check(std::any_of(entries.begin(), entries.end(), [](const PluginManager::Entry& e) { return e.info.name == "Script" && e.loaded; }),
                  "plugin list available");
            break;
        }
        case 236: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_packages.png").string()); break;
        case 237: {  // the profiler sees the frame phases, the plugins and the renderer stages
            m_shared->showPackages = false;
            m_shared->showProfiler = true;
            check(m_profiler.hasScope("Mise à jour") && m_profiler.hasScope("Script") && m_profiler.hasScope("Render"), "profiler: phases and plugins");
            check(m_profiler.hasScope("Ombres") || m_profiler.hasScope("Renderer"), "profiler: renderer stages");
            break;
        }
        case 238: m_shared->showNetwork = true; break;  // drawn with no session: must not fail
        case 239: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_profiler.png").string()); break;
        case 240: {  // UI widgets created from the menu: toggle, text field, scroll view with items
            m_shared->showProfiler = false;
            m_shared->showNetwork = false;
            m_shared->showLogic = false;
            ImGui::SetWindowFocus("Scène");
            m_viewport.gameView = true;  // the game's interface is drawn in the game view
            const auto toggle = ctx.create(CreateKind::UIToggle);
            check(!toggle.isNull() && ctx.scene().registry().has<UIToggleComponent>(toggle), "toggle created");
            ctx.scene().registry().get<UIToggleComponent>(toggle).isOn = true;
            ctx.scene().registry().get<UIRectComponent>(toggle).position = {-300.0f, -200.0f};
            const auto field = ctx.create(CreateKind::UIInputField);
            check(!field.isNull() && ctx.scene().registry().has<UIInputFieldComponent>(field), "text field created");
            ctx.scene().registry().get<UIInputFieldComponent>(field).text = "Bonjour";
            ctx.scene().registry().get<UIRectComponent>(field).position = {-300.0f, -100.0f};
            const auto view = ctx.create(CreateKind::UIScrollView);
            check(!view.isNull() && ctx.scene().registry().has<UIScrollViewComponent>(view), "scroll view created");
            ctx.scene().registry().get<UIRectComponent>(view).position = {200.0f, 0.0f};
            for (int i = 0; i < 8; ++i) {
                ctx.selection().set(ctx.scene().uuidOf(view));
                const auto b = ctx.create(CreateKind::UIButton, view);
                ctx.scene().registry().get<UIRectComponent>(b).size = {300.0f, 80.0f};
            }
            ctx.scene().registry().get<UIScrollViewComponent>(view).scroll = {0.0f, 120.0f};
            ctx.commit("UI widgets");
            break;
        }
        case 242: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_ui_widgets.png").string()); break;
        case 243: m_viewport.gameView = false; break;
        case 244: {  // collision layers named in the panel, chosen in the inspector; joints and characters addable
            m_shared->physicsLayers.names[1] = "Joueur";
            m_shared->physicsLayers.names[2] = "Ennemis";
            check(static_cast<bool>(m_shared->physicsLayers.save(m_engine->vfs())), "physics layers saved");
            check(m_engine->vfs().exists(PhysicsLayers::kUri), "physics_layers.json written");
            const auto cube = ctx.create(CreateKind::Cube);
            if (!ctx.scene().registry().has<ColliderComponent>(cube)) check(ctx.addComponent(cube, "Collider"), "collider added");
            ctx.scene().registry().get<ColliderComponent>(cube).layer = 2;
            ctx.scene().registry().get<ColliderComponent>(cube).collidesWith = 0b011u;
            check(ctx.addComponent(cube, "RigidBody"), "rigid body added");
            check(ctx.addComponent(cube, "Joint3D"), "Joint3D added from the component list");
            const auto hero = ctx.create(CreateKind::Empty);
            check(ctx.addComponent(hero, "CharacterController3D"), "CharacterController3D added");
            ctx.selection().set(ctx.scene().uuidOf(cube));
            m_shared->showPhysicsLayers = true;
            ctx.commit("Physics layers");
            break;
        }
        case 247: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_physics.png").string()); break;
        case 248: {
            PhysicsLayers reread;
            check(static_cast<bool>(reread.load(m_engine->vfs())) && reread.find("Ennemis") == 2u, "layer names read back");
            m_shared->showPhysicsLayers = false;
            break;
        }
        case 250: {  // particle effects panel: the fire preset on a 3D emitter, curves loaded, previewed
            const auto fx = ctx.create(CreateKind::Particles3D);
            auto* em = ctx.scene().registry().tryGet<ParticleEmitter3DComponent>(fx);
            check(em != nullptr, "3D emitter created");
            if (em) {
                applyParticlePreset(ParticlePreset::Fire, *em);
                ctx.scene().registry().get<TransformComponent>(fx).position = {0.0f, 0.5f, 0.0f};
            }
            ctx.selection().set(ctx.scene().uuidOf(fx));
            ctx.commit("Fire");
            m_shared->showParticles = true;
            break;
        }
        case 256: {
            auto* lib = m_engine->service<ParticleCurvesLibrary>();
            check(lib && lib->get("assets://particles/fire.agrparticle") != nullptr, "the fire preset's curves load");
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_particles.png").string());
            break;
        }
        case 258: m_shared->showParticles = false; break;
        case 259: {  // sprite sheet editor: a picture of 3 sprites, sliced automatically, a clip, saved
            Image img;
            img.width = 48;
            img.height = 16;
            img.pixels.assign(static_cast<usize>(img.width) * img.height * 4, 0);
            for (u32 k = 0; k < 3; ++k)
                for (u32 y = 2; y < 14; ++y)
                    for (u32 x = k * 16 + 2; x < k * 16 + 14; ++x) {
                        u8* p = &img.pixels[(static_cast<usize>(y) * img.width + x) * 4];
                        p[0] = static_cast<u8>(80 * k + 60), p[1] = 200, p[2] = 120, p[3] = 255;
                    }
            auto png = encodePng(img.width, img.height, img.pixels);
            check(png && m_engine->vfs().writeBytes("assets://smoke_strip.png", png.value().data(), png.value().size()), "strip image written");
            SpriteSheet sheet;
            sheet.texture = "assets://smoke_strip.png";
            sheet.textureWidth = 48;
            sheet.textureHeight = 16;
            check(static_cast<bool>(m_engine->vfs().writeText("assets://smoke_strip.agrsheet", sheet.toJson())), "empty sheet written");
            m_shared->openSheetRequest = "assets://smoke_strip.agrsheet";
            break;
        }
        case 261: {
            check(m_sheetEditor.uri() == "assets://smoke_strip.agrsheet" && m_shared->showSheetEditor, "sheet editor opened");
            check(m_sheetEditor.autoSlice(*m_shared, 8, 2, 0) && m_sheetEditor.sheet().frames.size() == 3, "3 sprites found by automatic slicing");
            check(m_sheetEditor.save(*m_shared), "sheet saved");
            auto* lib = m_shared->sheets();
            const SpriteSheet* reread = lib ? lib->get("assets://smoke_strip.agrsheet") : nullptr;
            check(reread && reread->frames.size() == 3 && reread->frames[1].x == 18, "saved frames read back");
            break;
        }
        case 262: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_sheet.png").string()); break;
        case 263: m_shared->showSheetEditor = false; break;
        case 264: {  // scene tabs: a second scene in its own tab, then a real click on the first tab
            m_smokeTabs = ctx.tabCount();
            m_shared->showScriptDebugger = false;  // floating windows would cover the tab bar
            m_shared->showScriptEditor = false;
            ctx.newSceneInNewTab(SceneTemplate::Empty3D);
            check(ctx.tabCount() == m_smokeTabs + 1 && ctx.activeTab() == m_smokeTabs && ctx.scenePath().empty(), "new scene opened in a new tab");
            break;
        }
        case 267: {  // ImGui takes the mouse position from motion events
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            const float toolbarH = ImGui::GetFrameHeight() + 14.0f, tabsH = ImGui::GetFrameHeight() + 6.0f;
            pushMouse(SDL_EVENT_MOUSE_MOTION, {vp->WorkPos.x + 60.0f, vp->WorkPos.y + toolbarH + tabsH * 0.5f});
            break;
        }
        case 268: {
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            const float toolbarH = ImGui::GetFrameHeight() + 14.0f, tabsH = ImGui::GetFrameHeight() + 6.0f;
            pushMouse(SDL_EVENT_MOUSE_BUTTON_DOWN, {vp->WorkPos.x + 60.0f, vp->WorkPos.y + toolbarH + tabsH * 0.5f});
            break;
        }
        case 269: {
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            const float toolbarH = ImGui::GetFrameHeight() + 14.0f, tabsH = ImGui::GetFrameHeight() + 6.0f;
            pushMouse(SDL_EVENT_MOUSE_BUTTON_UP, {vp->WorkPos.x + 60.0f, vp->WorkPos.y + toolbarH + tabsH * 0.5f});
            break;
        }
        case 273:
            check(ctx.activeTab() == 0, "clicking the first scene tab shows its scene");
            check(!ctx.scene().findByUuid(cubeId).isNull() || ctx.tabCount() > 1, "the first tab's scene is live again");
            break;
        case 274: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_tabs.png").string()); break;
        case 276: {
            check(ctx.closeTab(ctx.tabCount() - 1).ok() && ctx.tabCount() == m_smokeTabs, "the new tab closes, the others stay");
            check(ctx.autosavePathFor("scenes/a.agrscene").string().find(".agr") != std::string::npos, "autosave folder inside the project");
            break;
        }
        case 277: {  // project settings: invalid values refused, valid ones written to project.agrproject
            ProjectSettings edited = ctx.project().settings();
            edited.startupScene = "scenes/does_not_exist.agrscene";
            check(!ProjectSettingsPanel::applyTo(*m_shared, edited, 60.0f).ok(), "project settings: a missing startup scene is refused");
            edited = ctx.project().settings();
            edited.exportSettings.version = "2.3.4";
            edited.exportSettings.orientation = ScreenOrientation::Portrait;
            check(ProjectSettingsPanel::applyTo(*m_shared, edited, 120.0f).ok(), "project settings applied");
            auto reread = Project::open(ctx.project().root());
            check(reread && reread.value().settings().exportSettings.version == "2.3.4" &&
                      reread.value().settings().exportSettings.orientation == ScreenOrientation::Portrait,
                  "project settings saved to project.agrproject");
            check(ctx.autosaveInterval() == 120.0, "autosave interval from the editor settings");
            m_projectSettings.open = true;
            break;
        }
        case 279: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_project_settings.png").string()); break;
        case 281: {  // Signals section of the inspector: a connection made in the editor, listed
            m_projectSettings.open = false;
            const ecs::Entity a = ctx.create(CreateKind::Empty);
            ctx.rename(a, "Emitter");
            ctx.addComponent(a, "Script");
            auto& sc = ctx.scene().registry().get<ScriptComponent>(a);
            sc.script = "assets://scripts/ball_launcher.lua";
            sc.connections = formatSignalConnections({{"fired", ctx.scene().uuidOf(a), "onStart"}});
            ctx.commit("Connect Signal");
            ctx.selection().set(ctx.scene().uuidOf(a));
            check(parseSignalConnections(sc.connections).size() == 1, "signal connection stored on the script component");
            break;
        }
        case 282: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_signals.png").string()); break;
        case 283: {  // mobile budget panel: the smoke scene's report with the renderer's numbers
            m_shared->showMobileBudget = true;
            m_mobileBudget.refresh(*m_shared);
            const auto& rep = m_mobileBudget.report();
            check(rep && rep->score >= 0 && rep->score <= 100 && !rep->metrics.empty(), "mobile budget report");
            break;
        }
        case 285: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_mobile_budget.png").string()); break;
        case 286: {  // CSG block-out (a block cut by a cylinder) and a path, seen in the scene view
            m_shared->showMobileBudget = false;
            ctx.newSceneInNewTab(SceneTemplate::Empty3D);
            const ecs::Entity block = ctx.create(CreateKind::CsgBox);
            const ecs::Entity hole = ctx.create(CreateKind::CsgBox, block);
            ctx.scene().registry().get<TransformComponent>(hole).position = {1.0f, 0.0f, 0.0f};
            ctx.scene().registry().get<MeshRendererComponent>(block).color = {0.95f, 0.55f, 0.2f, 1.0f};  // stands out on the grey ground
            const ecs::Entity path = ctx.create(CreateKind::Path);
            ctx.scene().registry().get<TransformComponent>(path).position = {0.0f, 1.5f, 3.0f};
            ctx.scene().updateTransforms();
            check(ctx.scene().registry().get<CsgShapeComponent>(hole).operation == CsgShapeComponent::Operation::Subtract,
                  "a CSG shape created under another one subtracts");
            ctx.selection().set(ctx.scene().uuidOf(block));
            ctx.focusSelection();
            break;
        }
        case 288:
            check(ctx.scene().registry().has<DynamicMeshComponent>(ctx.scene().findByName("CSG")), "the CSG root has its mesh in the editor");
            ctx.camera().pitch = math::radians(-35.0f);
            ctx.camera().yaw = math::radians(-140.0f);  // the lit side
            ctx.focusSelection();  // framed on the built mesh
            break;
        case 290: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_csg_path.png").string()); break;
        case 291: {  // GridMap: an L of walls and a floor, painted with the brush functions
            const ecs::Entity grid = ctx.create(CreateKind::GridMap);
            ctx.scene().registry().get<TransformComponent>(grid).position = {-6.0f, 0.0f, 2.0f};
            ctx.scene().updateTransforms();
            for (i32 x = 0; x < 4; ++x) gridMapPlace(ctx.scene(), grid, {x, 0, 0}, 0);
            for (i32 z = 1; z < 3; ++z) gridMapPlace(ctx.scene(), grid, {0, 0, z}, 0);
            gridMapPlace(ctx.scene(), grid, {2, 0, 2}, 1);
            ctx.commit("Paint GridMap");
            check(ctx.scene().children(grid).size() == 7, "GridMap pieces placed as child entities");
            m_shared->gridPaint = true;  // the brush shows in the view
            ctx.camera().yaw = math::radians(-150.0f);
            ctx.focusSelection();
            ctx.camera().distance *= 2.2f;
            break;
        }
        case 293: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_gridmap.png").string()); break;
        case 295: m_shared->gridPaint = false; (void)ctx.closeTab(ctx.activeTab()); break;
        case 297: {  // procedural terrain (mountains, eroded and painted) with the generator panel open
            ctx.newSceneInNewTab(SceneTemplate::Empty3D);
            const ecs::Entity te = ctx.create(CreateKind::Terrain);
            auto& t = ctx.scene().registry().get<TerrainComponent>(te);
            t.size = 96.0f;
            t.resolution = 129;
            const procgen::TerrainGenReport rep = procgen::generateTerrain(t, procgen::terrainPresetSettings(procgen::TerrainPreset::Mountains, 21));
            ctx.commit("Generate Terrain");
            check(rep.maxHeight - rep.minHeight > 10.0f, "procedural terrain has real relief");
            ctx.selection().set(ctx.scene().uuidOf(te));
            m_shared->showProcGen = true;
            ctx.camera().pitch = math::radians(-28.0f);
            ctx.camera().yaw = math::radians(-135.0f);
            ctx.focusSelection();
            break;
        }
        case 300: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_procgen_terrain.png").string()); break;
        case 301: {  // Poisson scattering on the slopes the rule allows
            const ecs::Entity te = ctx.scene().findByName("Terrain");
            ScatterOnTerrain o;
            o.asset = "sphere";
            o.poisson.minDistance = 4.0f;
            o.maxSlopeDegrees = 22.0f;
            o.minScale = 0.8f, o.maxScale = 1.6f;
            u32 placed = 0;
            scatterOnTerrain(ctx.scene(), te, o, &placed);
            ctx.commit("Scatter");
            check(placed > 5, "scatter placed props on the terrain");
            break;
        }
        case 304: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_procgen_scatter.png").string()); break;
        case 305: {  // dungeon built as a GridMap, seen from above
            (void)ctx.closeTab(ctx.activeTab());
            ctx.newSceneInNewTab(SceneTemplate::Empty3D);
            if (const ecs::Entity c = ctx.scene().findByName("Cube"); !c.isNull()) ctx.scene().destroyEntity(c);
            const ecs::Entity grid = ctx.create(CreateKind::GridMap);
            ctx.scene().registry().get<GridMapComponent>(grid).palette = "cube, cube, sphere";
            procgen::DungeonSettings ds;
            ds.width = 34, ds.height = 34, ds.seed = 12;
            const procgen::Dungeon d = procgen::generateDungeon(ds);
            DungeonBuild3D b;
            b.floorItem = 0, b.wallItem = 1, b.doorItem = -1, b.wallLevels = 1;
            const DungeonBuildReport r = buildDungeonOnGridMap(ctx.scene(), grid, d, b);
            ctx.commit("Generate Dungeon");
            check(procgen::dungeonConnected(d) && r.pieces > 200, "dungeon generated, connected and built");
            ctx.selection().set(ctx.scene().uuidOf(grid));
            ctx.camera().pitch = math::radians(-62.0f);
            ctx.camera().yaw = math::radians(-180.0f);
            ctx.focusSelection();
            ctx.camera().distance = 46.0f;  // the whole dungeon, not the grid's origin cell
            break;
        }
        case 309: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_procgen_dungeon.png").string()); break;
        case 310: {  // control rig on a character skeleton, configured from the bone names
            m_shared->showProcGen = false;
            (void)ctx.closeTab(ctx.activeTab());
            ctx.newSceneInNewTab(SceneTemplate::Empty3D);
            Scene& sc = ctx.scene();
            if (const ecs::Entity c = sc.findByName("Cube"); !c.isNull()) sc.destroyEntity(c);
            const ecs::Entity hero = sc.createEntity("Hero");
            const ecs::Entity hips = sc.createEntity("mixamorig:Hips", hero);
            sc.registry().get<TransformComponent>(hips).position = {0, 1.0f, 0};
            sc.createEntity("mixamorig:Spine", hips);
            for (float side : {0.1f, -0.1f}) {
                const ecs::Entity th = sc.createEntity(side > 0 ? "mixamorig:LeftUpLeg" : "mixamorig:RightUpLeg", hips);
                sc.registry().get<TransformComponent>(th).position = {side, 0, 0};
                const ecs::Entity kn = sc.createEntity(side > 0 ? "mixamorig:LeftLeg" : "mixamorig:RightLeg", th);
                sc.registry().get<TransformComponent>(kn).position = {0, -0.45f, 0.03f};
                const ecs::Entity an = sc.createEntity(side > 0 ? "mixamorig:LeftFoot" : "mixamorig:RightFoot", kn);
                sc.registry().get<TransformComponent>(an).position = {0, -0.45f, -0.03f};
                for (ecs::Entity bone : {th, kn, an}) {  // joint markers (children: the bones keep scale 1)
                    const ecs::Entity j = sc.createEntity("Joint", bone);
                    sc.registry().emplace<MeshRendererComponent>(j).mesh = PrimitiveMesh::Sphere;
                    sc.registry().get<TransformComponent>(j).scale = math::Vec3(0.12f);
                }
            }
            ControlRig3DComponent rig;
            check(autoConfigureControlRig(sc, hero, rig), "control rig found the legs by their names");
            sc.registry().emplace<ControlRig3DComponent>(hero) = rig;
            sc.updateTransforms();
            ctx.commit("Add Control Rig");
            ctx.selection().set(sc.uuidOf(hero));
            m_shared->showControlRig = true;
            ctx.camera().yaw = math::radians(-120.0f);
            ctx.camera().pitch = math::radians(-12.0f);
            ctx.focusSelection();
            ctx.camera().distance = 3.0f;
            // The legs (not the root at the feet), shifted so the character stands left of the panel.
            ctx.camera().target = math::Vec3{0.0f, 0.55f, 0.0f} + ctx.camera().right() * 0.75f;
            break;
        }
        case 313: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_control_rig.png").string()); break;
        case 315: m_shared->showControlRig = false; (void)ctx.closeTab(ctx.activeTab()); break;
        case 316: {  // MCP server: an AI client's calls, through the protocol, in the real editor
            m_mcp.port = 0;  // any free port
            check(static_cast<bool>(m_mcp.start()), "the MCP server starts");
            m_shared->showMcp = true;
            const mcp::Json meta = {{"io.modelcontextprotocol/protocolVersion", mcp::kModernVersion}};
            auto send = [&](mcp::Json params, std::function<void(mcp::Response)> done) {
                params["_meta"] = meta;
                m_mcp.server().handle(mcp::Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", params}}.dump(), nullptr, std::move(done));
            };
            bool created = false;
            send({{"name", "create_entity"}, {"arguments", {{"kind", "Sphere"}, {"name", "IA Sphere"}, {"position", {0, 1, 0}}}}}, [&](mcp::Response r) {
                created = r.body && mcp::Json::parse(*r.body)["result"].value("isError", true) == false;
            });
            check(created && !ctx.scene().findByName("IA Sphere").isNull(), "an MCP client creates an entity");
            m_smokeMcpPng.clear();
            send({{"name", "screenshot"}, {"arguments", {{"maxSize", 640}, {"waitFrames", 2}}}}, [this](mcp::Response r) {
                if (!r.body) return;
                const mcp::Json res = mcp::Json::parse(*r.body)["result"];
                for (const auto& c : res.value("content", mcp::Json::array()))
                    if (c.value("type", "") == "image") m_smokeMcpPng = c.value("data", "");
            });
            break;
        }
        case 317: {  // remote access: a stand-in for cloudflared that fails like an offline machine
#ifndef _WIN32
            const fs::path fake = fs::path(m_options.smokeTestDir) / "fake_cloudflared_fail.sh";
            writeText(fake, "#!/bin/sh\necho 'INF Requesting new quick Tunnel on trycloudflare.com...'\n"
                            "echo 'failed to request quick Tunnel: Post \"https://api.trycloudflare.com/tunnel\": no such host'\nexit 1\n");
            fs::permissions(fake, fs::perms::owner_all);
            m_mcp.tunnelCommand = fake.string();
            check(static_cast<bool>(m_mcp.startTunnel()), "the tunnel program starts");
#endif
            break;
        }
        case 320:
            check(m_smokeMcpPng.size() > 1000, "the MCP screenshot of the scene view arrives after its frames");
            check(m_mcp.server().callCount() >= 2 && !m_mcp.server().journal().empty(), "the MCP journal lists the calls");
#ifndef _WIN32
            check(!m_mcp.tunnelRunning() && m_mcp.publicEndpoint().empty(), "a failed tunnel is reported, no address given");
            {  // then one that works: the banner cloudflared prints, then it keeps running
                const fs::path fake = fs::path(m_options.smokeTestDir) / "fake_cloudflared.sh";
                writeText(fake, "#!/bin/sh\necho 'INF Thank you for trying Cloudflare Tunnel (https://www.cloudflare.com/website-terms/)'\n"
                                "echo 'INF POST https://api.trycloudflare.com/tunnel'\n"
                                "echo 'INF |  https://agr-smoke-test.trycloudflare.com                                  |'\nexec sleep 60\n");
                fs::permissions(fake, fs::perms::owner_all);
                m_mcp.tunnelCommand = fake.string();
                check(static_cast<bool>(m_mcp.startTunnel()), "the tunnel starts");
                m_mcp.showRemoteTab = true;
            }
#endif
            break;
        case 326:
#ifndef _WIN32
            check(m_mcp.publicEndpoint() == "https://agr-smoke-test.trycloudflare.com/mcp/" + m_mcp.token && m_mcp.token.size() >= 32,
                  "remote access gives the tunnel address with the token");
            check(m_mcp.running() && m_mcp.requireToken, "remote access requires the token");
#endif
            captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_mcp.png").string());
            break;
        case 328:
            m_mcp.stopTunnel();
            check(!m_mcp.tunnelRunning(), "remote access closes");
            m_mcp.stop();
            check(!m_mcp.running(), "the MCP server stops");
            m_mcp.requireToken = false;
            m_shared->showMcp = false;
            break;
        case 330: {  // game progression: items, quests and a dialogue loaded and driven like a script would
            auto* sp = m_engine->service<ScriptPlugin>();
            check(sp && sp->scripts(), "the script engine is there");
            if (!sp || !sp->scripts()) break;
            GameplayState& g = sp->scripts()->gameplay();
            check(static_cast<bool>(g.loadItems(R"json({"format": "agr.items", "version": 1, "items": [
                {"id": "potion", "name": "Potion de soin", "type": "consommable", "maxStack": 10, "weight": 0.3, "value": 12},
                {"id": "sword", "name": "Épée de fer", "type": "arme", "slot": "weapon", "weight": 3.5, "value": 80},
                {"id": "pelt", "name": "Peau de loup", "type": "ressource", "maxStack": 20, "weight": 0.8, "value": 6}]})json")), "items load");
            check(static_cast<bool>(g.loadQuests(R"json({"format": "agr.quests", "version": 1, "quests": [
                {"id": "wolves", "title": "Les loups de la lisière", "rewards": "gold += 50",
                 "objectives": [{"id": "kill", "text": "Chasser 3 loups", "kind": "counter", "target": 3},
                                {"id": "pelt", "text": "Garder une peau", "optional": true}]},
                {"id": "smith", "title": "Le forgeron", "prerequisites": "gold >= 100",
                 "objectives": [{"id": "talk", "text": "Parler au forgeron"}]}]})json")), "quests load");
            check(static_cast<bool>(g.loadDialogue("forgeron", R"json({"format": "agr.dialogue", "version": 1, "start": "hi", "nodes": [
                {"id": "hi", "type": "choice", "speaker": "Forgeron", "text": "Une lame pour la forêt ? Trente pièces, pas une de moins.", "choices": [
                    {"text": "Acheter l'épée (30 pièces)", "condition": "gold >= 30", "effects": "gold -= 30", "next": "bye"},
                    {"text": "Montrer la peau de loup", "condition": "has_pelt", "next": "bye"},
                    {"text": "Partir", "next": "bye"}]},
                {"id": "bye", "type": "end"}]})json")), "dialogue loads");
            g.vars().setNumber("gold", 45);
            g.vars().setBool("met_smith", true);
            g.inventory().add("potion", 3);
            g.inventory().add("pelt", 2);
            g.inventory().add("sword");
            check(static_cast<bool>(g.inventory().equip(2)), "the sword is equipped");
            check(static_cast<bool>(g.quests().start("wolves")), "a quest starts");
            check(static_cast<bool>(g.quests().progress("wolves", "kill", 2)), "an objective progresses");
            check(g.quests().objectiveProgress("wolves", "kill") == 2, "progress is kept");
            check(static_cast<bool>(g.startDialogue("forgeron")), "the dialogue starts");
            check(g.dialogue() && g.dialogue()->options().size() == 3 && !g.dialogue()->options()[1].enabled, "choices show their conditions");
            m_shared->showGameplay = true;
            m_gameplay.selectTab = 2;
            break;
        }
        case 333: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_gameplay_quests.png").string()); break;
        case 334: m_gameplay.selectTab = 3; break;
        case 337: captureNextFrame((fs::path(m_options.smokeTestDir) / "editor_gameplay_dialogue.png").string()); break;
        case 338: {
            auto* sp = m_engine->service<ScriptPlugin>();
            GameplayState& g = sp->scripts()->gameplay();
            (void)g.dialogue()->choose(0);
            check(g.vars().getNumber("gold") == 15.0, "choosing applies the choice's effects");
            (void)g.quests().progress("wolves", "kill", 1);
            check(g.quests().state("wolves") == QuestState::Completed && g.vars().getNumber("gold") == 65.0, "the quest completes and rewards");
            g.reset();
            check(g.inventory().count("potion") == 0 && g.items().size() == 3, "a new game keeps the data");
            m_shared->showGameplay = false;
            break;
        }
        case 340: {
            const rhi::Device* device = m_shared->device();
            check(device && device->validationErrorCount() == 0, "no graphics API validation error");
            m_exitCode = m_failures.empty() ? 0 : 1;
            AGR_LOG_INFO("SmokeTest", "{} ({} failure(s))", m_failures.empty() ? "SMOKE TEST PASSED" : "SMOKE TEST FAILED", m_failures.size());
            m_engine->requestQuit();
            break;
        }
        default: break;
    }
}

} // namespace agr::editor
