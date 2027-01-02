#include "agr/core/StreamText.hpp"
#include "agr/render/Skin2D.hpp"
#include "agr/editor/EditorContext.hpp"
#include "agr/scene/Prefab.hpp"
#include "agr/scene/Terrain.hpp"

#include <cctype>

#include "agr/animation/AnimationSystem.hpp"
#include "agr/audio/AudioComponents.hpp"
#include "agr/ui/UIComponents.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "agr/core/Log.hpp"
#include "agr/editor/Picking.hpp"
#include "agr/editor/SceneTemplates.hpp"
#include "agr/render/ModelLibrary.hpp"
#include "agr/render/SpriteSheet.hpp"
#include "agr/scene/SceneSerializer.hpp"
#include "agr/twod/Particles2D.hpp"
#include "agr/twod/SpriteAnimator.hpp"
#include "agr/twod/TilemapEditing.hpp"
#include "agr/twod/Paths.hpp"
#include "agr/render/Shapes2D.hpp"
#include "agr/twod/Csg.hpp"
#include "agr/twod/GridMap.hpp"

namespace agr::editor {

using math::Vec3;

const char* createKindName(CreateKind kind) {
    switch (kind) {
        case CreateKind::Empty: return "Empty";
        case CreateKind::Cube: return "Cube";
        case CreateKind::Sphere: return "Sphere";
        case CreateKind::Plane: return "Plane";
        case CreateKind::Quad: return "Quad";
        case CreateKind::Sprite: return "Sprite";
        case CreateKind::Camera: return "Camera";
        case CreateKind::DirectionalLight: return "Directional Light";
        case CreateKind::Environment: return "Environment";
        case CreateKind::Tilemap: return "Tilemap";
        case CreateKind::Particles2D: return "Particles 2D";
        case CreateKind::Light2D: return "Light 2D";
        case CreateKind::ParallaxLayer: return "Parallax Layer";
        case CreateKind::PointLight: return "Point Light";
        case CreateKind::SpotLight: return "Spot Light";
        case CreateKind::Decal: return "Decal";
        case CreateKind::ReflectionProbe: return "Reflection Probe";
        case CreateKind::UICanvas: return "Canvas";
        case CreateKind::UIPanel: return "Panel";
        case CreateKind::UIText: return "Text";
        case CreateKind::UIButton: return "Button";
        case CreateKind::UISlider: return "Slider";
        case CreateKind::UIColumn: return "Column";
        case CreateKind::AudioSource: return "Audio Source";
        case CreateKind::AudioZone: return "Audio Zone";
        case CreateKind::Terrain: return "Terrain";
        case CreateKind::Water: return "Water";
        case CreateKind::Particles3D: return "Particles 3D";
        case CreateKind::UIToggle: return "Toggle";
        case CreateKind::UIInputField: return "Input Field";
        case CreateKind::UIScrollView: return "Scroll View";
        case CreateKind::Skeleton2D: return "Skeleton 2D";
        case CreateKind::UIProgressBar: return "Progress Bar";
        case CreateKind::UIDropdown: return "Dropdown";
        case CreateKind::UITabs: return "Tabs";
        case CreateKind::UIItemList: return "Item List";
        case CreateKind::UIDialog: return "Dialog";
        case CreateKind::UIColorPicker: return "Color Picker";
        case CreateKind::Vehicle: return "Vehicle";
        case CreateKind::Cloth: return "Cloth";
        case CreateKind::SoftBall: return "Soft Ball";
        case CreateKind::Path: return "Path";
        case CreateKind::CsgBox: return "CSG";
        case CreateKind::Line2D: return "Line 2D";
        case CreateKind::Polygon2D: return "Polygon 2D";
        case CreateKind::GridMap: return "GridMap";
    }
    return "Entity";
}

EditorContext::EditorContext(Engine& engine) : m_engine(engine) {
    registerRenderComponents();
    registerSpriteAnimatorComponent();
    registerAudioComponents();
    registerUIComponents();
    registerAnimationComponents();
    m_engine.setTimeScale(0.0);  // edit mode: gameplay systems are frozen
    m_undo.reset(scene(), {});
    setAssetWriter({});
}

// ------------------------------------------------------------------ project
Status EditorContext::openProject(Project project) {
    std::error_code ec;
    std::filesystem::create_directories(project.assetsDirectory(), ec);
    auto& vfs = m_engine.vfs();
    // In the editor, assets are writable (import, rename); games mount them read-only.
    vfs.mount("assets", std::make_unique<NativeFileProvider>(project.assetsDirectory().string(), false));
    vfs.mount("project", std::make_unique<NativeFileProvider>(project.root().string(), false));
    m_project = std::move(project);
    m_tabs.assign(1, Tab{});  // another project: its own tabs
    m_activeTab = 0;
    m_engine.prefabs().clear();  // another project's prefabs share URIs
    m_engine.reloadGameSettings();  // input actions and texts of this project
    m_camera = EditorCamera{};
    m_camera.mode2D = m_project->settings().mode == ProjectMode::Mode2D;
    if (Status s = loadScene(m_project->settings().startupScene); !s) {
        AGR_LOG_WARN("Editor", "startup scene not loaded ({}); starting from a template", s.error().message);
        newScene(defaultTemplateFor(m_project->settings().mode));
    }
    AGR_LOG_INFO("Editor", "project '{}' opened ({})", m_project->settings().name, m_project->root().string());
    return {};
}

// ------------------------------------------------------------------- scenes
Status EditorContext::loadScene(const std::string& path) {
    if (m_playState != PlayState::Edit) stop();
    m_prefabUri.clear();  // another scene: prefab editing ends (its saved state stays on disk)
    m_prefabReturnScene.clear();
    if (Status s = m_engine.loadScene("project://" + path); !s) return s;
    m_scenePath = path;
    m_selection.clear();
    scene().updateTransforms();
    m_undo.reset(scene(), {});
    activeTabState().untitledId = 0;
    return {};
}

Status EditorContext::openPrefab(const std::string& uri) {
    if (m_playState != PlayState::Edit) stop();
    if (editingPrefab()) {
        if (uri == m_prefabUri) return {};
        if (Status s = closePrefab(); !s) return s;
    }
    if (!resolvePrefab(uri)) return makeError(Error::Code::NotFound, "prefab '" + uri + "' is missing or invalid");
    std::string snapshot = SceneSerializer::toString(scene());
    auto s = std::make_unique<Scene>(std::filesystem::path(uri).stem().string());
    auto root = prefab::instantiate(*s, uri);
    if (!root) return root.error();
    m_prefabReturnScene = std::move(snapshot);
    m_prefabReturnPath = m_scenePath;
    m_prefabReturnDirty = dirty();
    m_engine.setScene(std::move(s));
    m_prefabUri = uri;
    m_selection.set(scene().uuidOf(root.value()));
    scene().updateTransforms();
    m_undo.reset(scene(), {});
    AGR_LOG_INFO("Editor", "editing prefab {}", uri);
    return {};
}

Status EditorContext::closePrefab() {
    if (!editingPrefab()) return {};
    if (m_playState != PlayState::Edit) stop();
    auto s = std::make_unique<Scene>("Untitled");
    if (Status st = SceneSerializer::fromString(*s, m_prefabReturnScene); !st) return st;  // instances expand from the saved prefab
    m_engine.setScene(std::move(s));
    m_scenePath = m_prefabReturnPath;
    m_prefabUri.clear();
    m_prefabReturnScene.clear();
    m_selection.clear();
    scene().updateTransforms();
    m_undo.reset(scene(), {});
    if (m_prefabReturnDirty) m_undo.markUnsaved();  // still to be saved
    return {};
}

Status EditorContext::saveScene() {
    if (editingPrefab()) {
        if (m_playState != PlayState::Edit) return makeError(Error::Code::Unsupported, "stop the game before saving");
        ecs::Entity root{};
        for (ecs::Entity e : scene().roots())
            if (scene().registry().has<PrefabInstanceComponent>(e)) root = e;
        if (root.isNull()) return makeError(Error::Code::InvalidArgument, "the prefab's root entity was removed");
        auto content = prefab::applyContent(scene(), root);
        if (!content) return content.error();
        auto saved = m_engine.prefabs().save(m_prefabUri, content.value());
        if (!saved) return saved.error();
        m_undo.markSaved();
        AGR_LOG_INFO("Editor", "prefab saved: {}", m_prefabUri);
        return {};
    }
    if (m_scenePath.empty()) return makeError(Error::Code::InvalidArgument, "the scene has never been saved: use Save As");
    return saveSceneAs(m_scenePath);
}

Status EditorContext::saveSceneAs(const std::string& path) {
    if (m_playState != PlayState::Edit) return makeError(Error::Code::Unsupported, "stop the game before saving");
    std::string p = path;
    if (std::filesystem::path(p).extension() != ".agrscene") p += ".agrscene";
    if (Status s = m_engine.saveScene("project://" + p); !s) return s;
    std::error_code ec;
    if (!m_scenePath.empty()) std::filesystem::remove(autosavePathFor(m_scenePath), ec);
    if (activeTabState().untitledId != 0) std::filesystem::remove(autosavePathFor({}, activeTabState().untitledId), ec);
    std::filesystem::remove(autosavePathFor(p), ec);
    activeTabState().untitledId = 0;
    m_scenePath = p;
    if (scene().name() == "Untitled") scene().setName(std::filesystem::path(p).stem().string());
    m_undo.markSaved();
    AGR_LOG_INFO("Editor", "scene saved: {}", p);
    return {};
}

void EditorContext::newScene(SceneTemplate tmpl) {
    if (m_playState != PlayState::Edit) stop();
    m_prefabUri.clear();
    m_prefabReturnScene.clear();
    auto s = std::make_unique<Scene>("Untitled");
    buildSceneTemplate(*s, tmpl);
    m_engine.setScene(std::move(s));
    m_scenePath.clear();
    m_selection.clear();
    m_undo.reset(scene(), {});
    activeTabState().untitledId = m_nextUntitled++;
}

// --------------------------------------------------------------- scene tabs
std::vector<EditorContext::SceneTabInfo> EditorContext::sceneTabs() const {
    std::vector<SceneTabInfo> out;
    out.reserve(m_tabs.size());
    for (usize i = 0; i < m_tabs.size(); ++i) {
        const bool active = i == m_activeTab;
        SceneTabInfo info;
        info.path = active ? m_scenePath : m_tabs[i].path;
        info.dirty = active ? m_undo.dirty() : m_tabs[i].undo.dirty();
        info.untitledId = m_tabs[i].untitledId;
        if (!info.path.empty()) info.title = std::filesystem::path(info.path).stem().string();
        else info.title = active ? m_engine.scene().name() : m_tabs[i].sceneName;
        if (info.title.empty()) info.title = "Untitled";
        if (active && editingPrefab()) info.title += " (prefab)";
        out.push_back(std::move(info));
    }
    return out;
}

void EditorContext::stashActiveTab() {
    Tab& t = activeTabState();
    t.path = m_scenePath;
    t.sceneName = scene().name();
    t.scene = SceneSerializer::toBinary(scene());
    t.undo = std::move(m_undo);
    t.selection = m_selection.ids();
    t.camera = m_camera;
}

void EditorContext::restoreTab(Tab& t) {
    auto s = std::make_unique<Scene>(t.sceneName.empty() ? std::string("Untitled") : t.sceneName);
    if (Status st = SceneSerializer::fromBinary(*s, t.scene); !st)
        AGR_LOG_ERROR("Editor", "could not restore the scene of tab '{}': {}", t.sceneName, st.error().message);
    m_engine.setScene(std::move(s));
    m_scenePath = t.path;
    m_undo = std::move(t.undo);
    t.undo = UndoStack{};
    m_selection.assign(std::move(t.selection));
    t.selection.clear();
    m_camera = t.camera;
    t.scene.clear();
    t.scene.shrink_to_fit();
    scene().updateTransforms();
}

Status EditorContext::switchTab(usize index) {
    if (index >= m_tabs.size()) return makeError(Error::Code::InvalidArgument, "no such scene tab");
    if (index == m_activeTab) return {};
    if (m_playState != PlayState::Edit) stop();
    if (editingPrefab())
        if (Status s = closePrefab(); !s) return s;
    stashActiveTab();
    m_activeTab = index;
    restoreTab(activeTabState());
    return {};
}

Status EditorContext::openSceneInNewTab(const std::string& path) {
    for (usize i = 0; i < m_tabs.size(); ++i)
        if ((i == m_activeTab ? m_scenePath : m_tabs[i].path) == path) return switchTab(i);
    // An untouched, never-saved active tab is simply replaced (like Godot's first empty tab).
    const bool reuse = m_scenePath.empty() && !m_undo.dirty() && m_undo.size() <= 1 && !editingPrefab();
    if (reuse) return loadScene(path);
    if (m_playState != PlayState::Edit) stop();
    if (editingPrefab())
        if (Status s = closePrefab(); !s) return s;
    const usize previous = m_activeTab;
    stashActiveTab();
    m_tabs.emplace_back();
    m_activeTab = m_tabs.size() - 1;
    if (Status s = loadScene(path); !s) {  // back to the previous tab
        m_tabs.pop_back();
        m_activeTab = previous;
        restoreTab(activeTabState());
        return s;
    }
    m_camera = EditorCamera{};
    m_camera.mode2D = m_project && m_project->settings().mode == ProjectMode::Mode2D;
    return {};
}

void EditorContext::newSceneInNewTab(SceneTemplate tmpl) {
    if (m_playState != PlayState::Edit) stop();
    if (editingPrefab()) (void)closePrefab();
    stashActiveTab();
    m_tabs.emplace_back();
    m_activeTab = m_tabs.size() - 1;
    newScene(tmpl);
    m_camera = EditorCamera{};
    m_camera.mode2D = m_project && m_project->settings().mode == ProjectMode::Mode2D;
}

Status EditorContext::closeTab(usize index) {
    if (index >= m_tabs.size()) return makeError(Error::Code::InvalidArgument, "no such scene tab");
    // Its autosaved copy goes with it: the user chose to drop the changes.
    std::error_code ec;
    const std::string path = index == m_activeTab ? m_scenePath : m_tabs[index].path;
    if (!path.empty()) std::filesystem::remove(autosavePathFor(path), ec);
    if (m_tabs[index].untitledId != 0) std::filesystem::remove(autosavePathFor({}, m_tabs[index].untitledId), ec);
    if (m_tabs.size() == 1) {
        newScene(m_project ? defaultTemplateFor(m_project->settings().mode) : SceneTemplate::Empty3D);
        return {};
    }
    if (index != m_activeTab) {
        m_tabs.erase(m_tabs.begin() + static_cast<std::ptrdiff_t>(index));
        if (index < m_activeTab) --m_activeTab;
        return {};
    }
    if (m_playState != PlayState::Edit) stop();
    m_prefabUri.clear();
    m_prefabReturnScene.clear();
    m_tabs.erase(m_tabs.begin() + static_cast<std::ptrdiff_t>(index));
    m_activeTab = std::min(index, m_tabs.size() - 1);
    restoreTab(activeTabState());
    return {};
}

void EditorContext::moveTab(usize from, usize to) {
    if (from >= m_tabs.size() || to >= m_tabs.size() || from == to) return;
    Tab moved = std::move(m_tabs[from]);
    m_tabs.erase(m_tabs.begin() + static_cast<std::ptrdiff_t>(from));
    m_tabs.insert(m_tabs.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    if (m_activeTab == from) m_activeTab = to;
    else if (from < m_activeTab && to >= m_activeTab) --m_activeTab;
    else if (from > m_activeTab && to <= m_activeTab) ++m_activeTab;
}

// --------------------------------------------------------- autosave / recovery
std::filesystem::path EditorContext::autosavePathFor(const std::string& scenePath, usize untitledIndex) const {
    if (!m_project) return {};
    const auto dir = m_project->root() / ".agr" / "autosave";
    if (scenePath.empty()) return dir / ("untitled-" + std::to_string(untitledIndex) + ".agrscene");
    std::string flat = scenePath;  // "scenes/levels/a.agrscene" -> "scenes__levels__a.agrscene"
    for (usize pos = 0; (pos = flat.find('/', pos)) != std::string::npos; pos += 2) flat.replace(pos, 1, "__");
    return dir / flat;
}

Status EditorContext::writeAutosave(const Scene& s, const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::filesystem::path tmp = file.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return makeError(Error::Code::IOError, "cannot write " + tmp.string());
        const std::string text = SceneSerializer::toString(s);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) return makeError(Error::Code::IOError, "cannot write " + tmp.string());
    }
    std::filesystem::rename(tmp, file, ec);  // atomic: a crash mid-write keeps the previous copy
    if (ec) return makeError(Error::Code::IOError, "cannot write " + file.string() + ": " + ec.message());
    return {};
}

