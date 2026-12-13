// "Control rig" panel: motion-driven leg rig of the selected character (ControlRig3D.hpp):
// one-click setup from the bone names, presets, live state and a gait chart while playing,
// spring bones on a chain.
#include <imgui.h>

#include <cmath>

#include "agr/animation/ControlRig3D.hpp"
#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"
#include "agr/scene/Components.hpp"

namespace agr::editor {

namespace {

struct RigPreset {
    const char* name;
    const char* tip;
    float contactHeight, contactSpeed, releaseTime, maxLockStretch, pelvisSmoothing, footSmoothing, leanAmount, bankAmount, maxLean;
};

constexpr RigPreset kPresets[] = {
    {"Marche réaliste", "Humain qui marche : pieds bien plantés, bassin souple, légère inclinaison.", 0.05f, 0.6f, 0.12f, 0.25f, 0.08f, 0.05f, 0.035f, 0.05f, 0.3f},
    {"Course", "Appuis courts et rapides, plus d'inclinaison dans les accélérations et les virages.", 0.07f, 1.2f, 0.06f, 0.35f, 0.05f, 0.03f, 0.05f, 0.08f, 0.45f},
    {"Créature lourde", "Appuis longs et lourds (ogre, golem, mécha) : peu de glisse tolérée, bassin lent.", 0.06f, 0.45f, 0.2f, 0.4f, 0.15f, 0.08f, 0.02f, 0.03f, 0.2f},
    {"Stylisé / cartoon", "Réactions vives et exagérées : forte inclinaison, ressorts rapides.", 0.06f, 0.8f, 0.08f, 0.3f, 0.04f, 0.03f, 0.08f, 0.12f, 0.6f},
};

void applyPreset(ControlRig3DComponent& r, const RigPreset& p) {
    r.contactHeight = p.contactHeight, r.contactSpeed = p.contactSpeed, r.releaseTime = p.releaseTime, r.maxLockStretch = p.maxLockStretch;
    r.pelvisSmoothing = p.pelvisSmoothing, r.footSmoothing = p.footSmoothing;
    r.leanAmount = p.leanAmount, r.bankAmount = p.bankAmount, r.maxLean = p.maxLean;
}

void footRow(const char* label, const ControlRigFootState& f) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::TextColored(palette::toVec4(f.contact ? palette::kSuccess : palette::kTextMuted), f.contact ? "posé" : "en l'air");
    ImGui::TableNextColumn();
    ImGui::ProgressBar(f.lockWeight, {-FLT_MIN, 0}, "");
    ImGui::TableNextColumn();
    ImGui::Text("%.1f cm", static_cast<double>(f.lift * 100.0f));
    ImGui::TableNextColumn();
    ImGui::Text("%.2f m/s", static_cast<double>(f.speed));
    ImGui::TableNextColumn();
    ImGui::Text("%+.1f cm", static_cast<double>(f.groundOffset * 100.0f));
    ImGui::TableNextColumn();
    ImGui::Text("%u", f.steps);
}

} // namespace

