#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <fstream>
#include "agr/assets/Image.hpp"
#include "agr/scene/Prefab.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/editor/ui/ImGuiRenderer.hpp"
#include "agr/editor/ui/Panels.hpp"
#include "agr/render/GIVolume.hpp"
#include "agr/render/RenderPlugin.hpp"
#include "agr/render/ModelLibrary.hpp"
#include "agr/script/ScriptComponent.hpp"
#include "agr/twod/GridMap.hpp"
#include "agr/animation/AnimationSystem.hpp"
#include "agr/audio/AudioComponents.hpp"
#include "agr/ui/UIComponents.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include <nlohmann/json.hpp>
#include "agr/render/SpriteSheet.hpp"
#include "agr/twod/Particles2D.hpp"
#include "agr/twod/SpriteAnimator.hpp"
#include "agr/twod/TilemapEditing.hpp"

namespace agr::editor {

namespace {

/// Result of one property widget: value changed this frame / edit finished
/// (drag released, text validated) -> one undo entry per user gesture.
struct Edit {
    bool changed = false;
    bool committed = false;
    void track() {
        changed |= ImGui::IsItemEdited();
        committed |= ImGui::IsItemDeactivatedAfterEdit();
    }
    void merge(const Edit& o) {
        changed |= o.changed;
        committed |= o.committed;
    }
};

void label(const char* text, const char* tooltip) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text);
    if (tooltip && *tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tooltip);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

/// X / Y / Z drag fields with the axis colors of the gizmo.
bool dragAxes(const char* id, float* v, int n, float speed, float mn, float mx, const char* fmt) {
    static const ImU32 axis[] = {palette::kAxisX, palette::kAxisY, palette::kAxisZ, palette::kTextMuted};
    bool changed = false;
    const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemInnerSpacing.x * static_cast<float>(n - 1)) / static_cast<float>(n);
    ImGui::PushID(id);
    for (int i = 0; i < n; ++i) {
        ImGui::PushID(i);
        if (i) ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemWidth(w);
        changed |= ImGui::DragFloat("##v", &v[i], speed, mn, mx, fmt);
        ImGui::GetWindowDrawList()->AddRectFilled(p, {p.x + 3.0f, p.y + ImGui::GetFrameHeight()}, axis[i], 2.0f);
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

Edit drawField(EditorShared& s, const FieldInfo& f, void* comp, std::unordered_map<u64, math::Vec3>& eulerCache, u64 cacheKey) {
    Edit e;
    if (f.flags & FieldFlag_Hidden) return e;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::PushID(f.name.c_str());
    label(f.displayName.c_str(), f.tooltip.c_str());
    ImGui::BeginDisabled((f.flags & FieldFlag_ReadOnly) != 0);
    const float mn = f.hasRange() ? f.rangeMin : 0.0f, mx = f.hasRange() ? f.rangeMax : 0.0f;
    switch (f.type) {
        case FieldType::Bool:
            if (ImGui::Checkbox("##v", &f.ref<bool>(comp))) e.changed = e.committed = true;
            break;
        case FieldType::Int32:
            if (f.flags & FieldFlag_Layer) {
                // Collision layer chosen by name.
                i32& layer = f.ref<i32>(comp);
                const u32 cur = static_cast<u32>(std::clamp(layer, 0, 31));
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##v", (std::to_string(cur) + " · " + s.physicsLayers.displayName(cur)).c_str())) {
                    for (u32 i = 0; i < PhysicsLayers::kCount; ++i) {
                        if (i > 7 && s.physicsLayers.names[i].empty() && i != cur) continue;  // unnamed high layers hidden
                        if (ImGui::Selectable((std::to_string(i) + " · " + s.physicsLayers.displayName(i)).c_str(), i == cur)) {
                            layer = static_cast<i32>(i);
                            e.changed = e.committed = true;
                        }
                    }
                    ImGui::Separator();
                    if (ImGui::Selectable("Nommer les couches...")) s.showPhysicsLayers = true;
                    ImGui::EndCombo();
                }
                break;
            }
            ImGui::DragInt("##v", &f.ref<i32>(comp), std::max(f.speed, 0.2f), static_cast<int>(mn), static_cast<int>(mx));
            e.track();
            break;
        case FieldType::UInt32: {
            if (f.flags & FieldFlag_LayerMask) {
                // Set of collision layers: summary + popup of checkboxes.
                u32& mask = f.ref<u32>(comp);
                std::string summary;
                if (mask == 0xFFFFFFFFu) summary = "Toutes";
                else if (mask == 0) summary = "Aucune";
                else {
                    int n = 0;
                    for (u32 i = 0; i < PhysicsLayers::kCount; ++i)
                        if (mask & (1u << i)) {
                            if (n++ < 3) summary += (summary.empty() ? "" : ", ") + s.physicsLayers.displayName(i);
                        }
                    if (n > 3) summary += " (+" + std::to_string(n - 3) + ")";
                }
                if (ImGui::Button((summary + "##mask").c_str(), {-FLT_MIN, 0})) ImGui::OpenPopup("##maskPopup");
                if (ImGui::BeginPopup("##maskPopup")) {
                    if (ImGui::SmallButton("Toutes")) mask = 0xFFFFFFFFu, e.changed = e.committed = true;
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Aucune")) mask = 0, e.changed = e.committed = true;
                    ImGui::Separator();
                    for (u32 i = 0; i < PhysicsLayers::kCount; ++i) {
                        if (i > 7 && s.physicsLayers.names[i].empty()) continue;
                        bool on = (mask & (1u << i)) != 0;
                        if (ImGui::Checkbox((std::to_string(i) + " · " + s.physicsLayers.displayName(i)).c_str(), &on)) {
                            mask = on ? (mask | (1u << i)) : (mask & ~(1u << i));
                            e.changed = e.committed = true;
                        }
                    }
                    ImGui::EndPopup();
                }
                break;
            }
            int v = static_cast<int>(f.ref<u32>(comp));
            if (ImGui::DragInt("##v", &v, std::max(f.speed, 0.2f), static_cast<int>(mn), f.hasRange() ? static_cast<int>(mx) : INT32_MAX))
                f.ref<u32>(comp) = static_cast<u32>(std::max(0, v));
            e.track();
            break;
        }
        case FieldType::Float:
            if (f.flags & FieldFlag_Angle) {
                float deg = math::degrees(f.ref<float>(comp));
                if (ImGui::DragFloat("##v", &deg, 0.5f, math::degrees(mn), math::degrees(mx), "%.1f°"))
                    f.ref<float>(comp) = math::radians(deg);
            } else {
                ImGui::DragFloat("##v", &f.ref<float>(comp), f.speed, mn, mx, "%.3f");
            }
            e.track();
            break;
        case FieldType::Vec2: dragAxes("v2", &f.ref<math::Vec2>(comp).x, 2, f.speed, mn, mx, "%.3f"); e.track(); break;
        case FieldType::Vec3:
            if (f.flags & FieldFlag_Color) ImGui::ColorEdit3("##v", &f.ref<math::Vec3>(comp).x, ImGuiColorEditFlags_Float);
            else dragAxes("v3", &f.ref<math::Vec3>(comp).x, 3, f.speed, mn, mx, "%.3f");
            e.track();
            break;
        case FieldType::Vec4:
            if (f.flags & FieldFlag_Color) ImGui::ColorEdit4("##v", &f.ref<math::Vec4>(comp).x, ImGuiColorEditFlags_AlphaPreviewHalf);
            else dragAxes("v4", &f.ref<math::Vec4>(comp).x, 4, f.speed, mn, mx, "%.3f");
            e.track();
            break;
        case FieldType::Quat: {
            // Edited as Euler angles in degrees; the cache keeps the user's angles stable
            // (a quaternion has several Euler decompositions).
            math::Quat& q = f.ref<math::Quat>(comp);
            auto it = eulerCache.find(cacheKey);
            math::Vec3 deg;
            if (it != eulerCache.end() && math::nearlyEqual(math::Quat::fromEuler(it->second * (math::kPi / 180.0f)), q, 1e-5f)) {
                deg = it->second;
            } else {
                const math::Vec3 r = q.toEuler();
                deg = {math::degrees(r.x), math::degrees(r.y), math::degrees(r.z)};
            }
            if (dragAxes("rot", &deg.x, 3, 0.5f, 0.0f, 0.0f, "%.1f°")) q = math::Quat::fromEuler(deg * (math::kPi / 180.0f));
            eulerCache[cacheKey] = deg;
            e.track();
            break;
        }
        case FieldType::String: {
            std::string& str = f.ref<std::string>(comp);
            if (f.flags & FieldFlag_AssetPath) {
                // Thumbnail + path; images can be dropped from the asset browser.
                const float thumb = ImGui::GetFrameHeight() * 1.6f;
                if (!str.empty() && isImageFile(str)) {
                    ImGui::Image(ImTextureRef(s.thumbnail(str)), {thumb, thumb});
                    ImGui::SameLine();
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##v", "Glisser un asset ici", &str);
                e.track();
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
                        str = static_cast<const char*>(p->Data);
                        e.changed = e.committed = true;
                    }
                    ImGui::EndDragDropTarget();
                }
            } else {
                ImGui::InputText("##v", &str);
                e.track();
            }
            break;
        }
        case FieldType::Entity: {
            ecs::Entity& target = f.ref<ecs::Entity>(comp);
            Scene& scene = s.ctx.scene();
            const std::string name = scene.valid(target) ? scene.nameOf(target) : std::string("(aucune)");
            ImGui::Button(name.c_str(), {-ImGui::GetFrameHeight() - 4.0f, 0});
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Glisser une entité depuis la hiérarchie");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadEntity)) {
                    target = scene.findByUuid(Uuid{*static_cast<const u64*>(p->Data)});
                    e.changed = e.committed = true;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine(0, 4.0f);
            if (ImGui::Button("x", {ImGui::GetFrameHeight(), 0})) {
                target = {};
                e.changed = e.committed = true;
            }
            break;
        }
        case FieldType::IntArray:
            ImGui::TextDisabled("%zu valeurs", f.ref<std::vector<i32>>(comp).size());
            break;
        case FieldType::Vec2Array: {
            // Points edited one by one: drag, insert after (+), remove (x); "+" at the end adds one.
            auto& pts = f.ref<std::vector<math::Vec2>>(comp);
            ImGui::TextDisabled("%zu points", pts.size());
            ImGui::SameLine();
            if (ImGui::SmallButton("+##add")) {
                const math::Vec2 last = pts.empty() ? math::Vec2{0.0f, 0.0f} : pts.back();
                const math::Vec2 prev = pts.size() > 1 ? pts[pts.size() - 2] : last - math::Vec2{1.0f, 0.0f};
                pts.push_back(last + (last - prev));  // continues the outline
                e.changed = e.committed = true;
            }
            for (usize i = 0; i < pts.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() * 2.0f - 8.0f);
                if (ImGui::DragFloat2("##p", &pts[i].x, f.speed, 0.0f, 0.0f, "%.2f")) e.changed = true;
                if (ImGui::IsItemDeactivatedAfterEdit()) e.committed = true;
                ImGui::SameLine(0, 2.0f);
                if (ImGui::SmallButton("+")) {
                    const math::Vec2 next = i + 1 < pts.size() ? pts[i + 1] : pts[i] + math::Vec2{1.0f, 0.0f};
                    pts.insert(pts.begin() + static_cast<std::ptrdiff_t>(i) + 1, (pts[i] + next) * 0.5f);
                    e.changed = e.committed = true;
                    ImGui::PopID();
                    break;
                }
                ImGui::SameLine(0, 2.0f);
                if (ImGui::SmallButton("x")) {
                    pts.erase(pts.begin() + static_cast<std::ptrdiff_t>(i));
                    e.changed = e.committed = true;
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
            break;
        }
        case FieldType::Enum: {
            i32& v = f.ref<i32>(comp);
            const char* current = "?";
            for (const auto& en : f.enumEntries)
                if (en.value == v) current = en.name.c_str();
            if (ImGui::BeginCombo("##v", current)) {
                for (const auto& en : f.enumEntries) {
                    if (ImGui::Selectable(en.name.c_str(), en.value == v)) {
                        v = en.value;
                        e.changed = e.committed = true;
                    }
                }
                ImGui::EndCombo();
            }
            break;
        }
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return e;
}

/// Sheet referenced by a component, or a message explaining why there is none.
const SpriteSheet* sheetOrMessage(EditorShared& s, const std::string& uri) {
    if (uri.empty()) return nullptr;
    SpriteSheetLibrary* lib = s.sheets();
    const SpriteSheet* sheet = lib ? lib->get(uri) : nullptr;
    if (!sheet) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kWarning));
        ImGui::TextWrapped("Feuille de sprites introuvable ou invalide : %s (détails dans la console)", uri.c_str());
        ImGui::PopStyleColor();
    }
    return sheet;
}

