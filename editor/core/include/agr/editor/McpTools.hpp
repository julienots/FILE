#pragma once
// The editor's MCP tools: what an AI client can do in AGR Editor (scene, entities, components
// through reflection, assets and scripts, play mode, console, screenshots, undo, procedural
// generation, control rig, Lua API reference). Every change is one undo step named "IA : ...".

#include <filesystem>
#include <functional>
#include <string>

#include "agr/core/Result.hpp"
#include "agr/editor/McpServer.hpp"

namespace agr::editor {

class EditorContext;

struct McpScreenshot {
    u32 maxSize = 1280;      ///< Longest side of the returned image (pixels).
    u32 waitFrames = 1;      ///< Frames rendered before the capture (lets changes show up).
    bool sceneViewOnly = true;
};

/// What only the editor application can do (the window, the project hub).
struct McpEditorHooks {
    std::function<EditorContext*()> context;  ///< Current editing session (nullptr: none)
    std::function<Status(const std::string& folder)> openProject;
    std::function<void(const McpScreenshot&, std::function<void(Result<std::string> png)>)> screenshot;
    std::function<void()> play, stop;         ///< Editor play / stop (defaults to the context's)
    /// Runs `step(seconds)` once per editor frame until it returns false (timed actions:
    /// held keys). Absent: tools that need time answer with an error.
    std::function<void(std::function<bool(f64 seconds)> step)> everyFrame;
    std::filesystem::path templateAssets;     ///< editor_resources/templates/assets (create_project)
    std::string editorVersion;
};

/// Guidance sent to the client at connection (how to use the tools well).
std::string mcpInstructions();

/// Registers every editor tool on `server`.
void registerEditorTools(mcp::Server& server, McpEditorHooks hooks);

} // namespace agr::editor
