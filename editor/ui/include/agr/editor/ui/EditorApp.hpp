#pragma once
#include <functional>
#include <span>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "agr/editor/ui/ImGuiRenderer.hpp"
#include "agr/editor/ui/Panels.hpp"
#include "agr/runtime/Application.hpp"

namespace agr::editor {

struct EditorOptions {
    std::string resourcesDir;    ///< fonts/ and templates/ (copied next to the executable)
    std::string projectPath;     ///< Open this project at startup (otherwise: project hub)
    std::string smokeTestDir;    ///< Non-empty: run the scripted end-to-end test in this folder
    std::string galleryDir;      ///< Non-empty: play every game template and capture its game view here, then quit
    std::string hubScreenshot;
    std::string mobileTestDir;   ///< Non-empty: scripted test of the touch interface (implies mobile)
    std::string screenshot;      ///< Non-empty: capture the window at frame 40 and quit
    bool mcp = false;            ///< Start the MCP server (AI clients) with the editor
    int mcpPort = 0;             ///< Non-zero: MCP server port (default: the saved preference, 8765)
    bool mobile = false;         ///< Touch interface: layout, sizes, gestures, frame-rate saving (Android: always)   ///< Non-empty: capture the project hub to this PNG and quit
};

/// The AGR editor application: project hub, docked panels, menus, toolbar,
/// shortcuts, and the frame structure (scene view render target, then UI).
/// Items of the Create menu (nullptr label = separator); also offered by the command palette.
std::span<const std::pair<const char*, CreateKind>> createMenuItems();

class EditorApp final : public Application {
public:
    EditorApp(SdlPlatform* platform, EditorOptions options);
    ~EditorApp() override;

    Status onStart(Engine& engine) override;
    void onUpdate(Engine& engine, const FrameTime& time) override;
    void onRender(Engine& engine, const FrameTime& time) override;
    void onShutdown(Engine& engine) override;
    int exitCode() const { return m_exitCode; }

private:
    /// A script stopped in the debugger: runs a small event / UI loop until the user resumes.
    ScriptDebugAction onScriptBreak(const ScriptBreak& b);
    void drawHub();
    void drawEditor(const FrameTime& time);
    void drawMenuBar();
    void drawToolbar(float height);
    void drawStatusBar(float height);
    void drawModals();
    /// Scene tabs under the toolbar (click: show, middle click / x: close, +: new scene).
    void drawSceneTabs(float y, float height);
    /// Closes a scene tab, asking to save it first when it has unsaved changes.
    void closeSceneTab(usize index);
    void drawRecoveryModal();
    /// History panel (undo states) and command palette (EditorCommands.cpp).
    void drawHistory();
    void drawCommandPalette();
    struct Command {
        std::string label;
        std::function<void()> run;
    };
    std::vector<Command> buildCommands();
    void handleShortcuts();
    void buildDefaultLayout(unsigned int dockspace);
    Status openProject(const std::string& path);
    void createProject();
    void startPlay();
    void stopPlay();
    void saveOrSaveAs();
    void updateWindowTitle();
    void loadSettings();
    void saveSettings();
    void captureNextFrame(std::string path) { m_capturePath = std::move(path); }
    void smokeTest(const FrameTime& time);
    void templateGallery();
    void mobileTest();
    void throttleFrameRate();
    void check(bool condition, const char* what);
    void pushMouse(u32 sdlEventType, ImVec2 pos);
    void pushKey(u32 sdlKey, u32 scancode, u16 mod, bool down);