/// One frame of a sheet as an ImGui image (UV rectangle of the sheet texture).
void frameImage(EditorShared& s, const SpriteSheet& sheet, u32 frame, float size) {
    const math::Vec4 uv = sheet.uv(frame);
    const SpriteFrame& f = sheet.frames[frame];
    const float aspect = f.h ? static_cast<float>(f.w) / static_cast<float>(f.h) : 1.0f;
    const ImVec2 sz = aspect >= 1.0f ? ImVec2{size, size / aspect} : ImVec2{size * aspect, size};
    ImGui::Image(ImTextureRef(s.thumbnail(sheet.texture)), sz, {uv.x, uv.y}, {uv.z, uv.w});
}

bool beginPropertyTable(const char* id);

/// Extra tools under the reflected fields of 2D components. Returns the edit made.
/// Copies one reflected field between two instances of the same component (multi-selection).
void copyField(const FieldInfo& f, void* src, void* dst) {
    switch (f.type) {
        case FieldType::Bool: f.ref<bool>(dst) = f.ref<bool>(src); break;
        case FieldType::Int32:
        case FieldType::Enum: f.ref<i32>(dst) = f.ref<i32>(src); break;
        case FieldType::UInt32: f.ref<u32>(dst) = f.ref<u32>(src); break;
        case FieldType::Float: f.ref<float>(dst) = f.ref<float>(src); break;
        case FieldType::Vec2: f.ref<math::Vec2>(dst) = f.ref<math::Vec2>(src); break;
        case FieldType::Vec3: f.ref<math::Vec3>(dst) = f.ref<math::Vec3>(src); break;
        case FieldType::Vec4: f.ref<math::Vec4>(dst) = f.ref<math::Vec4>(src); break;
        case FieldType::Quat: f.ref<math::Quat>(dst) = f.ref<math::Quat>(src); break;
        case FieldType::String: f.ref<std::string>(dst) = f.ref<std::string>(src); break;
        case FieldType::Entity: f.ref<ecs::Entity>(dst) = f.ref<ecs::Entity>(src); break;
        case FieldType::IntArray: f.ref<std::vector<i32>>(dst) = f.ref<std::vector<i32>>(src); break;
        case FieldType::Vec2Array: f.ref<std::vector<math::Vec2>>(dst) = f.ref<std::vector<math::Vec2>>(src); break;
    }
}

/// True when the field has the same value in both instances (shown as "mixed" otherwise).
bool sameField(const FieldInfo& f, void* a, void* b) {
    switch (f.type) {
        case FieldType::Bool: return f.ref<bool>(a) == f.ref<bool>(b);
        case FieldType::Int32:
        case FieldType::Enum: return f.ref<i32>(a) == f.ref<i32>(b);
        case FieldType::UInt32: return f.ref<u32>(a) == f.ref<u32>(b);
        case FieldType::Float: return f.ref<float>(a) == f.ref<float>(b);
        case FieldType::Vec2: return f.ref<math::Vec2>(a).x == f.ref<math::Vec2>(b).x && f.ref<math::Vec2>(a).y == f.ref<math::Vec2>(b).y;
        case FieldType::Vec3: {
            const auto &x = f.ref<math::Vec3>(a), &y = f.ref<math::Vec3>(b);
            return x.x == y.x && x.y == y.y && x.z == y.z;
        }
        case FieldType::Vec4: {
            const auto &x = f.ref<math::Vec4>(a), &y = f.ref<math::Vec4>(b);
            return x.x == y.x && x.y == y.y && x.z == y.z && x.w == y.w;
        }
        case FieldType::Quat: {
            const auto &x = f.ref<math::Quat>(a), &y = f.ref<math::Quat>(b);
            return x.x == y.x && x.y == y.y && x.z == y.z && x.w == y.w;
        }
        case FieldType::String: return f.ref<std::string>(a) == f.ref<std::string>(b);
        case FieldType::Entity: return f.ref<ecs::Entity>(a) == f.ref<ecs::Entity>(b);
        case FieldType::IntArray: return f.ref<std::vector<i32>>(a) == f.ref<std::vector<i32>>(b);
        case FieldType::Vec2Array: return f.ref<std::vector<math::Vec2>>(a).size() == f.ref<std::vector<math::Vec2>>(b).size();
    }
    return true;
}

