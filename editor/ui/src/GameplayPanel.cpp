// "Progression du jeu" panel: the GameplayState shared by the scripts (agr.vars, agr.inventory,
// agr.quests, agr.dialogue), live while the game runs. Loads the data files, edits variables,
// gives and removes items, drives quests and plays dialogues by hand to test them.
#include <imgui.h>

#include <algorithm>
#include <cstdio>

#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/runtime/GameplayState.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/script/ScriptPlugin.hpp"

namespace agr::editor {

namespace {

ImVec4 questColor(QuestState st) {
    switch (st) {
    case QuestState::Active: return palette::toVec4(palette::kAmber);
    case QuestState::Completed: return palette::toVec4(palette::kSuccess);
    case QuestState::Failed: return palette::toVec4(palette::kError);
    case QuestState::Available: return palette::toVec4(palette::kText);
    case QuestState::Locked: break;
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
}

const char* questStateFr(QuestState st) {
    switch (st) {
    case QuestState::Locked: return "verrouillée";
    case QuestState::Available: return "disponible";
    case QuestState::Active: return "en cours";
    case QuestState::Completed: return "terminée";
    case QuestState::Failed: return "échouée";
    }
    return "";
}

} // namespace

GameplayState* GameplayPanel::state(EditorShared& s) {
    auto* sp = s.ctx.engine().service<ScriptPlugin>();
    return sp && sp->scripts() ? &sp->scripts()->gameplay() : nullptr;
}

void GameplayPanel::load(EditorShared& s, GameplayState& g, int kind) {
    VirtualFileSystem& vfs = s.ctx.engine().vfs();
    const std::string uri = kind == 0 ? m_itemsUri : kind == 1 ? m_questsUri : m_dialogueUri;
    auto text = vfs.readText(uri);
    if (!text) {
        m_status = "Lecture impossible : " + text.error().message;
        m_statusError = true;
        return;
    }
    Status st = kind == 0 ? g.loadItems(text.value()) : kind == 1 ? g.loadQuests(text.value()) : g.loadDialogue(m_dialogueName, text.value());
    m_statusError = !st;
    if (!st) m_status = st.error().message;
    else if (kind == 0) m_status = std::to_string(g.items().size()) + " objets chargés";
    else if (kind == 1) m_status = std::to_string(g.questDatabase().quests().size()) + " quêtes chargées";
    else m_status = std::string("Dialogue \"") + m_dialogueName + "\" chargé";
}

void GameplayPanel::draw(EditorShared& s) {
    if (!s.showGameplay || !s.ctx.hasProject()) return;
    ImGui::SetNextWindowSize({460, 520}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Progression du jeu", &s.showGameplay)) {
        ImGui::End();
        return;
    }
    GameplayState* gp = state(s);
    if (!gp) {
        ImGui::TextWrapped("Les scripts ne sont pas activés : la progression (variables, inventaire, quêtes, dialogues) vit dans le moteur de scripts.");
        ImGui::End();
        return;
    }
    GameplayState& g = *gp;
    ImGui::TextDisabled("Partagée par les scripts : agr.vars, agr.inventory, agr.quests, agr.dialogue.");
    if (ImGui::Button("Nouvelle partie")) {
        g.reset();
        m_status = "Progression remise à zéro (objets, quêtes et dialogues restent chargés)";
        m_statusError = false;
    }
    ImGui::SameLine();
    if (ImGui::Button("Copier l'instantané JSON")) ImGui::SetClipboardText(g.toJson().dump(2).c_str());
    if (!m_status.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(m_statusError ? palette::kError : palette::kSuccess));
        ImGui::TextWrapped("%s", m_status.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Separator();

    if (ImGui::BeginTabBar("##gameplay")) {
        // ------------------------------------------------------------------ variables
        if (ImGui::BeginTabItem("Variables", nullptr, selectTab == 0 ? ImGuiTabItemFlags_SetSelected : 0)) {
            ImGui::SetNextItemWidth(150);
            ImGui::InputTextWithHint("##vn", "nom", m_varName, sizeof m_varName);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(150);
            ImGui::InputTextWithHint("##vv", "valeur (10, true, texte)", m_varValue, sizeof m_varValue);
            ImGui::SameLine();
            if (ImGui::Button("Définir") && m_varName[0]) {
                const std::string v = m_varValue;
                char* end = nullptr;
                const double num = std::strtod(v.c_str(), &end);
                if (v == "true" || v == "false") g.vars().setBool(m_varName, v == "true");
                else if (!v.empty() && end && *end == '\0') g.vars().setNumber(m_varName, num);
                else g.vars().setString(m_varName, v);
            }
            ImGui::SetNextItemWidth(-90);
            ImGui::InputTextWithHint("##fx", "effets : gold += 10; met_king = true", m_effects, sizeof m_effects);
            ImGui::SameLine();
            if (ImGui::Button("Appliquer")) {
                const Status st = g.vars().apply(m_effects);
                m_statusError = !st;
                m_status = st ? "Effets appliqués" : st.error().message;
            }
            if (ImGui::BeginTable("##vars", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, {0, 0})) {
                ImGui::TableSetupColumn("Nom");
                ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 60);
                ImGui::TableSetupColumn("Valeur");
                ImGui::TableHeadersRow();
                std::string erase;
                for (const auto& [name, v] : g.vars().values()) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", gameValueTypeName(v.type));
                    ImGui::TableNextColumn();
                    ImGui::PushID(name.c_str());
                    if (v.type == GameValue::Type::Bool) {
                        bool b = v.boolean;
                        if (ImGui::Checkbox("##b", &b)) g.vars().setBool(name, b);
                    } else if (v.type == GameValue::Type::Number) {
                        double d = v.number;
                        ImGui::SetNextItemWidth(-30);
                        if (ImGui::InputDouble("##n", &d, 1.0, 10.0, "%.6g")) g.vars().setNumber(name, d);
                    } else {
                        ImGui::TextUnformatted(v.asString().c_str());
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("x")) erase = name;
                    ImGui::PopID();
                }
                ImGui::EndTable();
                if (!erase.empty()) g.vars().erase(erase);
            }
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ inventory
        if (ImGui::BeginTabItem("Inventaire", nullptr, selectTab == 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
            ImGui::SetNextItemWidth(-90);
            ImGui::InputText("##iu", m_itemsUri, sizeof m_itemsUri);
            ImGui::SameLine();
            if (ImGui::Button("Charger##it")) load(s, g, 0);
            Inventory& inv = g.inventory();
            const auto& defs = g.items().items();
            if (defs.empty()) {
                ImGui::TextWrapped("Aucun objet chargé. Le fichier suit le format \"agr.items\" (voir docs/MECANIQUES.md).");
            } else {
                m_itemIndex = std::clamp(m_itemIndex, 0, static_cast<int>(defs.size()) - 1);
                ImGui::SetNextItemWidth(170);
                if (ImGui::BeginCombo("##item", defs[static_cast<usize>(m_itemIndex)].name.c_str())) {
                    for (int i = 0; i < static_cast<int>(defs.size()); ++i)
                        if (ImGui::Selectable((defs[static_cast<usize>(i)].name + "##" + defs[static_cast<usize>(i)].id).c_str(), i == m_itemIndex)) m_itemIndex = i;
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70);
                ImGui::InputInt("##cnt", &m_count);
                m_count = std::max(1, m_count);
                ImGui::SameLine();
                const std::string& id = defs[static_cast<usize>(m_itemIndex)].id;
                if (ImGui::Button("Donner")) {
                    const u32 added = inv.add(id, static_cast<u32>(m_count));
                    m_statusError = added < static_cast<u32>(m_count);
                    m_status = std::to_string(added) + " ajouté(s)" + (m_statusError ? " : sac plein ou trop lourd" : "");
                }
                ImGui::SameLine();
                if (ImGui::Button("Retirer")) inv.remove(id, static_cast<u32>(m_count));
            }
            ImGui::Text("Poids : %.2f   Emplacements : %u", inv.totalWeight(), static_cast<unsigned>(inv.size()));
            for (const auto& [slot, id] : inv.equipment()) {
                ImGui::TextColored(palette::toVec4(palette::kAmber), "%s", slot.c_str());
                ImGui::SameLine(110);
                const ItemDef* d = g.items().find(id);
                ImGui::TextUnformatted(d ? d->name.c_str() : id.c_str());
                ImGui::SameLine();
                ImGui::PushID(slot.c_str());
                if (ImGui::SmallButton("Retirer")) (void)inv.unequip(slot);
                ImGui::PopID();
            }
            if (ImGui::BeginTable("##bag", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 26);
                ImGui::TableSetupColumn("Objet");
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 140);
                for (usize i = 0; i < inv.size(); ++i) {
                    const ItemStack& st = inv.slot(i);
                    if (st.empty()) continue;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%u", static_cast<unsigned>(i + 1));
                    ImGui::TableNextColumn();
                    const ItemDef* d = g.items().find(st.id);
                    ImGui::Text("%s  x%u", d ? d->name.c_str() : st.id.c_str(), st.count);
                    ImGui::TableNextColumn();
                    ImGui::PushID(static_cast<int>(i));
                    if (d && d->equippable() && ImGui::SmallButton("Équiper")) (void)inv.equip(i);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Jeter")) inv.removeAt(i);
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ quests
        if (ImGui::BeginTabItem("Quêtes", nullptr, selectTab == 2 ? ImGuiTabItemFlags_SetSelected : 0)) {
            ImGui::SetNextItemWidth(-90);
            ImGui::InputText("##qu", m_questsUri, sizeof m_questsUri);
            ImGui::SameLine();
            if (ImGui::Button("Charger##q")) load(s, g, 1);
            QuestLog& log = g.quests();
            if (g.questDatabase().quests().empty()) ImGui::TextWrapped("Aucune quête chargée (format \"agr.quests\").");
            for (const QuestDef& q : g.questDatabase().quests()) {
                const QuestState st = log.state(q.id);
                ImGui::PushID(q.id.c_str());
                ImGui::TextColored(questColor(st), "%s", q.title.empty() ? q.id.c_str() : q.title.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("(%s)", questStateFr(st));
                ImGui::SameLine();
                if (st == QuestState::Available || st == QuestState::Locked) {
                    if (ImGui::SmallButton("Démarrer")) {
                        const Status r = log.start(q.id);
                        if (!r) { m_status = r.error().message; m_statusError = true; }
                    }
                } else if (st == QuestState::Active) {
                    if (ImGui::SmallButton("Terminer")) (void)log.complete(q.id);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Échouer")) (void)log.fail(q.id);
                }
                for (const QuestObjective& o : q.objectives) {
                    const u32 p = log.objectiveProgress(q.id, o.id);
                    ImGui::Indent(16);
                    ImGui::PushID(o.id.c_str());
                    char label[64];
                    std::snprintf(label, sizeof label, "%u / %u", p, o.target);
                    ImGui::SetNextItemWidth(120);
                    ImGui::ProgressBar(o.target ? static_cast<float>(p) / static_cast<float>(o.target) : 0.0f, {120, 0}, label);
                    ImGui::SameLine();
                    ImGui::TextUnformatted((o.text.empty() ? o.id : o.text).c_str());
                    if (o.optional) { ImGui::SameLine(); ImGui::TextDisabled("(facultatif)"); }
                    if (st == QuestState::Active) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("+1")) (void)log.progress(q.id, o.id, 1);
                    }
                    ImGui::PopID();
                    ImGui::Unindent(16);
                }
                ImGui::PopID();
                ImGui::Spacing();
            }
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ dialogue
        if (ImGui::BeginTabItem("Dialogue", nullptr, selectTab == 3 ? ImGuiTabItemFlags_SetSelected : 0)) {
            ImGui::SetNextItemWidth(110);
            ImGui::InputTextWithHint("##dn", "nom", m_dialogueName, sizeof m_dialogueName);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-90);
            ImGui::InputText("##du", m_dialogueUri, sizeof m_dialogueUri);
            ImGui::SameLine();
            if (ImGui::Button("Charger##d") && m_dialogueName[0]) load(s, g, 2);
            for (const std::string& name : g.dialogueNames()) {
                ImGui::PushID(name.c_str());
                if (ImGui::SmallButton(("Jouer \"" + name + "\"").c_str())) {
                    const Status r = g.startDialogue(name);
                    if (!r) { m_status = r.error().message; m_statusError = true; }
                }
                ImGui::SameLine();
                ImGui::PopID();
            }
            ImGui::NewLine();
            ImGui::Separator();
            DialogueRunner* r = g.dialogue();
            if (!r || !r->active()) {
                ImGui::TextDisabled("%s", r && r->state() == DialogueRunner::State::Error ? r->lastError().c_str() : "Aucun dialogue en cours.");
            } else {
                if (!r->speaker().empty()) ImGui::TextColored(palette::toVec4(palette::kAmber), "%s", r->speaker().c_str());
                ImGui::TextWrapped("%s", r->text().empty() ? r->textKey().c_str() : r->text().c_str());
                ImGui::Spacing();
                if (r->state() == DialogueRunner::State::Line) {
                    if (ImGui::Button("Suite")) (void)r->advance();
                } else {
                    const auto opts = r->options();  // copy: choose() changes them
                    for (usize i = 0; i < opts.size(); ++i) {
                        ImGui::BeginDisabled(!opts[i].enabled);
                        if (ImGui::Button((std::to_string(i + 1) + ". " + opts[i].text + "##o" + std::to_string(i)).c_str(), {-1, 0})) (void)r->choose(i);
                        ImGui::EndDisabled();
                    }
                }
                if (r->state() == DialogueRunner::State::Line) ImGui::SameLine();
                else ImGui::Spacing();
                if (ImGui::Button("Arrêter le dialogue")) g.stopDialogue();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
        selectTab = -1;
    }
    ImGui::End();
}

} // namespace agr::editor