void ControlRigPanel::draw(EditorShared& s) {
    if (!s.showControlRig || !s.ctx.hasProject()) return;
    ImGui::SetNextWindowSize({440, 470}, ImGuiCond_FirstUseEver);
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x - 360.0f - 450.0f, vp->WorkPos.y + 70.0f}, ImGuiCond_FirstUseEver);
    }
    if (!ImGui::Begin("Control rig", &s.showControlRig)) {
        ImGui::End();
        return;
    }
    Scene& scene = s.ctx.scene();
    const Uuid id = s.ctx.selection().primary();
    ecs::Entity e = id.isNull() ? ecs::Entity{} : scene.findByUuid(id);
    if (e.isNull()) {
        ImGui::TextWrapped("Sélectionne la racine d'un personnage 3D (l'entité qui se déplace, avec l'Animator), ou un os pour y ajouter un os à ressort.");
        ImGui::End();
        return;
    }
    const bool editMode = s.ctx.playState() == PlayState::Edit;
    auto* rig = scene.registry().tryGet<ControlRig3DComponent>(e);
    const std::string& name = scene.registry().get<NameComponent>(e).name;
    if (!rig) {
        ImGui::TextWrapped("« %s » n'a pas de control rig.", name.c_str());
        ImGui::TextWrapped("Le rig lit le mouvement des pieds dans l'animation : un pied lent et bas est planté dans le monde (il ne glisse plus), "
                           "les pieds se posent sur le vrai sol (terrain, escaliers, pentes), le bassin descend quand il le faut et le corps "
                           "s'incline dans les accélérations et les virages.");
        ImGui::BeginDisabled(!editMode);
        if (ImGui::Button("Ajouter et configurer automatiquement", {-FLT_MIN, 32})) {
            ControlRig3DComponent fresh;
            const bool ok = autoConfigureControlRig(scene, e, fresh, &m_report);
            scene.registry().emplace<ControlRig3DComponent>(e) = fresh;
            s.ctx.commit("Add Control Rig");
            if (!ok) m_report += "Configuration incomplète.";
        }
        ImGui::Separator();
        ImGui::TextWrapped("Os à ressort (queue, cheveux, cape, antennes) : sélectionne le premier os de la chaîne.");
        if (!scene.registry().tryGet<SpringBone3DComponent>(e) && ImGui::Button("Ajouter un os à ressort ici", {-FLT_MIN, 0})) {
            scene.registry().emplace<SpringBone3DComponent>(e);
            s.ctx.commit("Add Spring Bone");
        }
        ImGui::EndDisabled();
        if (!m_report.empty()) ImGui::TextWrapped("%s", m_report.c_str());
        ImGui::End();
        return;
    }
    // ---- Setup
    ImGui::BeginDisabled(!editMode);
    if (ImGui::Button("Reconfigurer depuis les noms des os")) {
        autoConfigureControlRig(scene, e, *rig, &m_report);
        s.ctx.commit("Configure Control Rig");
    }
    ImGui::SameLine();
    if (ImGui::Button("Préréglage...")) ImGui::OpenPopup("##rigPresets");
    if (ImGui::BeginPopup("##rigPresets")) {
        for (const RigPreset& p : kPresets) {
            if (ImGui::Selectable(p.name)) {
                applyPreset(*rig, p);
                s.ctx.commit("Control Rig Preset");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.tip);
        }
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    if (!m_report.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", m_report.c_str());
        ImGui::PopTextWrapPos();
    }
    // Rig sanity: missing bones are said plainly.
    auto boneName = [&](ecs::Entity b) -> const char* {
        if (!scene.valid(b)) return "(aucun)";
        return scene.registry().get<NameComponent>(b).name.c_str();
    };
    if (ImGui::BeginTable("##bones", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        auto row = [&](const char* label, ecs::Entity b, bool required) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            ImGui::TableNextColumn();
            if (!scene.valid(b) && required) ImGui::TextColored(palette::toVec4(palette::kError), "manquant : choisis-le dans l'inspecteur");
            else ImGui::TextUnformatted(boneName(b));
        };
        row("Bassin", rig->pelvis, false);
        row("Cuisse gauche", rig->leftThigh, true);
        row("Cuisse droite", rig->rightThigh, true);
        row("Genou gauche", rig->leftKnee, false);
        row("Genou droit", rig->rightKnee, false);
        row("Cheville gauche", rig->leftAnkle, false);
        row("Cheville droite", rig->rightAnkle, false);
        row("Colonne", rig->spine, false);
        ImGui::EndTable();
    }
    ImGui::Checkbox("Activé", &rig->enabled);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0f);
    ImGui::SliderFloat("Poids", &rig->weight, 0.0f, 1.0f);
    if (ImGui::IsItemDeactivatedAfterEdit() && editMode) s.ctx.commit("Control Rig Weight");
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("Tous les réglages fins sont dans l'inspecteur (ControlRig3D).");
    ImGui::PopTextWrapPos();

    // ---- Live state
    ImGui::SeparatorText("État en direct");
    const ControlRigState& st = rig->state;
    if (!st.initialized) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Lance le jeu (F5) : l'état des pieds, du bassin et de l'inclinaison s'affiche ici.");
        ImGui::PopTextWrapPos();
    } else {
        if (ImGui::BeginTable("##feet", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            for (const char* h : {"Pied", "Appui", "Verrou", "Levée", "Vitesse", "Sol", "Pas"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            footRow("Gauche", st.left);
            footRow("Droit", st.right);
            ImGui::EndTable();
        }
        const float speed = std::sqrt(st.velocity.x * st.velocity.x + st.velocity.z * st.velocity.z);
        ImGui::Text("Vitesse %.2f m/s   Bassin %+.1f cm   Inclinaison %.1f°", static_cast<double>(speed), static_cast<double>(st.pelvisOffset * 100.0f),
                    static_cast<double>(math::length(st.lean) * 57.29578f));
        // Gait chart: contact of each foot over the last seconds (like a motion-capture report).
        const u64 key = (static_cast<u64>(e.version) << 32) | e.index;
        if (key != m_entityKey) {
            m_entityKey = key;
            std::fill(std::begin(m_contactL), std::end(m_contactL), 0.0f);
            std::fill(std::begin(m_contactR), std::end(m_contactR), 0.0f);
            std::fill(std::begin(m_pelvis), std::end(m_pelvis), 0.0f);
        }
        if (s.ctx.playState() == PlayState::Playing) {
            m_contactL[m_head] = st.left.lockWeight;
            m_contactR[m_head] = st.right.lockWeight;
            m_pelvis[m_head] = st.pelvisOffset;
            m_head = (m_head + 1) % kHistory;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, rowH = 14.0f;
        const float h = rowH * 2.0f + 40.0f;
        dl->AddRectFilled(p0, {p0.x + w, p0.y + h}, palette::kGraphite900, 4.0f);
        for (int i = 0; i < kHistory; ++i) {
            const int k = (m_head + i) % kHistory;
            const float x0 = p0.x + w * static_cast<float>(i) / kHistory, x1 = p0.x + w * static_cast<float>(i + 1) / kHistory;
            auto bar = [&](float v, float y, ImU32 c) {
                if (v > 0.02f) dl->AddRectFilled({x0, y}, {x1, y + rowH - 2.0f}, (c & 0x00FFFFFFu) | (static_cast<u32>(60 + 195 * v) << 24));
            };
            bar(m_contactL[k], p0.y + 4.0f, palette::kAxisX);
            bar(m_contactR[k], p0.y + 4.0f + rowH, palette::kAxisZ);
        }
        // Pelvis curve (±20 cm).
        const float base = p0.y + rowH * 2.0f + 22.0f;
        for (int i = 1; i < kHistory; ++i) {
            const int a = (m_head + i - 1) % kHistory, b = (m_head + i) % kHistory;
            auto y = [&](float v) { return base - std::clamp(v / 0.2f, -1.0f, 1.0f) * 14.0f; };
            dl->AddLine({p0.x + w * static_cast<float>(i - 1) / kHistory, y(m_pelvis[a])}, {p0.x + w * static_cast<float>(i) / kHistory, y(m_pelvis[b])},
                        palette::kAmber, 1.5f);
        }
        dl->AddText({p0.x + 6.0f, p0.y + 3.0f}, palette::kText, "G");
        dl->AddText({p0.x + 6.0f, p0.y + 3.0f + rowH}, palette::kText, "D");
        ImGui::Dummy({w, h});
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Rouge / bleu : pied gauche / droit planté. Orange : hauteur du bassin (4 dernières secondes).");
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

} // namespace agr::editor