u32 EditorContext::autosaveNow() {
    if (!m_project || m_playState != PlayState::Edit) return 0;  // play mode: the edited scene is the snapshot
    u32 written = 0;
    for (usize i = 0; i < m_tabs.size(); ++i) {
        const bool active = i == m_activeTab;
        if (active && editingPrefab()) continue;  // a prefab is not a scene file
        if (!(active ? m_undo.dirty() : m_tabs[i].undo.dirty())) continue;
        const std::string& path = active ? m_scenePath : m_tabs[i].path;
        if (path.empty() && m_tabs[i].untitledId == 0) m_tabs[i].untitledId = m_nextUntitled++;
        const auto file = autosavePathFor(path, m_tabs[i].untitledId);
        Status st;
        if (active) {
            st = writeAutosave(scene(), file);
        } else {
            Scene copy(m_tabs[i].sceneName);
            st = SceneSerializer::fromBinary(copy, m_tabs[i].scene);
            if (st) st = writeAutosave(copy, file);
        }
        if (st) ++written;
        else AGR_LOG_WARN("Editor", "autosave failed: {}", st.error().message);
    }
    if (written) AGR_LOG_INFO("Editor", "autosave: {} scene(s)", written);
    return written;
}

std::vector<EditorContext::Recovery> EditorContext::pendingRecoveries() const {
    std::vector<Recovery> out;
    if (!m_project) return out;
    std::error_code ec;
    const auto dir = m_project->root() / ".agr" / "autosave";
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".agrscene") continue;
        Recovery r;
        r.autosave = it->path();
        const std::string name = it->path().filename().string();
        if (name.rfind("untitled-", 0) != 0) {
            std::string path = name;  // undo the "__" flattening
            for (usize pos = 0; (pos = path.find("__", pos)) != std::string::npos; ++pos) path.replace(pos, 2, "/");
            r.scenePath = path;
            const auto sceneFile = m_project->root() / path;
            std::error_code e2;
            // A save and an edit can share a timestamp on a coarse filesystem. A normal
            // save removes its autosave, so keep offering the copy unless it is provably older.
            const auto saved = std::filesystem::last_write_time(sceneFile, e2);
            if (!e2) {
                const auto backup = std::filesystem::last_write_time(r.autosave, e2);
                if (!e2 && saved > backup) continue;
            }
        }
        out.push_back(std::move(r));
    }
    std::sort(out.begin(), out.end(), [](const Recovery& a, const Recovery& b) { return a.autosave < b.autosave; });
    return out;
}

