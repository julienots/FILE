#include "agr/editor/ui/EditorShared.hpp"

#include "agr/scene/Prefab.hpp"

#include "agr/editor/ui/ImGuiRenderer.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace agr::editor {

void EditorShared::notify(std::string message) {
    AGR_LOG_INFO("Editor", "{}", message);
    status = std::move(message);
    statusTime = ImGui::GetTime();
}

bool EditorShared::anyTabDirty() const {
    for (const auto& t : ctx.sceneTabs())
        if (t.dirty) return true;
    return false;
}

void EditorShared::runGuardedAllTabs(std::function<void()> action) {
    const auto tabs = ctx.sceneTabs();
    usize dirtyTab = tabs.size();
    if (ctx.activeTab() < tabs.size() && tabs[ctx.activeTab()].dirty) dirtyTab = ctx.activeTab();
    for (usize i = 0; i < tabs.size() && dirtyTab == tabs.size(); ++i)
        if (tabs[i].dirty) dirtyTab = i;
    if (dirtyTab == tabs.size()) {
        runGuarded(std::move(action));  // still asks the shader editor
        return;
    }
    if (Status st = ctx.switchTab(dirtyTab); !st) {
        notify(st.error().message);
        return;
    }
    runGuarded([this, action = std::move(action)]() mutable {
        (void)ctx.closeTab(ctx.activeTab());  // saved or dropped: done with this tab
        runGuardedAllTabs(std::move(action));
    });
}

void EditorShared::openSceneTab(const std::string& path) {
    if (Status st = ctx.openSceneInNewTab(path); !st) notify("Ouverture impossible : " + st.error().message);
}

void EditorShared::runGuarded(std::function<void()> action) {
    if (shaderDirty) {  // the shader editor asks first, then runs the guard again
        shaderPendingAction = std::move(action);
        return;
    }
    if (ctx.dirty()) {
        pendingAction = std::move(action);
        openUnsavedPopup = true;
    } else {
        action();
    }
}

ImTextureID EditorShared::thumbnail(const std::string& uri) {
    AssetManager* am = assets();
    if (!am) return ImTextureID_Invalid;
    auto it = thumbnails.find(uri);
    if (it == thumbnails.end()) {
        // Linear (non-sRGB) format: the UI shader outputs sampled values unchanged.
        it = thumbnails.emplace(uri, am->loadTexture(uri, {.srgb = false})).first;
    }
    return ImGuiRenderer::toImTexture(am->gpuTexture(it->second));
}

void EditorShared::releaseThumbnails() {
    if (AssetManager* am = assets())
        for (auto& [uri, asset] : thumbnails) am->release(asset);
    thumbnails.clear();
}

bool isImageFile(const std::string& name) {
    std::string ext = std::filesystem::path(name).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".psd" ||
           ext == ".gif" || ext == ".hdr" || ext == ".webp" || ext == ".svg";
}

bool isPrefabFile(const std::string& name) { return std::filesystem::path(name).extension() == prefab::kExtension; }

} // namespace agr::editor