Edit drawComponentTools(EditorShared& s, const ComponentInfo& info, void* comp, ecs::Entity e) {
    Edit edit;
    Scene& scene = s.ctx.scene();
    auto& reg = scene.registry();
    if (info.name == "SpriteRenderer") {
        auto& sr = *static_cast<SpriteRendererComponent*>(comp);
        const SpriteSheet* sheet = sheetOrMessage(s, sr.sheet);
        if (!sheet) return edit;
        ImGui::PushID("spriteTools");
        if (sr.frame >= 0 && sheet->validFrame(sr.frame)) {
            frameImage(s, *sheet, static_cast<u32>(sr.frame), ImGui::GetFrameHeight() * 2.5f);
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        const std::string current = sheet->validFrame(sr.frame) ? sheet->frames[static_cast<u32>(sr.frame)].name : std::string("(aucune)");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##frame", current.c_str(), ImGuiComboFlags_HeightLarge)) {
            for (u32 i = 0; i < sheet->frames.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const bool sel = static_cast<i32>(i) == sr.frame;
                if (ImGui::Selectable("##f", sel, 0, {0, ImGui::GetFrameHeight()})) {
                    sr.frame = static_cast<i32>(i);
                    edit.changed = edit.committed = true;
                }
                ImGui::SameLine();
                frameImage(s, *sheet, i, ImGui::GetFrameHeight());
                ImGui::SameLine();
                ImGui::TextUnformatted(sheet->frames[i].name.c_str());
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (ImGui::Button("Taille native") && sheet->validFrame(sr.frame)) {
            const SpriteFrame& f = sheet->frames[static_cast<u32>(sr.frame)];
            sr.size = {static_cast<float>(f.w) / sheet->pixelsPerUnit, static_cast<float>(f.h) / sheet->pixelsPerUnit};
            edit.changed = edit.committed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("Taille = pixels de la frame / pixels par unité de la feuille (%.0f)", sheet->pixelsPerUnit);
        ImGui::SameLine();
        ImGui::TextDisabled("%zu frames, %zu clips", sheet->frames.size(), sheet->clips.size());
        ImGui::EndGroup();
        ImGui::PopID();
    } else if (info.name == "SpriteAnimator") {
        auto& anim = *static_cast<SpriteAnimatorComponent*>(comp);
        const auto* sr = reg.tryGet<SpriteRendererComponent>(e);
        if (!sr || sr->sheet.empty()) {
            ImGui::TextColored(palette::toVec4(palette::kWarning), "Nécessite un SpriteRenderer avec une feuille de sprites.");
            return edit;
        }
        const SpriteSheet* sheet = sheetOrMessage(s, sr->sheet);
        if (!sheet) return edit;
        ImGui::PushID("animTools");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##clip", anim.clip.empty() ? "(choisir un clip)" : anim.clip.c_str())) {
            for (const SpriteClip& c : sheet->clips) {
                char label[160];
                std::snprintf(label, sizeof label, "%s  (%zu frames, %.0f i/s%s)", c.name.c_str(), c.frames.size(), c.fps, c.loop ? ", boucle" : "");
                if (ImGui::Selectable(label, c.name == anim.clip)) {
                    anim.clip = c.name;
                    edit.changed = edit.committed = true;
                }
            }
            ImGui::EndCombo();
        }
        if (!anim.clip.empty() && !sheet->findClip(anim.clip))
            ImGui::TextColored(palette::toVec4(palette::kWarning), "Clip « %s » absent de la feuille.", anim.clip.c_str());
        if (sheet->clips.empty()) ImGui::TextDisabled("Cette feuille ne définit aucun clip (champ \"clips\" du .agrsheet).");
        ImGui::TextDisabled("L'animation se joue en mode Jeu.");
        ImGui::PopID();
    } else if (info.name == "GIVolume3D") {
        const auto& gi = *static_cast<const GIVolumeComponent*>(comp);
        ImGui::PushID("gi");
        if (gi.baking) ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "Cuisson en cours...");
        else if (gi.baked)
            ImGui::TextDisabled("%d sondes (%d enterrées), %d triangles, %.0f ms", gi.bakedProbes, gi.buriedProbes, gi.bakedTriangles,
                                static_cast<double>(gi.bakeMilliseconds));
        else ImGui::TextDisabled("Pas encore cuit");
        if (gi.probesX * gi.probesY * gi.probesZ > 336)
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "Plus de 336 sondes : la grille sera réduite");
        ImGui::BeginDisabled(!s.render || !s.render->globalIllumination());
        if (ImGui::SmallButton("Recuire maintenant") && s.render && s.render->globalIllumination()) s.render->globalIllumination()->rebake();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Relance le calcul de la lumière indirecte (sinon automatique quand la scène ne bouge plus)");
        ImGui::PopID();
    } else if (info.name == "ParticleEmitter3D") {
        auto& em = *static_cast<ParticleEmitter3DComponent*>(comp);
        ImGui::PushID("particles3D");
        const auto* st = s.ctx.scene().registry().tryGet<ParticleState3DComponent>(e);
        ImGui::TextDisabled("%zu particules en vie%s", st ? st->particles.size() : usize{0},
                            s.ctx.playState() == PlayState::Edit ? " (aperçu en direct dans la vue)" : "");
        if (ImGui::SmallButton("Rejouer")) restartParticles3D(s.ctx.scene(), e);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Recommencer l'émission (utile pour les rafales)");
        ImGui::SameLine();
        ImGui::TextUnformatted("Préréglages :");
        for (ParticlePreset preset : kParticlePresets) {
            ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < 70.0f) ImGui::NewLine();
            if (ImGui::SmallButton(particlePresetName(preset))) {
                applyParticlePreset(em, preset);
                restartParticles3D(s.ctx.scene(), e);
                edit.changed = edit.committed = true;
            }
        }
        ImGui::PopID();
    } else if (info.name == "Terrain") {
        auto& tc = *static_cast<TerrainComponent*>(comp);
        ImGui::PushID("terrainTools");
        const u32 n = terrain::resolution(tc);
        const math::Aabb b = terrain::localBounds(tc);
        ImGui::TextDisabled("%u x %u sommets, %.2f m entre deux, hauteurs %.1f à %.1f m", n, n, static_cast<double>(terrain::spacing(tc)),
                            static_cast<double>(b.min.y), static_cast<double>(b.max.y));
        TerrainTool& tool = s.terrainTool;
        const bool editMode = s.ctx.playState() == PlayState::Edit;
        ImGui::BeginDisabled(!editMode);
        const bool wasActive = tool.active;
        if (wasActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kAmber));
            ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kGraphite950));
        }
        if (ImGui::Button(tool.active ? "Arrêter (Échap)" : "Sculpter / peindre dans la vue", {-FLT_MIN, 0})) {
            tool.active = !tool.active;
            s.focusViewport = tool.active;
        }
        if (wasActive) ImGui::PopStyleColor(2);
        struct BrushDef {
            terrain::Brush brush;
            const char* label;
            const char* tip;
        };
        static const BrushDef brushes[] = {{terrain::Brush::Raise, "Élever", "Monter le sol sous le pinceau (maintenir le clic)"},
                                           {terrain::Brush::Lower, "Abaisser", "Creuser"},
                                           {terrain::Brush::Smooth, "Lisser", "Adoucir les reliefs"},
                                           {terrain::Brush::Flatten, "Aplanir", "Ramener à la hauteur cible (Ctrl + clic : prendre la hauteur)"},
                                           {terrain::Brush::Paint, "Peindre", "Peindre la couche choisie"},
                                           {terrain::Brush::Hole, "Trou", "Découper le sol (grottes, tunnels) : ni rendu, ni collision, ni navigation"},
                                           {terrain::Brush::Fill, "Boucher", "Refermer les trous"}};
        for (const BrushDef& bd : brushes) {
            const bool sel = tool.settings.brush == bd.brush;
            if (sel) ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kSelect));
            if (ImGui::SmallButton(bd.label)) {
                tool.settings.brush = bd.brush;
                if (editMode) tool.active = true;
            }
            if (sel) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", bd.tip);
            ImGui::SameLine();
        }
        ImGui::NewLine();
        ImGui::SliderFloat("Rayon", &tool.settings.radius, 0.5f, std::max(2.0f, tc.size * 0.5f), "%.1f m");
        const bool heightBrush = tool.settings.brush == terrain::Brush::Raise || tool.settings.brush == terrain::Brush::Lower;
        ImGui::SliderFloat(heightBrush ? "Force (m/s)" : "Force", &tool.settings.strength, heightBrush ? 0.1f : 0.05f, heightBrush ? 20.0f : 1.0f, "%.2f");
        if (tool.settings.brush == terrain::Brush::Flatten) ImGui::DragFloat("Hauteur cible", &tool.settings.targetHeight, 0.05f, -1000.0f, 1000.0f, "%.2f m");
        if (tool.settings.brush == terrain::Brush::Paint) {
            const std::string* layers[] = {&tc.layer0, &tc.layer1, &tc.layer2, &tc.layer3};
            for (u32 l = 0; l < 4; ++l) {
                const std::string name = layers[l]->empty() ? "(vide)" : std::filesystem::path(*layers[l]).stem().string();
                if (ImGui::RadioButton((std::to_string(l) + " : " + name).c_str(), tool.settings.layer == l)) tool.settings.layer = l;
                if (l % 2 == 0) ImGui::SameLine();
            }
        }
        // Heightmap import / export (16-bit PNG, any image, or RAW .r16).
        static char hmPath[260] = "assets/heightmap.png";
        static float hmMin = 0.0f, hmMax = 20.0f;
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText("##heightmap", hmPath, sizeof hmPath);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
        ImGui::DragFloatRange2("Hauteurs (noir / blanc)", &hmMin, &hmMax, 0.1f, -1000.0f, 1000.0f, "%.1f m");
        if (ImGui::SmallButton("Importer la carte de hauteurs")) {
            const std::filesystem::path file = (s.ctx.hasProject() ? s.ctx.project().root() : std::filesystem::path{}) / hmPath;
            std::ifstream in(file, std::ios::binary);
            const std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), {});
            auto img = decodeHeightmap(bytes, file.filename().string());
            if (img && terrain::importHeightmap(tc, img.value().values, img.value().width, img.value().height, hmMin, hmMax)) s.ctx.commit("Import Heightmap");
            else AGR_LOG_WARN("Editor", "Carte de hauteurs : {}", img ? std::string("valeurs invalides") : img.error().message);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Exporter (.r16)")) {
            float lo = 0.0f, hi = 0.0f;
            const std::vector<u8> raw = terrain::exportHeightmapRaw(tc, lo, hi);
            std::filesystem::path file = (s.ctx.hasProject() ? s.ctx.project().root() : std::filesystem::path{}) / hmPath;
            file.replace_extension(".r16");
            std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            hmMin = lo, hmMax = hi;
            AGR_LOG_INFO("Editor", "Carte de hauteurs exportée : {} ({:.2f} à {:.2f} m)", file.string(), lo, hi);
        }
        if (ImGui::Button("Tout aplanir")) ImGui::OpenPopup("##flattenAll");
        if (ImGui::BeginPopup("##flattenAll")) {
            ImGui::TextUnformatted("Remettre tout le terrain à plat (hauteur 0) ?");
            if (ImGui::Button("Aplanir")) {
                std::fill(tc.heights.begin(), tc.heights.end(), 0);
                s.ctx.commit("Flatten Terrain");
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    } else if (info.name == "Tilemap") {
        auto& tm = *static_cast<TilemapComponent*>(comp);
        ImGui::PushID("tilemapTools");
        u32 painted = 0;
        for (i32 t : tm.tiles) painted += t >= 0 ? 1u : 0u;
        ImGui::TextDisabled("%u x %u cellules, %u peintes", tm.width, tm.height, painted);
        const SpriteSheet* sheet = sheetOrMessage(s, tm.tileset);
        if (!sheet) {
            if (tm.tileset.empty()) ImGui::TextDisabled("Déposez une feuille (.agrsheet) dans « Tileset » pour peindre.");
            ImGui::PopID();
            return edit;
        }
        TilemapBrush& brush = s.brush;
        const bool editMode = s.ctx.playState() == PlayState::Edit;
        ImGui::BeginDisabled(!editMode);
        const bool wasActive = brush.active;  // style pushes must match even if the button toggles it
        if (wasActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kAmber));
            ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kGraphite950));
        }
        if (ImGui::Button(brush.active ? "Arrêter de peindre (Échap)" : "Peindre dans la vue", {-FLT_MIN, 0})) {
            brush.active = !brush.active;
            s.focusViewport = brush.active;
        }
        if (wasActive) ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
        struct ToolDef {
            TilemapBrush::Tool tool;
            const char* label;
            const char* tip;
        };
        static const ToolDef tools[] = {{TilemapBrush::Tool::Paint, "Pinceau", "Peindre (glisser pour tracer) - B"},
                                        {TilemapBrush::Tool::Erase, "Gomme", "Effacer - E"},
                                        {TilemapBrush::Tool::Rect, "Rectangle", "Remplir un rectangle (glisser) - U"},
                                        {TilemapBrush::Tool::Fill, "Remplissage", "Remplir la zone contiguë - G"},
                                        {TilemapBrush::Tool::Pick, "Pipette", "Prendre la tuile cliquée - I"}};
        for (const ToolDef& t : tools) {
            const bool sel = brush.tool == t.tool;
            if (sel) ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kSelect));
            if (ImGui::SmallButton(t.label)) {
                brush.tool = t.tool;
                if (editMode) brush.active = true;
            }
            if (sel) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", t.tip);
            ImGui::SameLine();
        }
        ImGui::NewLine();
        // Palette: every frame of the tileset; the selected one is outlined in amber.
        const float cell = 34.0f;
        const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (cell + ImGui::GetStyle().ItemSpacing.x)));
        ImGui::BeginChild("##palette", {0, std::min(220.0f, (cell + 6.0f) * std::ceil(static_cast<float>(sheet->frames.size()) / static_cast<float>(columns)) + 8.0f)},
                          ImGuiChildFlags_Borders);
        for (u32 i = 0; i < sheet->frames.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (i % static_cast<u32>(columns)) ImGui::SameLine();
            const math::Vec4 uv = sheet->uv(i);
            const bool sel = brush.tile == static_cast<i32>(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::ImageButton("##t", ImTextureRef(s.thumbnail(sheet->texture)), {cell, cell}, {uv.x, uv.y}, {uv.z, uv.w})) {
                brush.tile = static_cast<i32>(i);
                if (brush.tool == TilemapBrush::Tool::Erase || brush.tool == TilemapBrush::Tool::Pick) brush.tool = TilemapBrush::Tool::Paint;
                if (editMode) brush.active = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s (%u)", sheet->frames[i].name.c_str(), i);
            if (sel) {
                const ImVec2 q = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRect(p, q, palette::kAmber, 3.0f, 2.0f);
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (ImGui::Button("Tout effacer") && painted > 0) {
            std::fill(tm.tiles.begin(), tm.tiles.end(), -1);
            edit.changed = edit.committed = true;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Annulable avec Ctrl+Z");
        ImGui::PopID();
    } else if (info.name == "MeshRenderer") {
        auto& mr = *static_cast<MeshRendererComponent*>(comp);
        ImGui::PushID("meshTools");
        if (!mr.model.empty()) {
            const ModelAsset* model = s.models() ? s.models()->get(mr.model) : nullptr;
            if (!model || model->state == AssetState::Loading) {
                ImGui::TextDisabled("Modèle en cours de chargement...");
            } else if (model->state == AssetState::Failed) {
                ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kError));
                ImGui::TextWrapped("Modèle non chargé : %s", model->error.c_str());
                ImGui::PopStyleColor();
            } else {
                const bool valid = mr.meshIndex >= 0 && static_cast<usize>(mr.meshIndex) < model->meshes.size();
                if (valid) {
                    const ModelAsset::Mesh& mesh = model->meshes[static_cast<usize>(mr.meshIndex)];
                    ImGui::TextDisabled("Maillage « %s » : %u sommets, %u triangles, %zu matériau(x)", mesh.name.c_str(), mesh.vertexCount,
                                        mesh.indexCount / 3, mesh.submeshes.size());
                } else {
                    ImGui::TextColored(palette::toVec4(palette::kWarning), "meshIndex hors limites (le modèle a %zu maillage(s))",
                                       model->meshes.size());
                }
                if (!model->warnings.empty()) {
                    ImGui::TextColored(palette::toVec4(palette::kWarning), "%zu avertissement(s) d'import", model->warnings.size());
                    if (ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();
                        for (const std::string& w : model->warnings) ImGui::BulletText("%s", w.c_str());
                        ImGui::EndTooltip();
                    }
                }
            }
        }
        if (!mr.material.empty() && ImGui::SmallButton("Modifier le matériau")) {
            s.inspectedAsset = mr.material;
            s.ctx.selection().clear();
        }
        ImGui::PopID();
    } else if (info.name == "Script") {
        auto& sc = *static_cast<ScriptComponent*>(comp);
        auto* plugin = s.engine.service<ScriptPlugin>();
        if (sc.script.empty() || !plugin) {
            ImGui::TextDisabled("Glissez un fichier .lua ou .agrlogic dans « Script ».");
            return edit;
        }
        ImGui::PushID("scriptTools");
        if (sc.script.size() > 9 && sc.script.compare(sc.script.size() - 9, 9, ".agrlogic") == 0 && ImGui::SmallButton("Éditer la logique visuelle"))
            s.openLogicRequest = sc.script;
        if (sc.script.size() > 4 && sc.script.compare(sc.script.size() - 4, 4, ".lua") == 0 && ImGui::SmallButton("Éditer le script"))
            s.openScriptRequest = sc.script;
        const ScriptInfo si = plugin->scripts()->describe(sc.script);
        if (!si.valid) {
            ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kError));
            ImGui::TextWrapped("%s", si.error.empty() ? "Script introuvable" : si.error.c_str());
            ImGui::PopStyleColor();
        } else {
            nlohmann::json values = nlohmann::json::parse(sc.properties.empty() ? "{}" : sc.properties, nullptr, false);
            if (!values.is_object()) values = nlohmann::json::object();
            bool changed = false, commit = false;
            if (!si.properties.empty() && beginPropertyTable("##scriptProps")) {
                for (const ScriptProperty& p : si.properties) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    label(p.name.c_str(), "Propriété déclarée par le script (properties = { ... })");
                    ImGui::PushID(p.name.c_str());
                    const auto it = values.find(p.name);
                    switch (p.type) {
                        case ScriptProperty::Type::Number: {
                            float v = static_cast<float>(it != values.end() && it->is_number() ? it->get<double>() : p.number);
                            if (ImGui::DragFloat("##v", &v, 0.05f)) {
                                values[p.name] = v;
                                changed = true;
                            }
                            commit |= ImGui::IsItemDeactivatedAfterEdit();
                            break;
                        }
                        case ScriptProperty::Type::Boolean: {
                            bool v = it != values.end() && it->is_boolean() ? it->get<bool>() : p.boolean;
                            if (ImGui::Checkbox("##v", &v)) {
                                values[p.name] = v;
                                changed = commit = true;
                            }
                            break;
                        }
                        case ScriptProperty::Type::String: {
                            std::string v = it != values.end() && it->is_string() ? it->get<std::string>() : p.string;
                            if (ImGui::InputText("##v", &v)) {
                                values[p.name] = v;
                                changed = true;
                            }
                            commit |= ImGui::IsItemDeactivatedAfterEdit();
                            break;
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (changed) sc.properties = values.dump();
            edit.changed |= changed;
            edit.committed |= commit;
            std::string callbacks;
            for (const std::string& c : si.callbacks) callbacks += (callbacks.empty() ? "" : ", ") + c;
            ImGui::TextDisabled("Fonctions : %s", callbacks.empty() ? "(aucune)" : callbacks.c_str());

            // ---- Signals (Godot's Node > Signals dock): this entity's signals -> another script's function.
            Scene& scene = s.ctx.scene();
            std::vector<SignalConnection> conns = parseSignalConnections(sc.connections);
            ImGui::SeparatorText(si.signals.empty() ? "Signaux" : ("Signaux (" + std::to_string(si.signals.size()) + " déclarés)").c_str());
            int removeAt = -1;
            for (usize ci = 0; ci < conns.size(); ++ci) {
                const SignalConnection& c = conns[ci];
                const ecs::Entity target = scene.findByUuid(c.target);
                bool ok = !target.isNull();
                std::string targetName = ok ? scene.nameOf(target) : std::string("(entité supprimée)");
                if (ok) {  // the function must exist in the target's script
                    const auto* tsc = scene.registry().tryGet<ScriptComponent>(target);
                    const ScriptInfo ti = tsc ? plugin->scripts()->describe(tsc->script) : ScriptInfo{};
                    ok = ti.valid && std::find(ti.callbacks.begin(), ti.callbacks.end(), c.function) != ti.callbacks.end();
                }
                ImGui::PushID(static_cast<int>(ci));
                if (ImGui::SmallButton("x")) removeAt = static_cast<int>(ci);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Déconnecter");
                ImGui::SameLine();
                const std::string text = c.signal + "  ->  " + targetName + " : " + c.function + "()";
                if (ok) ImGui::TextUnformatted(text.c_str());
                else ImGui::TextColored(palette::toVec4(palette::kWarning), "%s  (introuvable)", text.c_str());
                if (ImGui::IsItemClicked() && !target.isNull()) s.ctx.selection().set(c.target);
                ImGui::PopID();
            }
            if (removeAt >= 0) {
                conns.erase(conns.begin() + removeAt);
                sc.connections = formatSignalConnections(conns);
                edit.changed = edit.committed = true;
            }
            static std::string newSignal, newFunction;
            static Uuid newTarget;
            if (ImGui::SmallButton("Connecter un signal...")) {
                newSignal = si.signals.empty() ? std::string() : si.signals.front();
                newTarget = Uuid{};
                newFunction.clear();
                ImGui::OpenPopup("connectSignal");
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("Quand cette entité émet le signal (self.entity:emit), la fonction choisie du script cible est appelée avec ses arguments");
            if (ImGui::BeginPopup("connectSignal")) {
                ImGui::TextUnformatted("Signal");
                ImGui::SetNextItemWidth(260);
                if (ImGui::BeginCombo("##sig", newSignal.empty() ? "(choisir ou écrire)" : newSignal.c_str())) {
                    for (const std::string& sg : si.signals)
                        if (ImGui::Selectable(sg.c_str(), sg == newSignal)) newSignal = sg;
                    ImGui::EndCombo();
                }
                ImGui::SetNextItemWidth(260);
                ImGui::InputTextWithHint("##sigName", "ou un nom libre", &newSignal);
                ImGui::TextUnformatted("Entité cible (avec un script)");
                const ecs::Entity cur = scene.findByUuid(newTarget);
                ImGui::SetNextItemWidth(260);
                if (ImGui::BeginCombo("##target", cur.isNull() ? "(choisir)" : scene.nameOf(cur).c_str())) {
                    scene.registry().view<ScriptComponent>().each([&](ecs::Entity te, ScriptComponent& tsc) {
                        if (tsc.script.empty()) return;
                        ImGui::PushID(static_cast<int>(te.index));
                        const Uuid id = scene.uuidOf(te);
                        if (ImGui::Selectable(scene.nameOf(te).c_str(), id == newTarget)) {
                            newTarget = id;
                            newFunction.clear();
                        }
                        ImGui::PopID();
                    });
                    ImGui::EndCombo();
                }
                std::vector<std::string> functions;
                if (!cur.isNull())
                    if (const auto* tsc = scene.registry().tryGet<ScriptComponent>(cur)) {
                        const ScriptInfo ti = plugin->scripts()->describe(tsc->script);
                        static const char* kLifecycle[] = {"onStart", "onUpdate", "onFixedUpdate", "onDestroy", "onSave", "onLoad"};
                        for (const std::string& f : ti.callbacks)
                            if (std::find(std::begin(kLifecycle), std::end(kLifecycle), f) == std::end(kLifecycle)) functions.push_back(f);
                    }
                ImGui::TextUnformatted("Fonction appelée");
                ImGui::SetNextItemWidth(260);
                ImGui::BeginDisabled(cur.isNull());
                if (ImGui::BeginCombo("##fn", newFunction.empty() ? "(choisir)" : newFunction.c_str())) {
                    for (const std::string& f : functions)
                        if (ImGui::Selectable(f.c_str(), f == newFunction)) newFunction = f;
                    if (functions.empty()) ImGui::TextDisabled("Le script cible n'a pas de fonction (hors onStart...)");
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();
                const bool valid = !newSignal.empty() && newSignal.find_first_of(">\n") == std::string::npos && !cur.isNull() && !newFunction.empty();
                ImGui::BeginDisabled(!valid);
                if (ImGui::Button("Connecter", {120, 0})) {
                    SignalConnection c{newSignal, newTarget, newFunction};
                    if (std::find(conns.begin(), conns.end(), c) == conns.end()) {
                        conns.push_back(c);
                        sc.connections = formatSignalConnections(conns);
                        edit.changed = edit.committed = true;
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Annuler", {120, 0})) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            (void)e;
        }
        if (ImGui::SmallButton("Ouvrir le fichier") && s.ctx.hasProject()) {
            const std::string rel = sc.script.rfind("assets://", 0) == 0 ? sc.script.substr(9) : sc.script;
            const std::string url = "file://" + std::filesystem::absolute(s.ctx.project().assetsDirectory() / rel).generic_string();
            if (!SDL_OpenURL(url.c_str())) s.notify(std::string("Impossible d'ouvrir : ") + SDL_GetError());
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("Ouvre le script dans l'éditeur de texte du système ; il est rechargé à chaud quand vous l'enregistrez");
        ImGui::PopID();
    } else if (info.name == "GridMap") {
        auto& g = *static_cast<GridMapComponent*>(comp);
        ImGui::PushID("gridTools");
        const auto palette = gridMapPalette(g);
        for (usize i = 0; i < palette.size(); ++i) {
            if (i) ImGui::SameLine();
            const std::string label = palette[i].rfind("assets://", 0) == 0 ? palette[i].substr(palette[i].find_last_of('/') + 1) : palette[i];
            if (ImGui::Selectable((label + "##p" + std::to_string(i)).c_str(), g.item == static_cast<i32>(i), 0, ImGui::CalcTextSize(label.c_str()))) {
                g.item = static_cast<i32>(i);
                s.gridErase = false;
            }
        }
        if (ImGui::Button(s.gridPaint ? "Arrêter de peindre" : "Peindre dans la vue")) s.gridPaint = !s.gridPaint;
        ImGui::SameLine();
        ImGui::Checkbox("Gommer (E)", &s.gridErase);
        ImGui::TextDisabled("Étage %d (Page préc. / suiv.) · clic : poser · glisser : remplir · Échap : arrêter", g.floor);
        ImGui::TextDisabled("%zu pièce(s)", s.ctx.scene().children(e).size());
        ImGui::PopID();
    } else if (info.name == "AudioSource") {
        auto& as = *static_cast<AudioSourceComponent*>(comp);
        ImGui::PushID("audioTools");
        if (!s.audio || !s.audio->audio().initialized()) {
            ImGui::TextDisabled("Audio indisponible.");
        } else if (as.clip.empty()) {
            ImGui::TextDisabled("Glissez un fichier audio (.wav, .ogg, .mp3, .flac) dans « Clip ».");
        } else {
            AudioSystem& audio = s.audio->audio();
            static VoiceId preview = 0;  // one preview at a time, on the Interface bus
            auto duration = audio.clipDuration(as.clip);
            if (!duration) {
                ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kError));
                ImGui::TextWrapped("%s", duration.error().message.c_str());
                ImGui::PopStyleColor();
            } else {
                const bool playing = preview != 0 && audio.isPlaying(preview);
                if (ImGui::SmallButton(playing ? "Arrêter" : "Écouter")) {
                    if (playing) {
                        audio.stop(preview);
                        preview = 0;
                    } else {
                        PlayParams p;
                        p.bus = AudioBus::Interface;
                        p.volume = as.volume;
                        p.pitch = as.pitch;
                        p.stream = as.stream;
                        auto v = audio.play(as.clip, p);
                        preview = v ? v.value() : 0;
                        if (!v) s.notify(v.error().message);
                    }
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%.2f s%s", duration.value(), as.loop ? ", en boucle" : "");
            }
        }
        ImGui::PopID();
    } else if (info.name == "UIRect") {
        auto& r = *static_cast<UIRectComponent*>(comp);
        ImGui::PushID("uiRectTools");
        ImGui::TextDisabled("Ancres (colonne : gauche, centre, droite, étirer ; ligne : haut, milieu, bas, étirer)");
        static const float stops[4] = {0.0f, 0.5f, 1.0f, -1.0f};  // -1 = stretch
        const float cell = ImGui::GetFrameHeight();
        auto isPreset = [&](float sx, float sy) {
            auto axis = [](float stop, float mn, float mx) { return stop < 0 ? (mn == 0.0f && mx == 1.0f) : (mn == stop && mx == stop); };
            return axis(sx, r.anchorMin.x, r.anchorMax.x) && axis(sy, r.anchorMin.y, r.anchorMax.y);
        };
        float scale = 1.0f;
        if (s.ui) scale = std::max(1e-3f, s.ui->ui().canvasScale(s.ui->ui().canvasOf(e)));
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                if (col) ImGui::SameLine(0, 2);
                ImGui::PushID(row * 4 + col);
                const bool active = isPreset(stops[col], stops[row]);
                if (active) ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kAmber));
                const char* glyph = stops[col] < 0 && stops[row] < 0 ? "+" : stops[col] < 0 ? "-" : stops[row] < 0 ? "|" : ".";
                if (ImGui::Button(glyph, {cell, cell})) {
                    // Keeps the element's on-screen size where possible.
                    const math::Vec2 pixelSize{r.screenRect.z / scale, r.screenRect.w / scale};
                    for (int axis = 0; axis < 2; ++axis) {
                        const float stop = stops[axis == 0 ? col : row];
                        float& mn = axis == 0 ? r.anchorMin.x : r.anchorMin.y;
                        float& mx = axis == 0 ? r.anchorMax.x : r.anchorMax.y;
                        float& pv = axis == 0 ? r.pivot.x : r.pivot.y;
                        float& pos = axis == 0 ? r.position.x : r.position.y;
                        float& sz = axis == 0 ? r.size.x : r.size.y;
                        const bool wasStretch = mn != mx;
                        if (stop < 0) {
                            mn = 0.0f, mx = 1.0f, pv = 0.5f, pos = 0.0f, sz = 0.0f;
                        } else {
                            if (wasStretch) sz = axis == 0 ? pixelSize.x : pixelSize.y;
                            mn = mx = pv = stop;
                            pos = 0.0f;
                        }
                    }
                    edit.changed = edit.committed = true;
                }
                if (active) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        if (r.screenRect.z > 0.0f)
            ImGui::TextDisabled("À l'écran : %.0f x %.0f px (vue Jeu)", r.screenRect.z, r.screenRect.w);
        else
            ImGui::TextDisabled("Placez cet élément sous un Canvas ; il s'affiche dans la vue Jeu.");
        ImGui::PopID();
    } else if (info.name == "Animator") {
        auto& an = *static_cast<AnimatorComponent*>(comp);
        ImGui::PushID("animatorTools");
        if (s.animation && !an.controller.empty()) {
            auto ctrl = s.animation->animation().library().controller(an.controller);
            if (!ctrl) {
                ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kError));
                ImGui::TextWrapped("%s", ctrl.error().message.c_str());
                ImGui::PopStyleColor();
            } else {
                for (const std::string& problem : ctrl.value()->validate())
                    ImGui::TextColored(palette::toVec4(palette::kWarning), "%s", problem.c_str());
                if (s.ctx.playState() != PlayState::Edit) {
                    ImGui::Text("État : %s (%.1f s)", s.animation->animation().currentState(e).c_str(), s.animation->animation().stateTime(e));
                    for (const AnimatorParameter& p : ctrl.value()->parameters) {
                        const auto v = s.animation->animation().parameter(scene, e, p.name);
                        ImGui::BulletText("%s = %.2f", p.name.c_str(), v.value_or(0.0f));
                    }
                }
            }
        }
        // Clips of an imported model below this entity ("<model>#<clip>").
        std::string modelUri;
        std::function<void(ecs::Entity)> findModel = [&](ecs::Entity x) {
            if (!modelUri.empty()) return;
            if (const auto* mr = reg.tryGet<MeshRendererComponent>(x); mr && !mr->model.empty()) modelUri = mr->model;
            scene.forEachChild(x, [&](ecs::Entity c) { findModel(c); });
        };
        findModel(e);
        if (!modelUri.empty() && s.models()) {
            const ModelAsset* model = s.models()->get(modelUri);
            if (model && !model->animationNames.empty()) {
                const std::string current = an.clip.rfind(modelUri + "#", 0) == 0 ? an.clip.substr(modelUri.size() + 1) : std::string("(autre)");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##modelClips", ("Clip du modèle : " + current).c_str())) {
                    for (const std::string& name : model->animationNames)
                        if (ImGui::Selectable(name.c_str(), name == current)) {
                            an.clip = modelUri + "#" + name;
                            edit.changed = edit.committed = true;
                        }
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Animations importées avec le modèle ; utilisables aussi dans une machine à états (%s#Nom)", modelUri.c_str());
            }
        }
        if (ImGui::SmallButton("Timeline")) s.showAnimation = true;
        ImGui::SameLine();
        if (ImGui::SmallButton("Machine à états")) s.showStateMachine = true;
        ImGui::PopID();
    } else if (info.name == "ParticleEmitter2D") {
        const auto* state = reg.tryGet<ParticleState2DComponent>(e);
        ImGui::TextDisabled("%zu particules actives", state ? state->particles.size() : usize{0});
        ImGui::SameLine();
        if (ImGui::SmallButton("Redémarrer")) restartParticles2D(scene, e);
    }
    return edit;
}

bool beginPropertyTable(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.5f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

bool containsCaseless(std::string text, std::string needle) {
    auto lower = [](std::string& v) {
        std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    };
    lower(text);
    lower(needle);
    return text.find(needle) != std::string::npos;
}

} // namespace

namespace {

/// Texture slot of a material: thumbnail, URI, drop target, clear button. Returns true when changed.
bool textureSlot(EditorShared& s, const char* label, std::string& uri, const char* tooltip) {
    bool changed = false;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tooltip);
    ImGui::TableNextColumn();
    const float thumb = ImGui::GetFrameHeight();
    if (!uri.empty()) {
        ImGui::Image(ImTextureRef(s.thumbnail(uri)), {thumb, thumb});
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(-thumb - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputTextWithHint("##uri", "Glisser une image ici", &uri);
    changed |= ImGui::IsItemDeactivatedAfterEdit();
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
            uri = static_cast<const char*>(p->Data);
            changed = true;
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::SameLine();
    if (ImGui::Button("x", {thumb, 0}) && !uri.empty()) {
        uri.clear();
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

} // namespace

void InspectorPanel::drawMaterialAsset(EditorShared& s, const MaterialPreview& preview) {
    const std::string uri = s.inspectedAsset;
    MaterialLibrary* lib = s.materials();
    if (!lib) {
        ImGui::TextDisabled("Pas de rendu : matériaux indisponibles.");
        return;
    }
    if (m_materialUri != uri) {
        const MaterialData* m = lib->get(uri);
        if (!m) {
            ImGui::TextColored(palette::toVec4(palette::kWarning), "Matériau illisible : %s (voir la console)", uri.c_str());
            return;
        }
        m_material = *m;
        m_materialUri = uri;
    }
    s.previewMaterial = uri;
    ImGui::PushFont(s.fonts.semibold, 0.0f);
    ImGui::TextUnformatted(uri.substr(uri.find_last_of('/') + 1).c_str());
    ImGui::PopFont();
    ImGui::TextDisabled("Matériau PBR (métal / rugosité)");
    // Preview sphere (rendered by MaterialPreview before the UI pass).
    if (const rhi::TextureHandle tex = preview.texture(s)) {
        const float w = std::min(ImGui::GetContentRegionAvail().x, 220.0f);
        const bool flip = s.device() && s.device()->info().renderTargetsFlipY;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - w) * 0.5f);
        ImGui::Image(ImTextureRef(ImGuiRenderer::toImTextureOpaque(tex)), {w, w}, {0, flip ? 1.0f : 0.0f}, {1, flip ? 0.0f : 1.0f});
    }
    MaterialData& m = m_material;
    bool changed = false, commit = false;
    auto track = [&] {
        changed |= ImGui::IsItemEdited();
        commit |= ImGui::IsItemDeactivatedAfterEdit();
    };
    auto row = [](const char* label, const char* tip = nullptr) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    };
    if (beginPropertyTable("##material")) {
        row("Nom");
        ImGui::InputText("##name", &m.name);
        track();
        row("Couleur de base");
        ImGui::ColorEdit4("##base", &m.baseColor.x, ImGuiColorEditFlags_AlphaPreviewHalf);
        track();
        commit |= textureSlot(s, "Texture de base", m.baseColorTexture, "Couleur (sRGB), alpha = opacité");
        row("Métallique");
        ImGui::SliderFloat("##metal", &m.metallic, 0.0f, 1.0f, "%.2f");
        track();
        row("Rugosité");
        ImGui::SliderFloat("##rough", &m.roughness, 0.0f, 1.0f, "%.2f");
        track();
        commit |= textureSlot(s, "Métal / rugosité", m.metallicRoughnessTexture, "Texture linéaire : vert = rugosité, bleu = métal (glTF)");
        commit |= textureSlot(s, "Normal map", m.normalTexture, "Espace tangent, vert vers le haut (convention OpenGL / glTF)");
        row("Intensité normale");
        ImGui::SliderFloat("##nscale", &m.normalScale, 0.0f, 2.0f, "%.2f");
        track();
        commit |= textureSlot(s, "Occlusion", m.occlusionTexture, "Texture linéaire : rouge = occlusion ambiante");
        row("Force occlusion");
        ImGui::SliderFloat("##ao", &m.occlusionStrength, 0.0f, 1.0f, "%.2f");
        track();
        row("Émission");
        ImGui::ColorEdit3("##emissive", &m.emissive.x);
        track();
        row("Intensité émission");
        ImGui::DragFloat("##eint", &m.emissiveIntensity, 0.05f, 0.0f, 100.0f, "%.2f");
        track();
        commit |= textureSlot(s, "Texture émission", m.emissiveTexture, nullptr);
        row("Transparence");
        static const char* modes[] = {"Opaque", "Découpe (alpha test)", "Fondu (transparent)"};
        int mode = static_cast<int>(m.alphaMode);
        if (ImGui::Combo("##alpha", &mode, modes, 3)) {
            m.alphaMode = static_cast<AlphaMode>(mode);
            commit = true;
        }
        if (m.alphaMode == AlphaMode::Mask) {
            row("Seuil alpha");
            ImGui::SliderFloat("##cutoff", &m.alphaCutoff, 0.0f, 1.0f, "%.2f");
            track();
        }
        row("Double face", "Affiche aussi l'arrière des faces (feuillages, tissus)");
        commit |= ImGui::Checkbox("##double", &m.doubleSided);
        row("Sans éclairage", "Affiche la couleur telle quelle (interfaces 3D, écrans)");
        commit |= ImGui::Checkbox("##unlit", &m.unlit);
        // ---- stylized shading (cartoon) and outline
        row("Éclairage", "Standard : physique (PBR). Cartoon : paliers de lumière, ombres teintées, reflet net, liseré");
        {
            static const char* models[] = {"Standard (PBR)", "Cartoon (toon)"};
            int model = static_cast<int>(m.shading);
            if (ImGui::Combo("##shading", &model, models, 2)) {
                m.shading = static_cast<ShadingModel>(model);
                commit = true;
            }
        }
        if (m.shading == ShadingModel::Toon) {
            row("Paliers", "Nombre de niveaux de lumière entre l'ombre et la pleine lumière");
            ImGui::SliderInt("##bands", &m.toonBands, 1, 8);
            track();
            row("Douceur des bords");
            ImGui::SliderFloat("##tsoft", &m.toonSoftness, 0.0f, 0.5f, "%.2f");
            track();
            row("Couleur de l'ombre", "Teinte du côté à l'ombre et des ombres portées (multipliée par la couleur de base)");
            ImGui::ColorEdit3("##shadowc", &m.shadowColor.x);
            track();
            row("Reflet", "Taille de la tache de lumière nette (0 : aucune)");
            ImGui::SliderFloat("##spec", &m.specularSize, 0.0f, 1.0f, "%.2f");
            track();
            row("Liseré", "Lumière sur le contour de l'objet (0 : aucun)");
            ImGui::SliderFloat("##rim", &m.rimStrength, 0.0f, 2.0f, "%.2f");
            track();
            if (m.rimStrength > 0.0f) {
                row("Largeur du liseré");
                ImGui::SliderFloat("##rimw", &m.rimWidth, 0.0f, 1.0f, "%.2f");
                track();
                row("Couleur du liseré");
                ImGui::ColorEdit3("##rimc", &m.rimColor.x);
                track();
            }
        }
        row("Contour", "Épaisseur du contour en pixels (0 : aucun). Idéal sur des modèles aux normales lisses");
        ImGui::SliderFloat("##outline", &m.outlineWidth, 0.0f, 8.0f, "%.1f px");
        track();
        if (m.outlineWidth > 0.0f) {
            row("Couleur du contour");
            ImGui::ColorEdit3("##outlinec", &m.outlineColor.x);
            track();
        }
        row("Répétition UV");
        dragAxes("uvs", &m.uvScale.x, 2, 0.01f, 0.0f, 0.0f, "%.2f");
        track();
        row("Décalage UV");
        dragAxes("uvo", &m.uvOffset.x, 2, 0.01f, 0.0f, 0.0f, "%.2f");
        track();
        // ---- custom shader (.agrshader) and its parameters
        row("Shader", "Shader de surface (.agrshader) : code GLSL appliqué après les réglages ci-dessus");
        {
            const float button = ImGui::CalcTextSize("Éditer").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            ImGui::SetNextItemWidth(-(button + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x * 2.0f));
            ImGui::InputTextWithHint("##shader", "Standard (glisser un .agrshader ici)", &m.shader);
            commit |= ImGui::IsItemDeactivatedAfterEdit();
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
                    const std::string dropped = static_cast<const char*>(p->Data);
                    if (dropped.ends_with(kShaderExtension)) {
                        m.shader = dropped;
                        commit = true;
                    } else {
                        s.notify("Seuls les fichiers .agrshader sont des shaders");
                    }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(m.shader.empty());
            if (ImGui::Button("Éditer")) s.openShaderRequest = m.shader;
            ImGui::SameLine();
            if (ImGui::Button("x", {ImGui::GetFrameHeight(), 0})) {
                m.shader.clear();
                commit = true;
            }
            ImGui::EndDisabled();
        }
        const ShaderAsset* shader = m.shader.empty() || !s.shaders() ? nullptr : s.shaders()->get(m.shader);
        if (!m.shader.empty() && !shader) {
            row("");
            ImGui::TextColored(palette::toVec4(palette::kWarning), "Shader introuvable : rendu standard");
        }
        if (shader) {
            const Renderer::ShaderStatus status = s.renderer() ? s.renderer()->shaderStatus(m.shader) : Renderer::ShaderStatus{};
            if (!status.usable) {
                row("");
                ImGui::TextColored(palette::toVec4(palette::kWarning), "%zu erreur(s) dans le shader : rendu standard",
                                   status.diagnostics.size());
            }
            for (const ShaderParam& p : shader->parsed.params) {
                ImGui::PushID(p.name.c_str());
                if (p.type == ShaderParamType::Texture) {
                    std::string image = m.shaderTextures.count(p.name) ? m.shaderTextures[p.name] : p.defaultTexture;
                    if (textureSlot(s, p.name.c_str(), image, p.srgb ? "Image en couleur (sRGB)" : "Image de données (linéaire)")) {
                        if (image == p.defaultTexture) m.shaderTextures.erase(p.name);
                        else m.shaderTextures[p.name] = image;
                        commit = true;
                    }
                    ImGui::PopID();
                    continue;
                }
                const auto found = m.shaderParams.find(p.name);
                math::Vec4 v = found != m.shaderParams.end() ? found->second : p.defaultValue;
                row(p.name.c_str(), found != m.shaderParams.end() ? "Valeur propre à ce matériau (clic droit : valeur du shader)"
                                                                  : "Valeur par défaut du shader");
                bool edited = false;
                switch (p.type) {
                    case ShaderParamType::Float:
                        if (p.rangeMax > p.rangeMin) edited = ImGui::SliderFloat("##v", &v.x, p.rangeMin, p.rangeMax, "%.3f");
                        else edited = ImGui::DragFloat("##v", &v.x, 0.01f, 0.0f, 0.0f, "%.3f");
                        break;
                    case ShaderParamType::Vec2: edited = dragAxes("v", &v.x, 2, 0.01f, 0.0f, 0.0f, "%.3f"); break;
                    case ShaderParamType::Vec3: edited = dragAxes("v", &v.x, 3, 0.01f, 0.0f, 0.0f, "%.3f"); break;
                    case ShaderParamType::Vec4: edited = dragAxes("v", &v.x, 4, 0.01f, 0.0f, 0.0f, "%.3f"); break;
                    case ShaderParamType::Color: edited = ImGui::ColorEdit4("##v", &v.x, ImGuiColorEditFlags_AlphaPreviewHalf); break;
                    case ShaderParamType::Texture: break;
                }
                track();
                if (edited) m.shaderParams[p.name] = v;
                if (found != m.shaderParams.end() && ImGui::BeginPopupContextItem("##reset")) {
                    if (ImGui::MenuItem("Revenir à la valeur du shader")) {
                        m.shaderParams.erase(p.name);
                        commit = true;
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
    if (changed) lib->preview(uri, m);  // live preview while dragging
    if (commit) {
        // In the undo history (Ctrl+Z puts the previous file back).
        auto before = s.engine.vfs().readText(uri);
        if (Status st = lib->save(uri, m); !st) s.notify("Enregistrement impossible : " + st.error().message);
        else if (before) s.ctx.commitAssetFile("Matériau " + uri.substr(uri.find_last_of('/') + 1), uri, before.value(), materialToJson(m));
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Enregistré automatiquement dans le fichier (Ctrl+Z annule).");
    ImGui::TextDisabled("Glissez le matériau sur un objet de la scène pour l'appliquer.");
}

void InspectorPanel::draw(EditorShared& s, const MaterialPreview& preview) {
    if (!ImGui::Begin("Inspecteur")) {
        ImGui::End();
        return;
    }
    Scene& scene = s.ctx.scene();
    const auto selected = s.ctx.selection().entities(scene);
    if (!selected.empty()) {
        s.inspectedAsset.clear();
        m_materialUri.clear();
    }
    if (selected.empty()) {
        if (!s.inspectedAsset.empty() && s.inspectedAsset.ends_with(kMaterialExtension)) drawMaterialAsset(s, preview);
        else ImGui::TextDisabled("Sélectionnez une entité dans la hiérarchie ou la vue.");
        ImGui::End();
        return;
    }
    const ecs::Entity e = scene.findByUuid(s.ctx.selection().primary());
    if (e.isNull()) {
        ImGui::End();
        return;
    }
    auto& reg = scene.registry();
    const Uuid id = scene.uuidOf(e);
    Edit total;

    // Multi-selection: the components every selected entity has; an edited field is copied to all.
    std::vector<ecs::Entity> others;
    for (ecs::Entity o : selected)
        if (o != e) others.push_back(o);
    if (!others.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kAmber));
        ImGui::TextWrapped("%zu entités sélectionnées : les composants communs sont affichés, une valeur modifiée est appliquée à toutes "
                           "(« ≠ » : valeurs différentes).",
                           selected.size());
        ImGui::PopStyleColor();
    }

    // ---- header: active, name, layer, id
    auto& state = reg.get<StateComponent>(e);
    if (ImGui::Checkbox("##active", &state.active)) {
        total.changed = total.committed = true;
        for (ecs::Entity o : others) reg.get<StateComponent>(o).active = state.active;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Active (les entités inactives et leurs enfants sont ignorées)");
    ImGui::SameLine();
    ImGui::PushFont(s.fonts.semibold, 0.0f);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##name", &reg.get<NameComponent>(e).name);
    total.track();
    ImGui::PopFont();
    ImGui::TextDisabled("ID %s", id.toString().c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("  Calque");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70);
    int layer = static_cast<int>(state.layer);
    if (ImGui::DragInt("##layer", &layer, 0.2f, 0, 31)) state.layer = static_cast<u32>(std::clamp(layer, 0, 31));
    total.track();
    ImGui::Spacing();

    // ---- Prefab instance: source, number of changes, apply / revert / unpack.
    if (const auto* pic = reg.tryGet<PrefabInstanceComponent>(e)) {
        static Uuid countFor{};
        static u32 countFrame = 0, cachedCount = 0;
        if (countFor != id || ++countFrame >= 30) {  // the diff expands the prefab: not every frame
            cachedCount = prefab::overrideCount(s.ctx.scene(), e);
            countFor = id;
            countFrame = 0;
        }
        const std::string uri = pic->prefab;  // copied: the actions below rebuild the entity
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.43f, 0.67f, 1.0f, 1.0f));
        ImGui::TextUnformatted(("Prefab : " + std::filesystem::path(uri).filename().string()).c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", uri.c_str());
        ImGui::SameLine();
        if (!pic->unresolved.empty()) ImGui::TextDisabled("(fichier introuvable : modifications conservées)");
        else ImGui::TextDisabled(cachedCount == 0 ? "(aucune modification)" : "(%u modification%s)", cachedCount, cachedCount > 1 ? "s" : "");
        const bool editing = s.ctx.playState() == PlayState::Edit && pic->unresolved.empty();
        ImGui::BeginDisabled(!editing);
        if (ImGui::SmallButton("Appliquer")) {
            if (Status st = s.ctx.applyPrefab(e); st) s.notify("Prefab mis à jour : " + uri);
            else s.notify("Échec : " + st.error().message);
            countFor = {};
            ImGui::EndDisabled();
            return;  // the entity was rebuilt
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Les modifications de cette instance deviennent celles du prefab (toutes les instances)");
        ImGui::SameLine();
        if (ImGui::SmallButton("Rétablir")) {
            if (Status st = s.ctx.revertPrefab(e); !st) s.notify("Échec : " + st.error().message);
            countFor = {};
            ImGui::EndDisabled();
            return;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Dissocier")) {
            s.ctx.unpackPrefab(e);
            ImGui::EndDisabled();
            return;
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
    } else if (const ecs::Entity owner = prefab::instanceRootOf(s.ctx.scene(), e); !owner.isNull()) {
        ImGui::TextDisabled("Fait partie de l'instance de prefab « %s »", s.ctx.scene().nameOf(owner).c_str());
        ImGui::Spacing();
    }

    const auto& catalogue = ComponentRegistry::instance();
    // ---- Transform first, then the other components in catalogue order
    auto drawComponent = [&](const ComponentInfo& info, void* comp, bool removable) {
        ImGui::PushID(info.name.c_str());
        ImGui::PushFont(s.fonts.semibold, 0.0f);
        const bool open = ImGui::CollapsingHeader(info.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        ImGui::PopFont();
        if (!info.description.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", info.description.c_str());
        bool remove = false;
        if (removable) {
            if (ImGui::BeginPopupContextItem("##compCtx")) {
                if (ImGui::MenuItem("Retirer le composant")) remove = true;
                ImGui::EndPopup();
            }
            ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() + ImGui::GetCursorPosX() - 4.0f);
            if (ImGui::SmallButton("...")) ImGui::OpenPopup("##compCtx");
        }
        if (open && !remove && beginPropertyTable("##props")) {
            s.physicsLayers.refresh(s.ctx.engine().vfs());
            ecs::PoolBase* pool = others.empty() ? nullptr : reg.findPool(info.id);
            for (const FieldInfo& f : info.fields) {
                bool mixed = false;
                if (pool)
                    for (ecs::Entity o : others)
                        if (pool->contains(o) && !sameField(f, comp, pool->getRaw(o))) mixed = true;
                if (mixed) ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kAmber));
                const Edit fe = drawField(s, f, comp, m_eulerCache, id.value() ^ info.id);
                if (mixed) {
                    ImGui::PopStyleColor();
                    if (!(f.flags & FieldFlag_Hidden) && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                        ImGui::SetTooltip("≠ valeurs différentes dans la sélection ; une modification les égalise");
                }
                if (fe.changed && pool)
                    for (ecs::Entity o : others)
                        if (pool->contains(o)) copyField(f, comp, pool->getRaw(o));
                total.merge(fe);
            }
            ImGui::EndTable();
        }
        if (open && !remove) total.merge(drawComponentTools(s, info, comp, e));
        ImGui::PopID();
        if (remove) {
            std::vector<ecs::Entity> all = others;
            all.push_back(e);
            s.ctx.removeComponent(all, info.name);
        }
        return remove;
    };

    if (const ComponentInfo* t = catalogue.find<TransformComponent>())
        drawComponent(*t, &reg.get<TransformComponent>(e), false);
    for (const ComponentInfo* info : catalogue.all()) {
        if (info->name == "Name" || info->name == "State" || info->name == "Transform" || info->name == "PrefabInstance") continue;
        ecs::PoolBase* pool = reg.findPool(info->id);
        if (!pool || !pool->contains(e)) continue;
        if (std::any_of(others.begin(), others.end(), [&](ecs::Entity o) { return !pool->contains(o); })) continue;  // not shared
        if (drawComponent(*info, pool->getRaw(e), true)) break;  // pools changed: redraw next frame
    }

    // ---- Add Component
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    const float w = std::min(260.0f, ImGui::GetContentRegionAvail().x);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - w) * 0.5f);
    if (ImGui::Button("Ajouter un composant", {w, 0})) {
        m_componentFilter.clear();
        ImGui::OpenPopup("##addComponent");
    }
    if (ImGui::BeginPopup("##addComponent")) {
        ImGui::SetNextItemWidth(220);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##filter", "Rechercher...", &m_componentFilter);
        std::map<std::string, std::vector<const ComponentInfo*>> byCategory;
        for (const ComponentInfo* info : catalogue.all()) {
            if (!info->userAddable) continue;
            ecs::PoolBase* pool = reg.findPool(info->id);
            if (pool && pool->contains(e)) continue;
            if (!m_componentFilter.empty() && !containsCaseless(info->name, m_componentFilter)) continue;
            byCategory[info->category].push_back(info);
        }
        if (byCategory.empty()) ImGui::TextDisabled("Aucun composant disponible");
        for (const auto& [category, list] : byCategory) {
            ImGui::SeparatorText(category.c_str());
            for (const ComponentInfo* info : list) {
                if (ImGui::Selectable(info->name.c_str())) {
                    std::vector<ecs::Entity> all = others;
                    all.push_back(e);
                    s.ctx.addComponent(all, info->name);
                    ImGui::CloseCurrentPopup();
                }
                if (!info->description.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    ImGui::SetTooltip("%s", info->description.c_str());
            }
        }
        ImGui::EndPopup();
    }

    if (total.changed) scene.updateTransforms();
    if (total.committed) s.ctx.commit(others.empty() ? "Edit " + scene.nameOf(e) : "Edit " + std::to_string(others.size() + 1) + " entities");
    ImGui::End();
}

} // namespace agr::editor