Status EditorContext::restoreRecovery(const Recovery& r) {
    std::ifstream in(r.autosave, std::ios::binary);
    if (!in) return makeError(Error::Code::NotFound, "autosave copy missing: " + r.autosave.string());
    const std::string text = agr::readStreamText(in);
    in.close();  // Windows cannot remove the recovered file while the stream holds it open.
    auto s = std::make_unique<Scene>("Untitled");
    if (Status st = SceneSerializer::fromString(*s, text); !st) return st;
    if (!r.scenePath.empty()) {
        if (Status st = openSceneInNewTab(r.scenePath); !st) newSceneInNewTab(SceneTemplate::Empty3D);  // file gone: keep the copy as a new scene
    } else {
        newSceneInNewTab(SceneTemplate::Empty3D);
    }
    m_engine.setScene(std::move(s));
    m_selection.clear();
    scene().updateTransforms();
    m_undo.reset(scene(), {});
    m_undo.markUnsaved();  // differs from the file until saved
    std::error_code ec;
    std::filesystem::remove(r.autosave, ec);  // the tab holds it now; the next autosave rewrites it
    AGR_LOG_INFO("Editor", "recovered unsaved scene {}", r.scenePath.empty() ? r.autosave.filename().string() : r.scenePath);
    return {};
}

