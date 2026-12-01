// "Paramètres du projet" window (like Godot's Project Settings): the game's identity, startup scene,
// targets, display and mobile behavior, edited on a copy and written to project.agrproject on
// "Appliquer". Also the editor's own preferences (autosave), kept in editor_settings.json.
#include <algorithm>
#include <cstring>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"
#include "agr/render/GraphicsProfile.hpp"

namespace agr::editor {

namespace {

const char* modeLabel(ProjectMode m) {
    switch (m) {
        case ProjectMode::Mode2D: return "2D";
        case ProjectMode::Mode25D: return "2.5D";
        case ProjectMode::Mode3D: return "3D";
    }
    return "3D";
}

/// Problems that would make the game fail to start or the export to be refused.
std::vector<std::string> validate(const ProjectSettings& s, const std::vector<std::string>& scenes) {
    std::vector<std::string> out;
    if (s.name.empty()) out.push_back("Le nom du jeu est vide.");
    if (std::find(scenes.begin(), scenes.end(), s.startupScene) == scenes.end())
        out.push_back("La scène de démarrage « " + s.startupScene + " » n'existe pas.");
    if (!s.targetDesktop && !s.targetAndroid) out.push_back("Aucune plateforme cible.");
    const std::string& id = s.exportSettings.packageId;
    if (!id.empty()) {
        bool ok = id.find('.') != std::string::npos && id.front() != '.' && id.back() != '.';
        for (char c : id) ok &= (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_');
        if (!ok) out.push_back("Identifiant Android invalide (ex. com.studio.monjeu).");
    }
    if (s.exportSettings.version.empty()) out.push_back("La version est vide.");
    return out;
}

} // namespace

void ProjectSettingsPanel::draw(EditorShared& s) {
    if (!open || !s.ctx.hasProject()) {
        m_loaded = false;
        return;
    }
    if (!m_loaded) {  // edit a copy: "Annuler" leaves the project untouched
        m_edit = s.ctx.project().settings();
        m_autosaveMinutes = static_cast<float>(s.ctx.autosaveInterval() / 60.0);
        m_loaded = true;
    }
    ImGui::SetNextWindowSize({620, 560}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Paramètres du projet", &open)) {
        ImGui::End();
        return;
    }
    static const char* kSections[] = {"Application", "Affichage", "Mobile", "Éditeur"};
    ImGui::BeginChild("##sections", {150, -ImGui::GetFrameHeightWithSpacing() * 2.2f}, ImGuiChildFlags_Borders);
    ImGui::InputTextWithHint("##filter", "Filtrer...", &m_filter);
    for (int i = 0; i < 4; ++i)
        if (ImGui::Selectable(kSections[i], m_section == i)) m_section = i;
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##fields", {0, -ImGui::GetFrameHeightWithSpacing() * 2.2f}, ImGuiChildFlags_Borders);

    // A field is shown when no filter is typed or its label contains the filter (case-insensitive),
    // in which case every section is searched (like Godot's settings filter).
    auto visible = [&](const char* label, int section) {
        if (m_filter.empty()) return m_section == section;
        std::string a = label, b = m_filter;
        for (auto* t : {&a, &b})
            for (char& c : *t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return a.find(b) != std::string::npos;
    };
    ExportSettings& ex = m_edit.exportSettings;
    const float labelW = 190.0f;
    auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::SameLine(labelW);
        ImGui::SetNextItemWidth(-FLT_MIN);
    };

    if (visible("Nom du jeu", 0)) { label("Nom du jeu"); ImGui::InputText("##name", &m_edit.name); }
    if (visible("Organisation", 0)) { label("Organisation"); ImGui::InputText("##org", &ex.organization); }
    if (visible("Version", 0)) { label("Version"); ImGui::InputText("##version", &ex.version); }
    if (visible("Code de version", 0)) {
        label("Code de version");
        int code = static_cast<int>(ex.versionCode);
        if (ImGui::InputInt("##vcode", &code)) ex.versionCode = static_cast<u32>(std::max(1, code));
    }
    if (visible("Scène de démarrage", 0)) {
        label("Scène de démarrage");
        if (ImGui::BeginCombo("##startup", m_edit.startupScene.c_str())) {
            for (const std::string& sc : s.ctx.project().listScenes())
                if (ImGui::Selectable(sc.c_str(), sc == m_edit.startupScene)) m_edit.startupScene = sc;
            ImGui::EndCombo();
        }
    }
    if (visible("Mode du projet", 0)) {
        label("Mode du projet");
        if (ImGui::BeginCombo("##mode", modeLabel(m_edit.mode))) {
            for (ProjectMode m : {ProjectMode::Mode2D, ProjectMode::Mode25D, ProjectMode::Mode3D})
                if (ImGui::Selectable(modeLabel(m), m == m_edit.mode)) m_edit.mode = m;
            ImGui::EndCombo();
        }
    }
    if (visible("Cibles", 0)) {
        label("Cibles");
        ImGui::Checkbox("PC", &m_edit.targetDesktop);
        ImGui::SameLine();
        ImGui::Checkbox("Android", &m_edit.targetAndroid);
    }

    if (visible("Profil graphique", 1)) {
        label("Profil graphique");
        if (ImGui::BeginCombo("##profile", m_edit.graphicsProfile.c_str())) {
            if (ImGui::Selectable("auto", m_edit.graphicsProfile == "auto")) m_edit.graphicsProfile = "auto";
            for (int t = 0; t <= static_cast<int>(GraphicsTier::Ultra); ++t) {
                const char* name = graphicsProfile(static_cast<GraphicsTier>(t)).name;
                if (ImGui::Selectable(name, m_edit.graphicsProfile == name)) m_edit.graphicsProfile = name;
            }
            ImGui::EndCombo();
        }
    }
    if (visible("Images par seconde (0 = écran)", 1)) {
        label("Images par seconde (0 = écran)");
        int fps = static_cast<int>(ex.targetFps);
        if (ImGui::InputInt("##fps", &fps, 10)) ex.targetFps = static_cast<u32>(std::clamp(fps, 0, 480));
    }
    if (visible("Orientation", 1)) {
        label("Orientation");
        static const char* kOrient[] = {"Paysage", "Portrait", "Capteur (les deux)"};
        int o = static_cast<int>(ex.orientation);
        if (ImGui::Combo("##orient", &o, kOrient, 3)) ex.orientation = static_cast<ScreenOrientation>(o);
    }
    if (visible("Couleur de l'écran de démarrage", 1)) { label("Couleur de l'écran de démarrage"); ImGui::ColorEdit3("##splashc", &ex.splashColor.x); }
    if (visible("Durée de l'écran de démarrage", 1)) { label("Durée de l'écran de démarrage"); ImGui::SliderFloat("##splashs", &ex.splashSeconds, 0.0f, 5.0f, "%.1f s"); }

    if (visible("Identifiant Android", 2)) { label("Identifiant Android"); ImGui::InputTextWithHint("##pkg", "auto (organisation + nom)", &ex.packageId); }
    if (visible("Écran toujours allumé", 2)) { label("Écran toujours allumé"); ImGui::Checkbox("##screenon", &ex.keepScreenOn); }
    if (visible("Retour quitte le jeu", 2)) { label("Retour quitte le jeu"); ImGui::Checkbox("##back", &ex.backQuits); }
    if (visible("Vibration", 2)) { label("Vibration"); ImGui::Checkbox("##vib", &ex.vibration); }
    if (visible("Réseau (Internet)", 2)) { label("Réseau (Internet)"); ImGui::Checkbox("##net", &ex.network); }
    if (visible("Microphone", 2)) { label("Microphone"); ImGui::Checkbox("##mic", &ex.microphone); }
    if (visible("SDK minimum", 2)) {
        label("SDK minimum");
        int v = static_cast<int>(ex.minSdk);
        if (ImGui::InputInt("##minsdk", &v)) ex.minSdk = static_cast<u32>(std::clamp(v, 26, static_cast<int>(ex.targetSdk)));
    }

    if (visible("Sauvegarde automatique (minutes, 0 = désactivée)", 3)) {
        label("Sauvegarde automatique (min)");
        ImGui::SliderFloat("##autosave", &m_autosaveMinutes, 0.0f, 15.0f, m_autosaveMinutes <= 0.0f ? "désactivée" : "%.1f min");
        ImGui::TextDisabled("Copies dans .agr/autosave, proposées après un arrêt brutal.");
    }
    ImGui::EndChild();

    const auto problems = validate(m_edit, s.ctx.project().listScenes());
    if (!problems.empty()) ImGui::TextColored(palette::toVec4(palette::kWarning), "%s", problems.front().c_str());
    else ImGui::TextDisabled("Enregistré dans project.agrproject");
    ImGui::BeginDisabled(!problems.empty());
    const bool apply = ImGui::Button("Appliquer", {120, 0});
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Annuler", {120, 0})) open = false;
    ImGui::End();

    if (apply) {
        if (Status st = applyTo(s, m_edit, m_autosaveMinutes * 60.0f); st) {
            s.notify("Paramètres du projet enregistrés");
            autosaveChanged = true;
            open = false;
        } else {
            s.notify("Enregistrement impossible : " + st.error().message);
        }
    }
    if (!open) m_loaded = false;
}

Status ProjectSettingsPanel::applyTo(EditorShared& s, const ProjectSettings& edited, float autosaveSeconds) {
    if (const auto problems = validate(edited, s.ctx.project().listScenes()); !problems.empty())
        return makeError(Error::Code::InvalidArgument, problems.front());
    ProjectSettings& target = s.ctx.project().settings();
    const ProjectSettings previous = target;
    target = edited;
    target.exportPresets = previous.exportPresets;  // edited by the export window meanwhile
    target.plugins = previous.plugins;
    if (Status st = s.ctx.project().save(); !st) {
        target = previous;
        return st;
    }
    s.ctx.setAutosaveInterval(std::max(0.0f, autosaveSeconds));
    if (edited.mode != previous.mode) s.ctx.camera().mode2D = edited.mode == ProjectMode::Mode2D;
    return {};
}

} // namespace agr::editor
