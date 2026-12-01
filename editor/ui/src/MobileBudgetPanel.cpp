// "Budget mobile" panel: the scene's cost against a mid-range phone (MobileBudget.hpp), refreshed
// every second while visible, each overrun with its fix and a button to select the culprit.
#include <imgui.h>

#include "agr/editor/MobileBudget.hpp"
#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"

namespace agr::editor {

void MobileBudgetPanel::draw(EditorShared& s) {
    if (!s.showMobileBudget || !s.ctx.hasProject()) return;
    ImGui::SetNextWindowSize({520, 520}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Budget mobile", &s.showMobileBudget)) {
        ImGui::End();
        return;
    }
    const double now = ImGui::GetTime();
    if (!m_report || now - m_lastRefresh > 1.0) refresh(s), m_lastRefresh = now;
    const MobileBudgetReport& r = *m_report;
    const ImU32 color = r.score >= 80 ? palette::kSuccess : r.score >= 50 ? palette::kWarning : palette::kError;
    ImGui::Text("Score mobile : %d / 100", r.score);
    ImGui::SameLine();
    ImGui::TextDisabled("(téléphone milieu de gamme, 60 images/s)");
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, palette::toVec4(color));
    ImGui::ProgressBar(static_cast<float>(r.score) / 100.0f, {-FLT_MIN, 0}, "");
    ImGui::PopStyleColor();
    if (ImGui::BeginTable("##metrics", 3, ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, 170.0f);
        ImGui::TableSetupColumn("bar", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("unit", ImGuiTableColumnFlags_WidthFixed, 30.0f);
        for (const MobileBudgetMetric& m : r.metrics) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(m.name.c_str());
            ImGui::TableNextColumn();
            if (!m.measured) {
                ImGui::TextDisabled("(après une image rendue)");
            } else {
                const float f = m.budget > 0.0 ? static_cast<float>(m.value / m.budget) : 0.0f;
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, palette::toVec4(f <= 0.8f ? palette::kSuccess : f <= 1.0f ? palette::kWarning : palette::kError));
                char text[64];
                std::snprintf(text, sizeof(text), m.unit.empty() ? "%.0f / %.0f" : "%.1f / %.0f", m.value, m.budget);
                ImGui::ProgressBar(std::min(f, 1.0f), {-FLT_MIN, 0}, text);
                ImGui::PopStyleColor();
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", m.unit.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::SeparatorText(r.issues.empty() ? "Aucun dépassement" : ("À corriger (" + std::to_string(r.issues.size()) + ")").c_str());
    for (usize i = 0; i < r.issues.size(); ++i) {
        const MobileBudgetIssue& is = r.issues[i];
        ImGui::PushID(static_cast<int>(i));
        const ImU32 c = is.severity == MobileBudgetIssue::Severity::Critical ? palette::kError
                        : is.severity == MobileBudgetIssue::Severity::Warning ? palette::kWarning
                                                                              : palette::kTextMuted;
        ImGui::TextColored(palette::toVec4(c), "[%s]", is.category.c_str());
        ImGui::SameLine();
        ImGui::TextWrapped("%s", is.message.c_str());
        ImGui::Indent();
        ImGui::TextDisabled("%s", is.advice.c_str());
        if (!is.entity.isNull() && ImGui::SmallButton("Sélectionner")) {
            s.ctx.selection().set(is.entity);
            s.ctx.focusSelection();
        }
        if (!is.asset.empty() && ImGui::SmallButton("Inspecter l'image")) s.inspectedAsset = is.asset;
        ImGui::Unindent();
        ImGui::PopID();
    }
    ImGui::End();
}

void MobileBudgetPanel::refresh(EditorShared& s) {
    const RenderStats* stats = s.renderer() ? &s.renderer()->stats() : nullptr;
    m_report = analyzeMobileBudget(s.ctx.scene(), s.ctx.project(), stats);
}

} // namespace agr::editor