void EditorContext::discardRecovery(const Recovery& r) {
    std::error_code ec;
    std::filesystem::remove(r.autosave, ec);
}

// ------------------------------------------------------------------ editing
void EditorContext::commit(const std::string& label) {
    if (m_playState != PlayState::Edit) return;  // play-mode changes are discarded by stop()
    m_undo.commit(label, scene(), m_selection.ids());
}

void EditorContext::commitAssetFile(const std::string& label, const std::string& uri, std::string before, std::string after) {
    m_undo.commitFiles(label, scene(), m_selection.ids(), {{uri, std::move(before), std::move(after)}});
}

void EditorContext::setAssetWriter(std::function<void(const std::string& uri, const std::string& content)> writer) {
    if (writer) m_undo.setFileWriter(std::move(writer));
    else m_undo.setFileWriter([this](const std::string& uri, const std::string& content) { (void)m_engine.vfs().writeText(uri, content); });
}

bool EditorContext::undo() {
    if (m_playState != PlayState::Edit) return false;
    std::vector<Uuid> sel;
    if (!m_undo.undo(scene(), sel)) return false;
    m_selection.assign(std::move(sel));
    scene().updateTransforms();
    return true;
}

bool EditorContext::jumpToHistory(usize index) {
    if (m_playState != PlayState::Edit) return false;
    std::vector<Uuid> sel;
    if (!m_undo.jumpTo(index, scene(), sel)) return false;
    m_selection.assign(std::move(sel));
    scene().updateTransforms();
    return true;
}

bool EditorContext::redo() {
    if (m_playState != PlayState::Edit) return false;
    std::vector<Uuid> sel;
    if (!m_undo.redo(scene(), sel)) return false;
    m_selection.assign(std::move(sel));
    scene().updateTransforms();
    return true;
}

ecs::Entity EditorContext::uiParentFor(ecs::Entity parent) {
    Scene& s = scene();
    auto& reg = s.registry();
    // Under the given parent if it is (inside) a canvas, else under the first canvas, else a new one.
    for (ecs::Entity p = parent; !p.isNull(); p = s.parent(p))
        if (reg.has<UICanvasComponent>(p)) return parent;
    ecs::Entity canvas;
    reg.view<UICanvasComponent>().each([&](ecs::Entity c, UICanvasComponent&) {
        if (canvas.isNull()) canvas = c;
    });
    if (!canvas.isNull()) return canvas;
    canvas = s.createEntity("Canvas");
    reg.emplace<UICanvasComponent>(canvas);
    return canvas;
}

