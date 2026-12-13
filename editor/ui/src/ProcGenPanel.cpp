// "Génération procédurale" panel: terrain, dungeon, wave function collapse and scattering tools
// (agr/procgen + ProcGenTools.hpp). Each generation is one undo step.
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <chrono>

#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"
#include "agr/procgen/Noise.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/twod/GridMap.hpp"

namespace agr::editor {

namespace {

ecs::Entity selected(EditorShared& s) {
    const Uuid id = s.ctx.selection().primary();
    return id.isNull() ? ecs::Entity{} : s.ctx.scene().findByUuid(id);
}

template <typename T>
T* selectedComponent(EditorShared& s, ecs::Entity& e) {
    e = selected(s);
    return e.isNull() ? nullptr : s.ctx.scene().registry().tryGet<T>(e);
}

void seedField(const char* label, u32& seed) {
    int v = static_cast<int>(seed & 0x7FFFFFFF);
    const float button = ImGui::CalcTextSize("Hasard").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float labelW = ImGui::CalcTextSize("Graine").x + ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x - button - labelW - ImGui::GetStyle().ItemSpacing.x * 2.0f));
    if (ImGui::InputInt(label, &v)) seed = static_cast<u32>(std::max(0, v));
    ImGui::SameLine();
    ImGui::PushID(label);
    if (ImGui::Button("Hasard", {button, 0})) {
        const auto t = std::chrono::steady_clock::now().time_since_epoch().count();
        seed = procgen::hash32(static_cast<u32>(t), static_cast<i32>(seed)) & 0x7FFFFFFF;
    }
    ImGui::PopID();
}

void hint(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text);
}

} // namespace