    SdlPlatform* m_platform;
    EditorOptions m_options;
    Engine* m_engine = nullptr;
    std::unique_ptr<EditorContext> m_ctx;
    std::unique_ptr<EditorShared> m_shared;
    std::unique_ptr<ImGuiRenderer> m_imgui;
    HierarchyPanel m_hierarchy;
    InspectorPanel m_inspector;
    ViewportPanel m_viewport;
    MaterialPreview m_materialPreview;
    MaterialPreview m_shaderPreview;  // sphere of the shader editor
    TouchSupport m_touch;
    f64 m_lastActivity = 0.0;  // seconds (ImGui time) of the last input: mobile frame-rate saving
    ShaderEditorPanel m_shaderEditor;
    ScriptEditorPanel m_scriptEditor;
    AssetBrowserPanel m_assets;
    ConsolePanel m_console;
    StatsPanel m_stats;
    MixerPanel m_mixer;
    InputPanel m_inputPanel;
    LocalizationPanel m_localizationPanel;
    AnimationPanel m_animation;
    StateMachinePanel m_stateMachine;
    LogicPanel m_logic;
    ShaderGraphPanel m_shaderGraph;
    DocsPanel m_docs;
    PackagesPanel m_packages;
    ProfilerPanel m_profiler;
    NetworkPanel m_network;
    ScriptDebuggerPanel m_scriptDebugger;
    ParticlePanel m_particles;
    SpriteSheetPanel m_sheetEditor;
    ScriptEngine* m_debuggedScripts = nullptr;  ///< Engine the break handler is installed on.
    bool m_stopAfterBreak = false;
    int m_debugBreaks = 0;  ///< Breaks resumed automatically (smoke test).
    PhysicsLayersPanel m_physicsLayers;
    ExportPanel m_export;
    ProjectSettingsPanel m_projectSettings;
    MobileBudgetPanel m_mobileBudget;
    ProcGenPanel m_procGen;
    ControlRigPanel m_controlRig;
    GameplayPanel m_gameplay;
    McpPanel m_mcp;
    /// Screenshots asked by an MCP client, taken after the frame they need has been rendered.
    struct McpShot {
        McpScreenshot request;
        std::function<void(Result<std::string>)> done;
    };
    std::vector<McpShot> m_mcpShots;
    std::vector<std::function<bool(f64)>> m_mcpFrameSteps;  ///< Timed MCP actions (held keys).
    void setupMcp();
    void takeMcpShots(rhi::Device& device, u32 width, u32 height);
    std::vector<EditorContext::Recovery> m_recoveries;  ///< Autosaved scenes found when the project opened.
    bool m_openRecoveryPopup = false;
    f64 m_autosaveSeconds = 60.0;
    usize m_tabsShownActive = static_cast<usize>(-1);  ///< Active tab when the tab bar was last drawn.  ///< Editor preference (editor_prefs.json).
    RecentProjects m_recent;
    std::string m_settingsDir, m_iniPath;
    bool m_layoutBuilt = false;
    ImVec2 m_layoutSize{0.0f, 0.0f};  ///< Mobile: usable size the layout was built for.
    bool m_resetLayout = false;
    bool m_showDemo = false;
    bool m_showHistory = false;
    bool m_paletteOpen = false, m_paletteFocus = false;
    std::string m_paletteQuery;
    int m_paletteSelected = 0;
    std::vector<Command> m_paletteCommands;
    bool m_gameViewBeforePlay = false;
    bool m_closeProjectRequested = false;
    std::string m_title;
    std::string m_capturePath;

    // project hub
    struct Wizard {
        ProjectMode mode = ProjectMode::Mode3D;
        SceneTemplate tmpl = SceneTemplate::Empty3D;
        std::string name = "Mon Jeu";
        std::string location;
        bool desktop = true;
        bool android = false;
        std::string error;
    } m_wizard;
    std::mutex m_dialogMutex;
    std::string m_dialogFolder;   // result of the native folder dialog
    int m_dialogTarget = 0;       // 1 = wizard location, 2 = open project

    // modals
    std::string m_saveAsName;
    bool m_runPendingAfterSaveAs = false;

    // smoke test
    int m_exitCode = 0;
    u64 m_frame = 0;
    std::vector<std::string> m_failures;
    ImVec2 m_smokeClick{};
    float m_smokeHeroX = 0.0f;
    float m_smokeHeroY = 0.0f;
    math::Vec2 m_smokeUiPos{};
    std::string m_smokePrefab;
    usize m_smokeTabs = 0;
    Uuid m_smokeDeleted;
    std::string m_smokeMcpPng;  ///< Base64 PNG answered to the MCP screenshot call of the smoke test.
};

} // namespace agr::editor