ecs::Entity EditorContext::create(CreateKind kind, ecs::Entity parent) {
    Scene& s = scene();
    auto& reg = s.registry();
    const bool ui = (kind >= CreateKind::UIPanel && kind <= CreateKind::UIColumn) || kind == CreateKind::UIToggle || kind == CreateKind::UIInputField ||
                    kind == CreateKind::UIScrollView || kind == CreateKind::UIProgressBar || kind == CreateKind::UIDropdown || kind == CreateKind::UITabs ||
                    kind == CreateKind::UIItemList || kind == CreateKind::UIDialog || kind == CreateKind::UIColorPicker;
    if (ui) parent = uiParentFor(parent);
    const ecs::Entity e = s.createEntity(createKindName(kind), parent);
    auto uiRect = [&](math::Vec2 size) -> UIRectComponent& {
        auto& r = reg.emplace<UIRectComponent>(e);
        r.size = size;
        return r;
    };
    auto& t = reg.get<TransformComponent>(e);
    if (parent.isNull()) {
        t.position = m_camera.mode2D ? Vec3{m_camera.position2D.x, m_camera.position2D.y, 0.0f} : m_camera.target;
    }
    switch (kind) {
        case CreateKind::Empty: break;
        case CreateKind::Cube: reg.emplace<MeshRendererComponent>(e).mesh = PrimitiveMesh::Cube; break;
        case CreateKind::Sphere: reg.emplace<MeshRendererComponent>(e).mesh = PrimitiveMesh::Sphere; break;
        case CreateKind::Plane: reg.emplace<MeshRendererComponent>(e).mesh = PrimitiveMesh::Plane; break;
        case CreateKind::Quad: reg.emplace<MeshRendererComponent>(e).mesh = PrimitiveMesh::Quad; break;
        case CreateKind::Sprite: reg.emplace<SpriteRendererComponent>(e); break;
        case CreateKind::Camera: {
            bool primaryExists = false;
            reg.view<CameraComponent>().each([&](ecs::Entity, CameraComponent& c) { primaryExists |= c.primary; });
            auto& cam = reg.emplace<CameraComponent>(e);
            cam.primary = !primaryExists;  // only one primary camera renders the game
            if (m_camera.mode2D) {
                cam.projection = Projection::Orthographic;
                t.position.z = 10.0f;
            }
            break;
        }
        case CreateKind::DirectionalLight:
            reg.emplace<DirectionalLightComponent>(e);
            t.rotation = math::Quat::fromEuler({math::radians(-50.0f), math::radians(35.0f), 0.0f});
            break;
        case CreateKind::Environment: reg.emplace<EnvironmentComponent>(e); break;
        case CreateKind::Tilemap: {
            // Cells stay aligned on the grid; the tileset is chosen in the inspector.
            auto& tm = reg.emplace<TilemapComponent>(e);
            tilemapEnsureLayout(tm);
            if (parent.isNull())
                t.position = {std::floor(t.position.x - static_cast<float>(tm.width) * 0.5f),
                              std::floor(t.position.y - static_cast<float>(tm.height) * 0.5f), 0.0f};
            break;
        }
        case CreateKind::Particles2D: reg.emplace<ParticleEmitter2DComponent>(e); break;
        case CreateKind::Light2D: reg.emplace<Light2DComponent>(e); break;
        case CreateKind::ParallaxLayer: reg.emplace<ParallaxComponent>(e); break;
        case CreateKind::PointLight:
            reg.emplace<PointLightComponent>(e);
            if (parent.isNull()) t.position.y += 2.0f;
            break;
        case CreateKind::Water: reg.emplace<WaterComponent>(e); break;
        case CreateKind::Particles3D: applyParticlePreset(reg.emplace<ParticleEmitter3DComponent>(e), ParticlePreset::Fire); break;
        case CreateKind::Terrain: {
            auto& tc = reg.emplace<TerrainComponent>(e);
            // The project's terrain textures when it has them (projects created from the templates do).
            const char* layers[] = {"assets://terrain/grass.png", "assets://terrain/rock.png", "assets://terrain/dirt.png", "assets://terrain/sand.png"};
            std::string* slots[] = {&tc.layer0, &tc.layer1, &tc.layer2, &tc.layer3};
            for (int i = 0; i < 4; ++i)
                if (m_engine.vfs().exists(layers[i])) *slots[i] = layers[i];
            terrain::ensureData(tc);
            break;
        }
        case CreateKind::SpotLight:
            reg.emplace<SpotLightComponent>(e);
            if (parent.isNull()) t.position.y += 3.0f;
            t.rotation = math::Quat::fromEuler({math::radians(-90.0f), 0.0f, 0.0f});  // pointing down
            break;
        case CreateKind::Decal:
            reg.emplace<DecalComponent>(e).color = {0.85f, 0.2f, 0.15f, 1.0f};  // visible at once; the image is chosen in the inspector
            if (parent.isNull()) t.position.y += 0.5f;
            break;
        case CreateKind::ReflectionProbe:
            reg.emplace<ReflectionProbeComponent>(e);
            if (parent.isNull()) t.position.y += 2.0f;
            break;
        case CreateKind::UICanvas: reg.emplace<UICanvasComponent>(e); break;
        case CreateKind::UIPanel: {
            uiRect({400, 300});
            reg.emplace<UIImageComponent>(e).color = {0.08f, 0.09f, 0.11f, 0.85f};
            break;
        }
        case CreateKind::UIText: {
            uiRect({400, 60});
            reg.emplace<UITextComponent>(e);
            break;
        }
        case CreateKind::UIButton: {
            uiRect({260, 70});
            reg.emplace<UIImageComponent>(e).color = {0.98f, 0.55f, 0.16f, 1.0f};
            reg.emplace<UIButtonComponent>(e);
            const ecs::Entity label = s.createEntity("Label", e);
            auto& lr = reg.emplace<UIRectComponent>(label);
            lr.anchorMin = {0, 0};
            lr.anchorMax = {1, 1};
            lr.size = {0, 0};
            auto& lt = reg.emplace<UITextComponent>(label);
            lt.text = "Button";
            lt.color = {0.07f, 0.07f, 0.08f, 1.0f};
            break;
        }
        case CreateKind::UISlider: {
            uiRect({360, 36});
            reg.emplace<UISliderComponent>(e);
            break;
        }
        case CreateKind::UIColumn: {
            uiRect({320, 400});
            reg.emplace<UIImageComponent>(e).color = {0.08f, 0.09f, 0.11f, 0.6f};
            reg.emplace<UILayoutComponent>(e);
            break;
        }
        case CreateKind::UIToggle: {
            uiRect({320, 50});
            reg.emplace<UIToggleComponent>(e);
            const ecs::Entity label = s.createEntity("Label", e);
            auto& lr = reg.emplace<UIRectComponent>(label);
            lr.anchorMin = {0, 0};
            lr.anchorMax = {1, 1};
            lr.position = {30, 0};
            lr.size = {-60, 0};
            auto& lt = reg.emplace<UITextComponent>(label);
            lt.text = "Option";
            lt.hAlign = UIHAlign::Left;
            break;
        }
        case CreateKind::UIInputField: {
            uiRect({400, 60});
            reg.emplace<UIImageComponent>(e).color = {0.08f, 0.09f, 0.11f, 0.85f};
            reg.emplace<UIInputFieldComponent>(e);
            auto& fieldText = reg.emplace<UITextComponent>(e);
            fieldText.hAlign = UIHAlign::Left;
            fieldText.wrap = false;
            break;
        }
        case CreateKind::UIScrollView: {
            uiRect({360, 420});
            reg.emplace<UIImageComponent>(e).color = {0.08f, 0.09f, 0.11f, 0.6f};
            reg.emplace<UIScrollViewComponent>(e);
            reg.emplace<UILayoutComponent>(e).expandChildren = true;
            break;
        }
        case CreateKind::AudioSource: reg.emplace<AudioSourceComponent>(e); break;
        case CreateKind::AudioZone: reg.emplace<AudioZoneComponent>(e); break;
        case CreateKind::UIProgressBar:
            uiRect({400, 36});
            reg.emplace<UIProgressBarComponent>(e).value = 0.65f;
            break;
        case CreateKind::UIDropdown:
            uiRect({360, 60});
            reg.emplace<UIDropdownComponent>(e);
            break;
        case CreateKind::UIItemList: {
            uiRect({360, 300});
            reg.emplace<UIItemListComponent>(e);
            break;
        }
        case CreateKind::UIDialog: {
            uiRect({0, 0});
            auto& d = reg.emplace<UIDialogComponent>(e);
            d.title = "Quitter la partie ?";
            d.text = "La progression non sauvegardée sera perdue.";
            d.buttons = "Annuler;Quitter";
            break;
        }
        case CreateKind::UIColorPicker: {
            uiRect({300, 200});
            reg.emplace<UIColorPickerComponent>(e);
            break;
        }
        case CreateKind::UITabs: {
            // Two pages (children) under the tabs, each stretched over the content area.
            uiRect({640, 420});
            reg.emplace<UIImageComponent>(e).color = {0.08f, 0.09f, 0.11f, 0.85f};
            reg.emplace<UITabsComponent>(e);
            for (int i = 0; i < 2; ++i) {
                const ecs::Entity page = s.createEntity("Page " + std::to_string(i + 1), e);
                auto& r = reg.emplace<UIRectComponent>(page);
                r.anchorMin = {0.0f, 0.0f};
                r.anchorMax = {1.0f, 1.0f};
                r.size = {0.0f, 0.0f};
                auto& label = reg.emplace<UITextComponent>(page);
                label.text = "Contenu de l'onglet " + std::to_string(i + 1);
            }
            break;
        }
        case CreateKind::Vehicle: {
            // A car ready to drive: body (dynamic box), Vehicle3D, four wheels following it.
            reg.emplace<MeshRendererComponent>(e).mesh = PrimitiveMesh::Cube;
            reg.get<MeshRendererComponent>(e).color = {0.85f, 0.2f, 0.15f, 1.0f};
            t.scale = {1.0f, 1.0f, 1.0f};
            if (parent.isNull()) t.position.y += 1.0f;
            auto& rb = reg.emplace<RigidBodyComponent>(e);
            rb.mass = 1200.0f;
            reg.emplace<ColliderComponent>(e).size = {1.8f, 0.6f, 4.0f};
            const ecs::Entity bodyEntity = s.createEntity("Body", e);
            auto& body = reg.emplace<MeshRendererComponent>(bodyEntity);
            body.mesh = PrimitiveMesh::Cube;
            body.color = {0.85f, 0.2f, 0.15f, 1.0f};
            reg.get<MeshRendererComponent>(e).visible = false;  // the child carries the visual (scaled)
            reg.get<TransformComponent>(bodyEntity).scale = {1.8f, 0.6f, 4.0f};
            auto& v = reg.emplace<Vehicle3DComponent>(e);
            v.wheelHeight = -0.1f;
            static const char* names[4] = {"WheelFL", "WheelFR", "WheelRL", "WheelRR"};
            for (const char* n : names) {
                const ecs::Entity w = s.createEntity(n, e);
                auto& mr = reg.emplace<MeshRendererComponent>(w);
                mr.mesh = PrimitiveMesh::Sphere;
                mr.color = {0.12f, 0.12f, 0.14f, 1.0f};
                reg.get<TransformComponent>(w).scale = {v.wheelWidth, v.wheelRadius * 2.0f, v.wheelRadius * 2.0f};
            }
            break;
        }
        case CreateKind::Cloth:
        case CreateKind::Path: {
            // A path with 4 points (child entities): an arc in the XY plane (2D) or on the ground (3D).
            reg.emplace<PathComponent>(e);
            const bool flat2D = m_camera.mode2D;
            const math::Vec3 pts[4] = {{-3, 0, 0}, {-1, 1.5f, 0}, {1, 1.5f, 0}, {3, 0, 0}};
            for (int i = 0; i < 4; ++i) {
                const ecs::Entity p = s.createEntity("Point " + std::to_string(i + 1), e);
                reg.get<TransformComponent>(p).position = flat2D ? pts[i] : math::Vec3{pts[i].x, 0.0f, -pts[i].y};
            }
            break;
        }
        case CreateKind::Line2D:
        case CreateKind::Polygon2D: {
            // Points are child entities: a zigzag line, or a concave "L" polygon (ground and a step).
            const bool line = kind == CreateKind::Line2D;
            if (line) reg.emplace<Line2DComponent>(e);
            else reg.emplace<Polygon2DComponent>(e);
            const std::vector<math::Vec3> pts = line ? std::vector<math::Vec3>{{-2, 0, 0}, {-0.7f, 1, 0}, {0.7f, 0, 0}, {2, 1, 0}}
                                                     : std::vector<math::Vec3>{{-2, -1, 0}, {2, -1, 0}, {2, 1, 0}, {0, 1, 0}, {0, 0, 0}, {-2, 0, 0}};
            for (usize i = 0; i < pts.size(); ++i) {
                const ecs::Entity p = s.createEntity("Point " + std::to_string(i + 1), e);
                reg.get<TransformComponent>(p).position = pts[i];
            }
            break;
        }
        case CreateKind::GridMap: reg.emplace<GridMapComponent>(e).palette = "cube, sphere, plane"; break;
        case CreateKind::CsgBox: {
            // Under another CSG shape: an operand that cuts it (subtract); otherwise a new root
            // block with its mesh renderer.
            auto& c = reg.emplace<CsgShapeComponent>(e);
            if (!parent.isNull() && reg.has<CsgShapeComponent>(parent)) {
                c.operation = CsgShapeComponent::Operation::Subtract;
                c.shape = CsgShapeComponent::Shape::Cylinder;
                c.size = {1.0f, 3.0f, 1.0f};
            } else {
                c.size = {4.0f, 2.0f, 4.0f};
                reg.emplace<ColliderComponent>(e).shape = ColliderShape3D::Mesh;  // walkable block-out (static)
                auto& mr = reg.emplace<MeshRendererComponent>(e);
                mr.color = {0.75f, 0.75f, 0.78f, 1.0f};
                mr.roughness = 0.9f;
            }
            break;
        }
        case CreateKind::SoftBall: {
            // Soft body (Jolt): a flag pinned along one edge, or a squishy pressurized ball.
            auto& mr = reg.emplace<MeshRendererComponent>(e);
            mr.color = kind == CreateKind::Cloth ? math::Color{0.85f, 0.25f, 0.2f, 1.0f} : math::Color{0.3f, 0.75f, 0.35f, 1.0f};
            mr.roughness = 0.8f;
            auto& sb = reg.emplace<SoftBody3DComponent>(e);
            if (kind == CreateKind::Cloth) {
                sb.size = {2.0f, 0.0f, 1.4f};
                t.rotation = math::Quat::fromEuler({math::radians(-90.0f), 0.0f, 0.0f});  // hangs from its top edge
            } else {
                sb.shape = SoftBodyShape3D::Sphere;
                sb.size = {1.0f, 1.0f, 1.0f};
                sb.resolution = 10;
                sb.pressure = 1500.0f;
            }
            if (parent.isNull()) t.position.y += 2.0f;
            break;
        }
        case CreateKind::Skeleton2D: {
            // A chain of 3 bones and a skin over it: pick a texture, pose the bones, animate them.
            reg.emplace<Skeleton2DComponent>(e);
            ecs::Entity parentBone = e;
            for (int i = 0; i < 3; ++i) {
                const ecs::Entity b = s.createEntity("Bone " + std::to_string(i + 1), parentBone);
                reg.get<TransformComponent>(b).position = {i == 0 ? -1.5f : 1.0f, 0.0f, 0.0f};
                reg.emplace<Bone2DComponent>(b).length = 1.0f;
                parentBone = b;
            }
            const ecs::Entity skin = s.createEntity("Skin", e);
            auto& sk = reg.emplace<Skin2DComponent>(skin);
            sk.size = {3.0f, 0.8f};
            sk.columns = 12;
            sk.rows = 2;
            sk.color = {0.55f, 0.8f, 0.45f, 1.0f};
            s.updateTransforms();
            captureBone2DRest(s, e);
            break;
        }
    }
    s.updateTransforms();
    m_selection.set(s.uuidOf(e));
    commit(std::string("Create ") + createKindName(kind));
    return e;
}

