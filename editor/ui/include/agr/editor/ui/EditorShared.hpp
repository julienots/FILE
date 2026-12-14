#pragma once
#include <functional>
#include <string>
#include <unordered_map>

#include <imgui.h>

#include "agr/assets/AssetManager.hpp"
#include "agr/core/Platform.hpp"
#include "agr/editor/OnionSkin.hpp"
#include "agr/editor/EditorContext.hpp"
#include "agr/editor/Picking.hpp"
#include "agr/editor/ui/Theme.hpp"
#include "agr/platform/SdlPlatform.hpp"
#include "agr/render/RenderPlugin.hpp"
#include "agr/twod/TwoDPlugin.hpp"
#include "agr/animation/AnimationPlugin.hpp"
#include "agr/scene/PhysicsLayers.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/audio/AudioPlugin.hpp"
#include "agr/ui/UIPlugin.hpp"

namespace agr::editor {

/// Native file dialogs, file manager and export toolchains (false on Android: those buttons are
/// shown disabled with an explanation).
#if defined(AGR_PLATFORM_ANDROID)
inline constexpr bool kDesktopFileAccess = false;
#else
inline constexpr bool kDesktopFileAccess = true;
#endif

/// Drag & drop payload identifiers.
inline constexpr const char* kPayloadEntity = "AGR_ENTITY";  ///< u64 Uuid
inline constexpr const char* kPayloadAsset = "AGR_ASSET";    ///< null-terminated "assets://..." URI

/// Tilemap painting (inspector palette + viewport). Painting applies to the primary
/// selection when it has a Tilemap, in edit mode only.
struct TilemapBrush {
    enum class Tool : u8 { Paint, Erase, Rect, Fill, Pick };
    bool active = false;
    Tool tool = Tool::Paint;
    i32 tile = 0;  ///< Frame of the tileset painted by Paint / Rect / Fill.
};

/// Terrain sculpting / painting (inspector settings + viewport), on the primary selection.
struct TerrainTool {
    bool active = false;
    terrain::BrushSettings settings;
};

/// State shared by every panel of the editor window.
struct EditorShared {
    Engine& engine;
    EditorContext& ctx;
    SdlPlatform* platform = nullptr;
    RenderPlugin* render = nullptr;
    TwoDPlugin* twod = nullptr;
    AudioPlugin* audio = nullptr;
    UIPlugin* ui = nullptr;
    AnimationPlugin* animation = nullptr;
    EditorFonts fonts;
    bool mobile = false;  ///< Touch interface (EditorOptions::mobile).
    TilemapBrush brush;
    TerrainTool terrainTool;
    std::vector<editor::OnionGhost> onionGhosts;  ///< Animation panel onion skinning (drawn by the viewport).

    rhi::Device* device() const { return render ? render->device() : nullptr; }
    Renderer* renderer() const { return render ? render->renderer() : nullptr; }
    AssetManager* assets() const { return render ? render->assets() : nullptr; }
    SpriteSheetLibrary* sheets() const { return render ? render->spriteSheets() : nullptr; }
    ModelLibrary* models() const { return render ? render->models() : nullptr; }
    MaterialLibrary* materials() const { return render ? render->materials() : nullptr; }
    ShaderLibrary* shaders() const { return render ? render->shaders() : nullptr; }
    PickAssets pickAssets() const { return {sheets(), models()}; }

    // --- status bar
    std::string status;
    f64 statusTime = 0.0;
    void notify(std::string message);

    // --- "unsaved changes" guard for destructive navigation (open / new scene, quit)
    std::function<void()> pendingAction;
    bool openUnsavedPopup = false;
    /// Runs `action` now, or after asking to save when the scene has unsaved changes.
    void runGuarded(std::function<void()> action);
    /// Like runGuarded, for every scene tab: each modified tab is shown and asked about in turn
    /// (saved or dropped, then closed), then `action` runs. Quit and close project use it.
    void runGuardedAllTabs(std::function<void()> action);
    bool anyTabDirty() const;
    /// Opens a scene in a tab (or shows its tab) and reports a failure in the status bar.
    void openSceneTab(const std::string& projectRelativePath);

    // --- requests between panels
    bool openSaveAsPopup = false;
    bool renameSelection = false;  ///< Hierarchy starts inline rename of the primary selection.
    bool focusViewport = false;
    bool showMixer = false;        ///< Audio mixer panel.
    bool showInput = false;        ///< Input actions panel.
    bool showLocalization = false; ///< Localization table panel.
    bool showAnimation = false;    ///< Animation timeline panel.
    bool showStateMachine = false; ///< State machine graph panel.
    bool showLogic = false;        ///< Visual logic editor.
    std::string openLogicRequest;  ///< .agrlogic to open in the visual logic editor.
    bool showShaderGraph = false;        ///< Visual shader editor.
    std::string resourcesDir;            ///< editor_resources (fonts, docs, templates, official packages).
    std::string openShaderGraphRequest;  ///< .agrshadergraph to open.
    bool showDocs = false;         ///< Integrated documentation.
    bool showPackages = false;     ///< Plugins and packages window.
    bool showProfiler = false;     ///< CPU profiler panel.
    bool showNetwork = false;      ///< Network profiler panel.
    bool showScriptDebugger = false;  ///< Lua debugger panel.
    bool showParticles = false;   ///< Particle effects panel.
    bool showSheetEditor = false;  ///< Sprite sheet editor.
    std::string openSheetRequest;  ///< .agrsheet to open in the sprite sheet editor.
    bool showPhysicsLayers = false;  ///< Collision layer names panel.
    bool showMobileBudget = false;   ///< Mobile performance budget panel.
    bool showProcGen = false;        ///< Procedural generation panel.
    bool showMcp = false;            ///< MCP server (AI clients) panel.
    bool showControlRig = false;     ///< Control rig panel.
    bool showGameplay = false;       ///< Game progression panel (variables, inventory, quests, dialogue).
    bool gridPaint = false;          ///< GridMap painting in the scene view (inspector toggle).
    bool gridErase = false;          ///< GridMap brush erases instead of placing.
    PhysicsLayers physicsLayers;     ///< Names of assets://physics_layers.json, refreshed by the inspector.
    std::string openDocRequest;    ///< Guide to show ("LOGIC.md"): contextual help.
    std::string assetFolder;       ///< Current folder of the asset browser, relative to assets://
    std::string inspectedAsset;    ///< Asset shown by the inspector when no entity is selected (.agrmat).
    std::string previewMaterial;   ///< Material the preview renders this frame (set by the inspector).
    // --- script editor
    bool showScriptEditor = false;
    std::string openScriptRequest;      ///< .lua to open in the script editor (asset browser, inspector).
    bool scriptDirty = false;
    // --- shader editor
    bool showShaderEditor = false;
    std::string openShaderRequest;      ///< .agrshader to open in the shader editor (asset browser, inspector).
    std::string shaderPreviewMaterial;  ///< Material of the shader editor's preview sphere this frame.
    bool shaderDirty = false;           ///< The shader editor has unsaved changes.
    std::function<void()> shaderPendingAction;  ///< Guarded action waiting for the shader editor's answer.

    // --- thumbnails (asset browser, inspector): kept loaded until releaseThumbnails()
    std::unordered_map<std::string, TextureAsset> thumbnails;
    /// Texture to display for an image URI (white while loading, checkerboard on error).
    ImTextureID thumbnail(const std::string& uri);
    void releaseThumbnails();
};

/// Image asset extensions the engine can import today.
bool isImageFile(const std::string& name);
bool isPrefabFile(const std::string& name);

} // namespace agr::editor
