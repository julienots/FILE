#pragma once
#include <optional>
#include <string>

#include "agr/editor/EditorCamera.hpp"
#include "agr/editor/Project.hpp"
#include "agr/editor/Selection.hpp"
#include "agr/editor/UndoStack.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/runtime/Engine.hpp"

namespace agr {
struct SpriteSheet;
struct ModelAsset;
}

namespace agr::editor {

enum class PlayState : u8 { Edit, Playing, Paused };

/// What "Create" menus can add.
enum class CreateKind : u8 {
    Empty, Cube, Sphere, Plane, Quad, Sprite, Camera, DirectionalLight, Environment,
    Tilemap, Particles2D, Light2D, ParallaxLayer, PointLight, SpotLight,
    UICanvas, UIPanel, UIText, UIButton, UISlider, UIColumn, AudioSource, AudioZone, Terrain, Water, Particles3D,
    UIToggle, UIInputField, UIScrollView, Skeleton2D, UIProgressBar, UIDropdown, UITabs, Decal, ReflectionProbe, UIItemList, UIDialog, UIColorPicker, Vehicle, Cloth, SoftBall, Path, CsgBox, Line2D, Polygon2D, GridMap
};
const char* createKindName(CreateKind kind);

/// The editing session: open project, current scene, selection, undo history and
/// play mode. Every operation used by the UI lives here, so it is unit tested
/// without any UI.
class EditorContext {
public:
    explicit EditorContext(Engine& engine);

    Engine& engine() { return m_engine; }
    Scene& scene() { return m_engine.scene(); }
    Selection& selection() { return m_selection; }
    UndoStack& undoStack() { return m_undo; }
    /// Goes to state `index` of the undo history (History panel).
    bool jumpToHistory(usize index);
    EditorCamera& camera() { return m_camera; }

    // ------------------------------------------------------------- project
    /// Opens a project: mounts assets:// on its folder and loads the startup scene.
    Status openProject(Project project);
    bool hasProject() const { return m_project.has_value(); }
    Project& project() { return *m_project; }

    // -------------------------------------------------------------- scenes
    /// Project-relative path of the open scene ("scenes/main.agrscene"); empty when unsaved.
    const std::string& scenePath() const { return m_scenePath; }
    Status loadScene(const std::string& projectRelativePath);
    Status saveScene();                                   ///< To scenePath() (fails if empty)
    Status saveSceneAs(const std::string& projectRelativePath);
    void newScene(SceneTemplate tmpl);
    bool dirty() const { return m_undo.dirty(); }

    // ---------------------------------------------------------- scene tabs
    /// Several scenes open at once, one tab each (like Godot). The active tab is the live scene;
    /// the others keep their scene, undo history, selection and camera in memory, unsaved changes
    /// included. loadScene / newScene replace the active tab; the *InNewTab versions add one.
    struct SceneTabInfo {
        std::string path;   ///< Project-relative; empty = never saved.
        std::string title;  ///< File name without extension, or the scene name.
        bool dirty = false;
        usize untitledId = 0;  ///< Stable number of a never-saved scene (0 for saved ones).
    };
    std::vector<SceneTabInfo> sceneTabs() const;
    usize activeTab() const { return m_activeTab; }
    usize tabCount() const { return m_tabs.size(); }
    /// Opens `path` in a new tab, or switches to the tab already showing it.
    Status openSceneInNewTab(const std::string& projectRelativePath);
    void newSceneInNewTab(SceneTemplate tmpl);
    /// Makes tab `index` the live scene (stops play mode, closes prefab editing first).
    Status switchTab(usize index);
    /// Closes tab `index`, unsaved changes discarded (the UI asks first). The last tab is replaced
    /// by an empty scene instead of being closed.
    Status closeTab(usize index);
    /// Moves a tab (drag in the tab bar).
    void moveTab(usize from, usize to);

    // ------------------------------------------------- autosave / recovery
    /// Every `seconds` (0 = off), update() writes each modified scene tab to
    /// <project>/.agr/autosave/; a normal save removes the copy. After a crash, the copy left
    /// behind is offered at the next opening.
    void setAutosaveInterval(f64 seconds) { m_autosaveInterval = seconds; }
    f64 autosaveInterval() const { return m_autosaveInterval; }
    /// Writes the modified tabs now. Returns how many scenes were written.
    u32 autosaveNow();
    /// Autosave file for a scene path ("" = the untitled scene of tab `untitledIndex`).
    std::filesystem::path autosavePathFor(const std::string& scenePath, usize untitledIndex = 0) const;
    struct Recovery {
        std::string scenePath;            ///< Project-relative ("" = an untitled scene).
        std::filesystem::path autosave;   ///< The copy to restore.
    };
    /// Autosaved copies newer than their scene file (the editor closed without saving them).
    std::vector<Recovery> pendingRecoveries() const;
    /// Opens the copy in a tab, marked modified (the scene file is not touched until saved).
    Status restoreRecovery(const Recovery& r);
    /// Deletes the copy (the user chose not to restore it, or the scene was saved).
    void discardRecovery(const Recovery& r);

    // ----------------------------------------------------- prefab editing
    /// Edits a prefab on its own (like opening a scene in Godot): the scene is replaced by the
    /// prefab's entities; saveScene() writes the prefab back (its entity ids kept, so instances
    /// keep their own changes); closePrefab() returns to the scene as it was (unsaved changes
    /// included), its instances updated.
    Status openPrefab(const std::string& uri);
    Status closePrefab();
    bool editingPrefab() const { return !m_prefabUri.empty(); }
    const std::string& editedPrefab() const { return m_prefabUri; }