ecs::Entity EditorContext::createSprite(const std::string& uri, Vec3 position, ecs::Entity parent, const SpriteSheet* sheet) {
    Scene& s = scene();
    const std::string name = std::filesystem::path(uri.substr(uri.find("://") == std::string::npos ? 0 : uri.find("://") + 3)).stem().string();
    const ecs::Entity e = s.createEntity(name.empty() ? "Sprite" : name, parent);
    s.registry().get<TransformComponent>(e).position = position;
    {
        auto& sr = s.registry().emplace<SpriteRendererComponent>(e);
        if (sheet && !sheet->frames.empty()) {
            sr.sheet = uri;
            sr.frame = 0;
            sr.pixelArt = sheet->pixelArt;
            sr.size = {static_cast<float>(sheet->frames[0].w) / sheet->pixelsPerUnit,
                       static_cast<float>(sheet->frames[0].h) / sheet->pixelsPerUnit};
        } else {
            sr.texture = uri;
        }
    }  // the reference above is invalidated by the next emplace
    if (sheet && !sheet->clips.empty()) s.registry().emplace<SpriteAnimatorComponent>(e).clip = sheet->clips.front().name;
    s.updateTransforms();
    m_selection.set(s.uuidOf(e));
    commit("Create Sprite");
    return e;
}