void ProcGenPanel::draw(EditorShared& s) {
    if (!s.showProcGen || !s.ctx.hasProject()) return;
    ImGui::SetNextWindowSize({460, 640}, ImGuiCond_FirstUseEver);
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();  // beside the inspector, not over the hierarchy
        ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x - 360.0f - 470.0f, vp->WorkPos.y + 70.0f}, ImGuiCond_FirstUseEver);
    }
    if (!ImGui::Begin("Génération procédurale", &s.showProcGen)) {
        ImGui::End();
        return;
    }
    const bool editMode = s.ctx.playState() == PlayState::Edit;
    if (!editMode) ImGui::TextColored(palette::toVec4(palette::kWarning), "Arrête le jeu pour générer (les générations s'annulent avec Ctrl+Z).");
    ImGui::BeginDisabled(!editMode);
    Scene& scene = s.ctx.scene();
    auto done = [&](std::string msg, bool error = false) {
        m_status = std::move(msg);
        m_statusError = error;
    };
    // Selecting a terrain, a GridMap or a tilemap opens the matching tool once.
    int wanted = -1;
    if (const Uuid sel = s.ctx.selection().primary(); sel != m_lastSelection) {
        m_lastSelection = sel;
        const ecs::Entity se = sel.isNull() ? ecs::Entity{} : scene.findByUuid(sel);
        if (!se.isNull()) {
            if (scene.registry().tryGet<TerrainComponent>(se)) wanted = m_tab == 3 ? 3 : 0;
            else if (scene.registry().tryGet<GridMapComponent>(se)) wanted = 1;
            else if (scene.registry().tryGet<TilemapComponent>(se)) wanted = m_tab == 2 ? 2 : 1;
        }
    }
    auto tabFlags = [&](int i) { return wanted == i ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
    if (ImGui::BeginTabBar("##procgen")) {
        // ------------------------------------------------------------------ Terrain
        if (ImGui::BeginTabItem("Terrain", nullptr, tabFlags(0))) {
            m_tab = 0;
            ecs::Entity e;
            TerrainComponent* t = selectedComponent<TerrainComponent>(s, e);
            if (!t) {
                ImGui::TextWrapped("Sélectionne un terrain, ou crées-en un :");
                if (ImGui::Button("Créer un terrain", {-FLT_MIN, 0})) {
                    s.ctx.create(CreateKind::Terrain);
                    done("Terrain créé : règle les paramètres puis « Générer ».");
                }
            } else {
                ImGui::TextDisabled("%s : %.0f m, %u x %u sommets", scene.registry().get<NameComponent>(e).name.c_str(), static_cast<double>(t->size),
                                    terrain::resolution(*t), terrain::resolution(*t));
                int preset = static_cast<int>(m_terrain.preset);
                const char* names[] = {"Plaines", "Collines", "Montagnes", "Île", "Canyons", "Dunes", "Personnalisé"};
                if (ImGui::Combo("Modèle", &preset, names, IM_ARRAYSIZE(names)) && preset != static_cast<int>(procgen::TerrainPreset::Custom))
                    m_terrain = procgen::terrainPresetSettings(static_cast<procgen::TerrainPreset>(preset), m_terrain.seed);
                seedField("Graine##t", m_terrain.seed);
                bool changed = false;
                if (ImGui::CollapsingHeader("Relief", ImGuiTreeNodeFlags_DefaultOpen)) {
                    changed |= ImGui::DragFloat("Altitude de base (m)", &m_terrain.baseHeight, 0.1f, -500.0f, 500.0f, "%.1f");
                    changed |= ImGui::DragFloat("Amplitude (m)", &m_terrain.amplitude, 0.1f, 0.1f, 1000.0f, "%.1f");
                    changed |= ImGui::DragFloat("Taille des formes (m)", &m_terrain.featureSize, 0.5f, 2.0f, 4000.0f, "%.0f");
                    changed |= ImGui::SliderInt("Octaves", &m_terrain.octaves, 1, 12);
                    changed |= ImGui::SliderFloat("Persistance", &m_terrain.gain, 0.1f, 0.9f);
                    changed |= ImGui::SliderFloat("Crêtes", &m_terrain.ridged, 0.0f, 1.0f);
                    hint("Montagnes aux arêtes vives (bruit « ridged »).");
                    changed |= ImGui::SliderFloat("Arrondi", &m_terrain.billow, 0.0f, 1.0f);
                    changed |= ImGui::SliderFloat("Torsion", &m_terrain.warp, 0.0f, 1.0f);
                    hint("Déformation du domaine : formes plus naturelles, moins « grille ».");
                    changed |= ImGui::SliderFloat("Exposant", &m_terrain.exponent, 0.3f, 3.0f);
                    hint("> 1 : plaines basses et sommets abrupts ; < 1 : plateaux.");
                    changed |= ImGui::SliderFloat("Île", &m_terrain.islandFalloff, 0.0f, 1.0f);
                    changed |= ImGui::SliderFloat("Vallée de rivière", &m_terrain.valleyDepth, 0.0f, 1.0f);
                    changed |= ImGui::SliderInt("Terrasses", &m_terrain.terraces, 0, 24);
                }
                if (ImGui::CollapsingHeader("Érosion")) {
                    int drops = static_cast<int>(m_terrain.hydraulic.droplets);
                    if (ImGui::DragInt("Gouttes (pour 128²)", &drops, 500.0f, 0, 500000)) m_terrain.hydraulic.droplets = static_cast<u32>(std::max(0, drops)), changed = true;
                    hint("Érosion hydraulique : chaque goutte de pluie creuse des ravines et dépose ses sédiments plus bas.");
                    changed |= ImGui::SliderFloat("Capacité", &m_terrain.hydraulic.capacity, 0.5f, 16.0f);
                    changed |= ImGui::SliderFloat("Inertie", &m_terrain.hydraulic.inertia, 0.0f, 0.5f);
                    changed |= ImGui::SliderInt("Rayon", &m_terrain.hydraulic.radius, 1, 8);
                    changed |= ImGui::SliderInt("Érosion thermique", &m_terrain.thermalIterations, 0, 60);
                    changed |= ImGui::SliderFloat("Angle d'éboulis (°)", &m_terrain.talusDegrees, 10.0f, 80.0f, "%.0f");
                }
                if (ImGui::CollapsingHeader("Peinture automatique")) {
                    changed |= ImGui::Checkbox("Peindre selon la pente et l'altitude", &m_terrain.autoPaint);
                    changed |= ImGui::SliderFloat("Roche au-delà de (°)", &m_terrain.rockSlopeDegrees, 5.0f, 80.0f, "%.0f");
                    changed |= ImGui::SliderFloat("Terre au-delà de (°)", &m_terrain.dirtSlopeDegrees, 2.0f, 70.0f, "%.0f");
                    changed |= ImGui::SliderFloat("Sable sous (fraction)", &m_terrain.sandHeight, 0.0f, 1.0f);
                    ImGui::TextDisabled("Couches : 0 herbe, 1 roche, 2 terre, 3 sable.");
                }
                if (changed) m_terrain.preset = procgen::TerrainPreset::Custom;
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kAmber));
                ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kGraphite950));
                const bool go = ImGui::Button("Générer le terrain", {-FLT_MIN, 32});
                ImGui::PopStyleColor(2);
                if (go) {
                    const procgen::TerrainGenReport r = procgen::generateTerrain(*t, m_terrain);
                    s.ctx.commit("Generate Terrain");
                    char buf[200];
                    std::snprintf(buf, sizeof buf, "Terrain généré en %.0f ms : %.1f à %.1f m, pente moyenne %.0f°, %u gouttes.", r.milliseconds,
                                  static_cast<double>(r.minHeight), static_cast<double>(r.maxHeight), static_cast<double>(r.meanSlopeDegrees), r.droplets);
                    done(buf);
                }
            }
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ Dungeon
        if (ImGui::BeginTabItem("Donjon", nullptr, tabFlags(1))) {
            m_tab = 1;
            ecs::Entity e;
            GridMapComponent* grid = selectedComponent<GridMapComponent>(s, e);
            ecs::Entity e2;
            TilemapComponent* tiles = selectedComponent<TilemapComponent>(s, e2);
            seedField("Graine##d", m_dungeon.seed);
            ImGui::DragInt("Largeur (cases)", &m_dungeon.width, 0.5f, 16, 256);
            ImGui::DragInt("Profondeur (cases)", &m_dungeon.height, 0.5f, 16, 256);
            ImGui::DragIntRange2("Taille des salles", &m_dungeon.minRoom, &m_dungeon.maxRoom, 0.2f, 3, 40);
            ImGui::SliderInt("Découpage", &m_dungeon.maxDepth, 1, 8);
            hint("Profondeur du partitionnement : jusqu'à 2^n salles.");
            ImGui::SliderFloat("Boucles", &m_dungeon.loops, 0.0f, 1.0f);
            hint("Couloirs supplémentaires : plusieurs chemins, moins de culs-de-sac.");
            ImGui::SliderInt("Largeur des couloirs", &m_dungeon.corridorWidth, 1, 3);
            ImGui::SliderFloat("Densité d'apparition", &m_dungeon.spawnDensity, 0.0f, 0.1f, "%.3f");
            ImGui::Separator();
            if (grid) {
                const auto palette = gridMapPalette(*grid);
                ImGui::TextDisabled("GridMap « %s » : palette de %zu pièce(s), étage %d.", scene.registry().get<NameComponent>(e).name.c_str(), palette.size(), grid->floor);
                const int maxItem = static_cast<int>(palette.size()) - 1;
                ImGui::SliderInt("Pièce du sol", &m_build3D.floorItem, -1, maxItem);
                ImGui::SliderInt("Pièce des murs", &m_build3D.wallItem, -1, maxItem);
                ImGui::SliderInt("Pièce des portes", &m_build3D.doorItem, -1, maxItem);
                ImGui::SliderInt("Hauteur des murs", &m_build3D.wallLevels, 1, 6);
                ImGui::Checkbox("Vider la grille d'abord", &m_build3D.clearFirst);
                ImGui::Checkbox("Repères (Départ, Sortie, Ennemi n, Trésor n)", &m_build3D.markers);
                if (ImGui::Button("Générer le donjon 3D", {-FLT_MIN, 32})) {
                    const procgen::Dungeon d = procgen::generateDungeon(m_dungeon);
                    const DungeonBuildReport r = buildDungeonOnGridMap(scene, e, d, m_build3D);
                    s.ctx.commit("Generate Dungeon");
                    done(std::to_string(d.rooms.size()) + " salles, " + std::to_string(r.pieces) + " pièces, " + std::to_string(r.markers) + " repères" +
                         (procgen::dungeonConnected(d) ? " ; tout est accessible." : " ; ATTENTION : zones isolées."));
                }
            } else if (tiles) {
                ImGui::TextDisabled("Tilemap « %s ».", scene.registry().get<NameComponent>(e2).name.c_str());
                ImGui::InputInt("Tuile du sol", &m_build2D.floorTile);
                ImGui::InputInt("Tuile des murs", &m_build2D.wallTile);
                ImGui::InputInt("Tuile des portes (-2 = sol)", &m_build2D.doorTile);
                ImGui::InputInt("Tuile des couloirs (-2 = sol)", &m_build2D.corridorTile);
                if (ImGui::Button("Générer le donjon 2D", {-FLT_MIN, 32})) {
                    const procgen::Dungeon d = procgen::generateDungeon(m_dungeon);
                    buildDungeonOnTilemap(*tiles, d, m_build2D);
                    s.ctx.commit("Generate Dungeon");
                    done(std::to_string(d.rooms.size()) + " salles sur " + std::to_string(d.width) + " x " + std::to_string(d.height) + " cases.");
                }
            } else {
                ImGui::TextWrapped("Sélectionne une GridMap (donjon 3D) ou un Tilemap (donjon 2D), ou :");
                if (ImGui::Button("Créer une GridMap", {-FLT_MIN, 0})) {
                    const auto g = s.ctx.create(CreateKind::GridMap);
                    if (auto* gm = scene.registry().tryGet<GridMapComponent>(g)) gm->palette = "cube, cube, cube";
                    done("GridMap créée (palette : sol, murs, portes). Remplace les « cube » par tes modèles ou prefabs.");
                }
            }
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ WFC
        if (ImGui::BeginTabItem("WFC", nullptr, tabFlags(2))) {
            m_tab = 2;
            ImGui::TextWrapped("Wave Function Collapse : peins un petit exemple dans un Tilemap, l'outil apprend quelles tuiles "
                               "peuvent se toucher et remplit une carte entière qui respecte ces règles partout.");
            ecs::Entity e;
            TilemapComponent* tiles = selectedComponent<TilemapComponent>(s, e);
            seedField("Graine##w", m_wfc.seed);
            ImGui::DragInt("Largeur", &m_wfc.width, 0.5f, 0, 256);
            hint("0 : garder la taille du tilemap.");
            ImGui::DragInt("Hauteur", &m_wfc.height, 0.5f, 0, 256);
            ImGui::Checkbox("Bords qui bouclent", &m_wfc.periodic);
            ImGui::BeginDisabled(!tiles);
            if (ImGui::Button("Générer depuis l'exemple", {-FLT_MIN, 32}) && tiles) {
                i32 attempts = 0;
                if (auto err = wfcFillTilemap(*tiles, m_wfc, &attempts)) {
                    done(*err, true);
                } else {
                    s.ctx.commit("Wave Function Collapse");
                    done("Carte remplie (" + std::to_string(tiles->width) + " x " + std::to_string(tiles->height) + ", " + std::to_string(attempts) + " essai(s)).");
                }
            }
            ImGui::EndDisabled();
            if (!tiles) ImGui::TextDisabled("Sélectionne un Tilemap.");
            ImGui::EndTabItem();
        }
        // ------------------------------------------------------------------ Scatter
        if (ImGui::BeginTabItem("Dispersion", nullptr, tabFlags(3))) {
            m_tab = 3;
            ecs::Entity e;
            TerrainComponent* t = selectedComponent<TerrainComponent>(s, e);
            ImGui::TextWrapped("Répartit des objets sur le terrain sélectionné (disques de Poisson : ni amas, ni trous), selon la pente et l'altitude.");
            ImGui::InputText("Objet", &m_scatter.asset);
            hint("« cube », « sphere », un modèle (assets://...glb) ou un prefab (.agrprefab). Glisse un fichier ici depuis les assets.");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) m_scatter.asset = static_cast<const char*>(p->Data);
                ImGui::EndDragDropTarget();
            }
            seedField("Graine##s", m_scatter.poisson.seed);
            ImGui::DragFloat("Espacement minimal (m)", &m_scatter.poisson.minDistance, 0.05f, 0.2f, 100.0f, "%.2f");
            ImGui::SliderFloat("Pente max (°)", &m_scatter.maxSlopeDegrees, 0.0f, 90.0f, "%.0f");
            ImGui::DragFloatRange2("Altitude (m)", &m_scatter.minHeight, &m_scatter.maxHeight, 0.1f, -10000.0f, 10000.0f, "%.1f");
            ImGui::DragFloatRange2("Échelle", &m_scatter.minScale, &m_scatter.maxScale, 0.01f, 0.05f, 20.0f, "%.2f");
            ImGui::Checkbox("Rotation aléatoire", &m_scatter.randomYaw);
            ImGui::SameLine();
            ImGui::Checkbox("Suivre la pente", &m_scatter.alignToSlope);
            int maxCount = static_cast<int>(m_scatter.maxCount);
            if (ImGui::DragInt("Maximum", &maxCount, 5.0f, 1, 20000)) m_scatter.maxCount = static_cast<u32>(std::max(1, maxCount));
            ImGui::BeginDisabled(!t);
            if (ImGui::Button("Disperser", {-FLT_MIN, 32}) && t) {
                u32 placed = 0;
                ScatterOnTerrain o = m_scatter;
                o.poisson.min = o.poisson.max = {0, 0};  // whole terrain
                scatterOnTerrain(scene, e, o, &placed);
                s.ctx.commit("Scatter");
                done(std::to_string(placed) + " objet(s) placé(s) dans le groupe « Dispersion ».");
            }
            ImGui::EndDisabled();
            if (!t) ImGui::TextDisabled("Sélectionne un terrain.");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndDisabled();
    if (!m_status.empty()) {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(m_statusError ? palette::kError : palette::kSuccess));
        ImGui::TextWrapped("%s", m_status.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::End();
}

} // namespace agr::editor