    // ------------------------------------------------------------- editing
    /// Records the current scene in the undo history. Call after each user action.
    void commit(const std::string& label);
    /// Records an asset file edit (material...) in the undo history; `before` / `after` = the
    /// file's text. The writer (default: the VFS) puts the file back on undo / redo.
    void commitAssetFile(const std::string& label, const std::string& uri, std::string before, std::string after);
    void setAssetWriter(std::function<void(const std::string& uri, const std::string& content)> writer);
    /// One undo step for everything committed since history position `base` (undoStack().position()).
    void squashHistory(usize base, const std::string& label) { m_undo.squash(base, label); }
    bool undo();
    bool redo();

    ecs::Entity create(CreateKind kind, ecs::Entity parent = {});
    /// Parent for a new UI element: `parent` when it is inside a canvas, else the first
    /// canvas of the scene, else a new canvas.
    ecs::Entity uiParentFor(ecs::Entity parent);
    /// Sprite showing an image asset, placed at `position`. With `sheet` (the loaded
    /// .agrsheet `uri` points to), the sprite shows its first frame at native size and
    /// gets a SpriteAnimator playing the first clip when the sheet has clips.
    ecs::Entity createSprite(const std::string& uri, math::Vec3 position, ecs::Entity parent = {}, const SpriteSheet* sheet = nullptr);
    /// Adds a loaded model's hierarchy (root at `position`), selected, as one undo step.
    ecs::Entity instantiateModel(const ModelAsset& model, math::Vec3 position, ecs::Entity parent = {});
    void deleteSelection();
    void duplicateSelection();
    /// Creates an empty "Group" at the center of the selection and moves the selected
    /// entities under it (world positions kept). Also used as a folder in the hierarchy.
    ecs::Entity groupSelection();
    bool reparent(ecs::Entity child, ecs::Entity newParent, ecs::Entity before = {});
    void rename(ecs::Entity e, const std::string& name);
    /// Adds a reflected component by name (Inspector "Add Component").
    bool addComponent(ecs::Entity e, const std::string& componentName);
    bool removeComponent(ecs::Entity e, const std::string& componentName);
    /// Several entities at once (multi-selection): one undo entry. Returns how many changed.
    u32 addComponent(const std::vector<ecs::Entity>& entities, const std::string& componentName);
    u32 removeComponent(const std::vector<ecs::Entity>& entities, const std::string& componentName);
    void selectAll();

    // ----------------------------------------------------------- prefabs
    /// Saves `e` and its subtree as assets://prefabs/<name>.agrprefab (unique name) and makes
    /// `e` its first instance. Returns the prefab URI.
    Result<std::string> createPrefab(ecs::Entity e);
    /// Saves a prefab instance (with its changes) as a variant of its prefab, and makes it an
    /// instance of the variant. Returns the variant's uri.
    Result<std::string> createPrefabVariant(ecs::Entity instanceRoot);
    /// New instance of a prefab at `position`, selected, one undo step.
    Result<ecs::Entity> instantiatePrefab(const std::string& uri, math::Vec3 position, ecs::Entity parent = {});
    /// Writes the instance's changes into its prefab and updates the other instances.
    Status applyPrefab(ecs::Entity instanceRoot);
    /// Drops the instance's changes (position and name kept).
    Status revertPrefab(ecs::Entity instanceRoot);
    void unpackPrefab(ecs::Entity instanceRoot);
    /// Reloads prefabs modified on disk and updates their instances (polled by update()).
    u32 reloadChangedPrefabs();

    /// Frames the selection with the editor camera.
    void focusSelection();

    // ----------------------------------------------------------- play mode
    PlayState playState() const { return m_playState; }
    /// Saves the edited scene in memory and starts the simulation.
    void play();
    void pause();   ///< Toggles pause while playing.
    /// Stops the simulation and restores the scene as it was before play().
    void stop();

    /// Called every frame by the editor application.
    void update();

private:
    Engine& m_engine;
    f64 m_prefabPollTimer = 0.0;
    std::optional<Project> m_project;
    std::string m_scenePath;
    std::string m_prefabUri;           // prefab edited on its own ("" = a scene)
    std::string m_prefabReturnScene;   // the scene to go back to (serialized, unsaved changes kept)
    std::string m_prefabReturnPath;
    bool m_prefabReturnDirty = false;
    Selection m_selection;
    UndoStack m_undo;
    EditorCamera m_camera;
    PlayState m_playState = PlayState::Edit;
    std::vector<u8> m_playSnapshot;  ///< Binary scene taken when Play starts.
    std::vector<Uuid> m_playSelection;

    /// A scene tab. For the active tab only `path`/`untitledId` are meaningful: its scene, history,
    /// selection and camera are the live members above.
    struct Tab {
        std::string path;
        std::string sceneName;
        std::vector<u8> scene;  ///< Binary snapshot (inactive tabs).
        UndoStack undo = UndoStack();  // explicit default constructor: named, so Tab{} stays valid on Clang
        std::vector<Uuid> selection;
        EditorCamera camera;
        usize untitledId = 0;   ///< Stable number of an unsaved scene (its autosave file).
    };
    void stashActiveTab();
    void restoreTab(Tab& tab);
    Tab& activeTabState() { return m_tabs[m_activeTab]; }
    Status writeAutosave(const Scene& scene, const std::filesystem::path& file);
    std::vector<Tab> m_tabs = std::vector<Tab>(1);
    usize m_activeTab = 0;
    usize m_nextUntitled = 1;
    f64 m_autosaveInterval = 60.0;
    f64 m_autosaveClock = 0.0;  ///< Seconds since the last autosave pass.
    i64 m_lastUpdateTicks = 0;  ///< steady_clock time of the previous update().
};

} // namespace agr::editor