ecs::Entity EditorContext::instantiateModel(const ModelAsset& model, Vec3 position, ecs::Entity parent) {
    Scene& s = scene();
    const ecs::Entity root = agr::instantiateModel(s, model, parent);
    if (root.isNull()) return root;
    // Animated model: an Animator playing its first clip ("<model>#<clip>").
    if (!model.animationNames.empty()) s.registry().emplace<AnimatorComponent>(root).clip = model.uri + "#" + model.animationNames.front();
    s.registry().get<TransformComponent>(root).position = position;
    s.updateTransforms();
    m_selection.set(s.uuidOf(root));
    commit("Add Model");
    return root;
}

void EditorContext::deleteSelection() {
    Scene& s = scene();
    const auto entities = m_selection.entities(s);
    if (entities.empty()) return;
    for (ecs::Entity e : entities) s.destroyEntity(e);  // destroying a parent first is fine
    m_selection.clear();
    commit(entities.size() == 1 ? "Delete" : "Delete " + std::to_string(entities.size()) + " entities");
}

void EditorContext::duplicateSelection() {
    Scene& s = scene();
    std::vector<Uuid> copies;
    for (ecs::Entity e : m_selection.entities(s)) {
        bool ancestorSelected = false;
        for (ecs::Entity p = s.parent(e); !p.isNull(); p = s.parent(p)) ancestorSelected |= m_selection.contains(s.uuidOf(p));
        if (ancestorSelected) continue;  // duplicated with its ancestor
        copies.push_back(s.uuidOf(s.duplicate(e)));
    }
    if (copies.empty()) return;
    m_selection.assign(copies);
    s.updateTransforms();
    commit("Duplicate");
}

ecs::Entity EditorContext::groupSelection() {
    Scene& s = scene();
    std::vector<ecs::Entity> roots;  // selected entities whose ancestors are not selected
    for (ecs::Entity e : m_selection.entities(s)) {
        bool ancestorSelected = false;
        for (ecs::Entity p = s.parent(e); !p.isNull(); p = s.parent(p)) ancestorSelected |= m_selection.contains(s.uuidOf(p));
        if (!ancestorSelected) roots.push_back(e);
    }
    if (roots.empty()) return {};
    // Common parent when they all share one, otherwise the scene root.
    ecs::Entity parent = s.parent(roots.front());
    for (ecs::Entity e : roots)
        if (s.parent(e) != parent) parent = {};
    math::Vec3 center{};
    for (ecs::Entity e : roots) center += s.worldMatrix(e).translation();
    center = center / static_cast<float>(roots.size());
    const ecs::Entity group = s.createEntity("Group", parent);
    s.setParent(group, parent, roots.front(), false);  // where the first item was
    s.setWorldMatrix(group, math::Mat4::translate(center));
    for (ecs::Entity e : roots) s.setParent(e, group, {}, true);
    s.updateTransforms();
    m_selection.set(s.uuidOf(group));
    commit("Group");
    return group;
}

bool EditorContext::reparent(ecs::Entity child, ecs::Entity newParent, ecs::Entity before) {
    if (!scene().setParent(child, newParent, before, true)) return false;
    scene().updateTransforms();
    commit("Reparent");
    return true;
}

void EditorContext::rename(ecs::Entity e, const std::string& name) {
    if (!scene().valid(e) || name.empty()) return;
    scene().registry().get<NameComponent>(e).name = name;
    commit("Rename");
}

bool EditorContext::addComponent(ecs::Entity e, const std::string& name) {
    const ComponentInfo* info = ComponentRegistry::instance().find(name);
    if (!info || !scene().valid(e)) return false;
    auto& pool = scene().registry().ensurePool(info->id, info->makePool);
    if (pool.contains(e) || !pool.emplaceDefault(scene().registry(), e)) return false;
    commit("Add " + name);
    return true;
}

bool EditorContext::removeComponent(ecs::Entity e, const std::string& name) {
    const ComponentInfo* info = ComponentRegistry::instance().find(name);
    if (!info) return false;
    ecs::PoolBase* pool = scene().registry().findPool(info->id);
    if (!pool || !pool->contains(e)) return false;
    pool->remove(scene().registry(), e);
    commit("Remove " + name);
    return true;
}

u32 EditorContext::addComponent(const std::vector<ecs::Entity>& entities, const std::string& name) {
    const ComponentInfo* info = ComponentRegistry::instance().find(name);
    if (!info) return 0;
    auto& pool = scene().registry().ensurePool(info->id, info->makePool);
    u32 n = 0;
    for (ecs::Entity e : entities)
        if (scene().valid(e) && !pool.contains(e) && pool.emplaceDefault(scene().registry(), e)) ++n;
    if (n) commit("Add " + name + (n > 1 ? " (" + std::to_string(n) + ")" : ""));
    return n;
}

u32 EditorContext::removeComponent(const std::vector<ecs::Entity>& entities, const std::string& name) {
    const ComponentInfo* info = ComponentRegistry::instance().find(name);
    ecs::PoolBase* pool = info ? scene().registry().findPool(info->id) : nullptr;
    if (!pool) return 0;
    u32 n = 0;
    for (ecs::Entity e : entities)
        if (scene().valid(e) && pool->contains(e)) {
            pool->remove(scene().registry(), e);
            ++n;
        }
    if (n) commit("Remove " + name + (n > 1 ? " (" + std::to_string(n) + ")" : ""));
    return n;
}

void EditorContext::selectAll() {
    std::vector<Uuid> all;
    scene().traverse([&](ecs::Entity e, u32) { all.push_back(scene().uuidOf(e)); });
    m_selection.assign(std::move(all));
}

void EditorContext::focusSelection() {
    math::Aabb box;
    for (ecs::Entity e : m_selection.entities(scene())) {
        const math::Aabb b = worldBounds(scene(), e, {m_engine.service<SpriteSheetLibrary>(), m_engine.service<ModelLibrary>()});
        if (b.valid()) {
            box.expand(b.min);
            box.expand(b.max);
        }
    }
    m_camera.focus(box);
}

// ---------------------------------------------------------------- play mode
void EditorContext::play() {
    if (m_playState == PlayState::Paused) {
        pause();
        return;
    }
    if (m_playState != PlayState::Edit) return;
    m_playSnapshot = SceneSerializer::toBinary(scene());
    m_playSelection = m_selection.ids();
    m_playState = PlayState::Playing;
    m_engine.setTimeScale(1.0);
    AGR_LOG_INFO("Editor", "play");
}

void EditorContext::pause() {
    if (m_playState == PlayState::Playing) {
        m_playState = PlayState::Paused;
        m_engine.setTimeScale(0.0);
    } else if (m_playState == PlayState::Paused) {
        m_playState = PlayState::Playing;
        m_engine.setTimeScale(1.0);
    }
}

void EditorContext::stop() {
    if (m_playState == PlayState::Edit) return;
    if (Status s = SceneSerializer::fromBinary(scene(), m_playSnapshot); !s)
        AGR_LOG_ERROR("Editor", "could not restore the edited scene: {}", s.error().message);
    m_selection.assign(m_playSelection);
    m_playState = PlayState::Edit;
    m_engine.setTimeScale(0.0);
    scene().updateTransforms();
    AGR_LOG_INFO("Editor", "stop: scene restored");
}

void EditorContext::update() {
    m_selection.prune(scene());
    // Autosave of the modified tabs (wall-clock time: the editor's frame rate varies).
    const i64 now = std::chrono::steady_clock::now().time_since_epoch().count();
    if (m_lastUpdateTicks != 0)
        m_autosaveClock += std::chrono::duration<f64>(std::chrono::steady_clock::duration(now - m_lastUpdateTicks)).count();
    m_lastUpdateTicks = now;
    if (m_autosaveInterval > 0.0 && m_autosaveClock >= m_autosaveInterval) {
        m_autosaveClock = 0.0;
        autosaveNow();
    }
    // Prefab files changed by another tool: refresh the open scene's instances (once a second).
    m_prefabPollTimer += 1.0 / 60.0;
    if (m_prefabPollTimer >= 1.0) {
        m_prefabPollTimer = 0.0;
        reloadChangedPrefabs();
    }
}

// ------------------------------------------------------------------ prefabs
Result<std::string> EditorContext::createPrefab(ecs::Entity e) {
    Scene& s = scene();
    if (!s.valid(e)) return makeError(Error::Code::InvalidArgument, "no entity");
    if (m_playState != PlayState::Edit) return makeError(Error::Code::InvalidArgument, "stop the game to create a prefab");
    // File name from the entity name, made unique.
    std::string base;
    for (char c : s.nameOf(e)) base += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') ? c : '_';
    if (base.empty()) base = "prefab";
    std::string uri = "assets://prefabs/" + base + prefab::kExtension;
    for (int i = 2; m_engine.vfs().exists(uri); ++i) uri = "assets://prefabs/" + base + "_" + std::to_string(i) + prefab::kExtension;
    auto saved = m_engine.prefabs().save(uri, prefab::fromEntity(s, e));
    if (!saved) return saved.error();
    if (Status st = prefab::link(s, e, uri); !st) return st.error();
    commit("Create Prefab");
    return uri;
}

Result<std::string> EditorContext::createPrefabVariant(ecs::Entity e) {
    Scene& s = scene();
    if (m_playState != PlayState::Edit) return makeError(Error::Code::InvalidArgument, "stop the game to create a prefab");
    auto* pic = s.valid(e) ? s.registry().tryGet<PrefabInstanceComponent>(e) : nullptr;
    if (!pic) return makeError(Error::Code::InvalidArgument, "not a prefab instance");
    auto content = prefab::variantFrom(s, e);
    if (!content) return content.error();
    std::string base = std::filesystem::path(pic->prefab.substr(pic->prefab.find("://") + 3)).stem().string() + "_variante";
    const std::string folder = "assets://prefabs/";
    std::string uri = folder + base + prefab::kExtension;
    for (int i = 2; m_engine.vfs().exists(uri); ++i) uri = folder + base + "_" + std::to_string(i) + prefab::kExtension;
    auto saved = m_engine.prefabs().save(uri, content.value());
    if (!saved) return saved.error();
    pic->prefab = uri;  // same ids: the variant expands to this very instance
    commit("Create Prefab Variant");
    return uri;
}

Result<ecs::Entity> EditorContext::instantiatePrefab(const std::string& uri, Vec3 position, ecs::Entity parent) {
    Scene& s = scene();
    auto e = prefab::instantiate(s, uri, parent);
    if (!e) return e.error();
    s.registry().get<TransformComponent>(e.value()).position = position;
    s.updateTransforms();
    m_selection.set(s.uuidOf(e.value()));
    commit("Add Prefab");
    return e.value();
}

Status EditorContext::applyPrefab(ecs::Entity root) {
    Scene& s = scene();
    if (m_playState != PlayState::Edit) return makeError(Error::Code::InvalidArgument, "stop the game to apply a prefab");
    const auto* pic = s.registry().tryGet<PrefabInstanceComponent>(root);
    if (!pic) return makeError(Error::Code::InvalidArgument, "not a prefab instance");
    const std::string uri = pic->prefab;
    auto content = prefab::applyContent(s, root);
    if (!content) return content.error();
    auto previous = m_engine.prefabs().save(uri, content.value());
    if (!previous) return previous.error();
    if (Status st = prefab::link(s, root, uri); !st) return st;
    prefab::refreshAll(s, uri, previous.value(), root);
    commit("Apply Prefab");
    return {};
}

Status EditorContext::revertPrefab(ecs::Entity root) {
    Status st = prefab::revert(scene(), root);
    if (st) commit("Revert Prefab");
    return st;
}

void EditorContext::unpackPrefab(ecs::Entity root) {
    if (!prefab::isInstanceRoot(scene(), root)) return;
    prefab::unpack(scene(), root);
    commit("Unpack Prefab");
}

u32 EditorContext::reloadChangedPrefabs() {
    const auto changed = m_engine.prefabs().reloadChanged();
    u32 n = 0;
    for (const auto& [uri, previous] : changed) n += prefab::refreshAll(scene(), uri, previous);
    if (n > 0 && m_playState == PlayState::Edit) commit("Prefab Updated");
    return n;
}

} // namespace agr::editor
