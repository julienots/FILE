#pragma once
#include "agr/core/StreamText.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <fstream>
#include <nlohmann/json.hpp>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include "agr/editor/ui/Panels.hpp"

namespace agr::editor {

class SequenceEditor {
    struct Track {
        int kind = 0;
        float start = 0, duration = 1, volume = 1;
        std::string target, asset;
        std::array<float, 3> from{}, to{};
    };
    using Json = nlohmann::json;
    static constexpr const char* kinds[] = {"move", "audio", "state"};
    std::vector<Track> tracks;
    std::string project, name = "intro", opened;
    void read(EditorShared& s, const std::string& uri) {
        auto source = s.engine.vfs().readText(uri);
        if (!source) { s.notify(source.error().message); return; }
        try {
            auto doc = Json::parse(source.value());
            if (doc.at("format") != "agr.sequence.1" || !doc.at("tracks").is_array()) throw std::runtime_error("Format");
            std::vector<Track> result;
            for (const auto& t : doc.at("tracks")) {
                Track row;
                for (; row.kind < 3 && kinds[row.kind] != t.at("kind"); ++row.kind) {}
                if (row.kind == 3) throw std::runtime_error("Type");
                row.start=t.at("start"); row.duration=t.at("duration"); row.volume=t.at("volume");
                row.target=t.at("target").get<std::string>(); row.asset=t.at("asset").get<std::string>();
                row.from=t.at("from").get<std::array<float,3>>(); row.to=t.at("to").get<std::array<float,3>>();
                result.push_back(row);
            }
            tracks = std::move(result);
            opened = uri;
        } catch (const std::exception& e) { s.notify(std::string("Séquence illisible. ") + e.what()); }
    }
    void write(EditorShared& s, const std::string& uri) {
        auto& fs = s.engine.vfs();
        if (opened != uri && fs.exists(uri)) { s.notify("Chargez la séquence existante avant de la modifier."); return; }
        Json list=Json::array();
        for (const auto& t : tracks) {
            if (t.start<0 || t.duration<=0 || (t.kind==1 && (!t.asset.starts_with("assets://") || !fs.exists(t.asset))) ||
                (t.kind!=1 && t.target.empty()) || (t.kind==2 && t.asset.empty())) {
                s.notify("Vérifiez les dates, les cibles et les fichiers audio."); return;
            }
            list.push_back({{"kind",kinds[t.kind]}, {"start",t.start}, {"duration",t.duration}, {"volume",t.volume},
                            {"target",t.target}, {"asset",t.asset}, {"from",t.from}, {"to",t.to}});
        }
        const auto root=s.ctx.project().assetsDirectory();
        std::error_code ec;
        for (const auto& folder : {"cinematics", "scripts"}) {
            std::filesystem::create_directories(root/folder,ec);
            if (ec) { s.notify(ec.message()); return; }
        }
        const std::string script="assets://scripts/agr_sequence.lua";
        std::ifstream in(std::filesystem::path(s.resourcesDir)/"agr_sequence.lua",std::ios::binary);
        const std::string code = agr::readStreamText(in);
        if (code.empty()) { s.notify("Lecteur de cinématiques introuvable."); return; }
        if (!fs.exists(script)) {
            if (auto result=fs.writeText(script,code); !result) { s.notify(result.error().message); return; }
        } else if (auto old=fs.readText(script); !old || old.value()!=code) {
            s.notify("Le fichier agr_sequence.lua existe déjà et son contenu diffère."); return;
        }
        Json doc={{"format","agr.sequence.1"},{"tracks",list}};
        if (auto result=fs.writeText(uri,doc.dump(2)); !result) { s.notify(result.error().message); return; }
        opened=uri;
        s.notify("Cinématique enregistrée dans " + uri);
    }
public:
    bool draw(EditorShared& s) {
        if (!ImGui::CollapsingHeader("Cinématique · montage audio et animation")) return false;
        if (project != s.ctx.project().root().string()) {
            project=s.ctx.project().root().string();
            tracks.clear(); opened.clear(); name="intro";
        }
        ImGui::InputText("Séquence",&name);
        const bool valid=!name.empty() && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos;
        const auto uri="assets://cinematics/"+name+".json";
        ImGui::BeginDisabled(!valid);
        if (ImGui::Button("Charger")) read(s,uri);
        ImGui::SameLine();
        if (ImGui::Button("Enregistrer")) write(s,uri);
        ImGui::EndDisabled();
        if (ImGui::Button("+ Piste")) tracks.emplace_back();
        ImGui::TextWrapped("Dans la scène, attachez le script agr_sequence.lua à une entité. Réglez sa propriété sequence sur %s puis lancez le jeu.",uri.c_str());
        float end=1;
        for (const auto& t : tracks) end=std::max(end,t.start+t.duration);
        for (int i=0; i<static_cast<int>(tracks.size()); ++i) {
            ImGui::PushID(i);
            auto& t=tracks[static_cast<usize>(i)];
            ImGui::Separator();
            const auto p=ImGui::GetCursorScreenPos();
            const float scale=ImGui::GetContentRegionAvail().x/end;
            ImGui::GetWindowDrawList()->AddRectFilled({p.x+t.start*scale,p.y},{p.x+(t.start+t.duration)*scale,p.y+6},
                ImGui::GetColorU32(t.kind==1 ? ImGuiCol_PlotHistogram : ImGuiCol_PlotLines));
            ImGui::Dummy({0,6});
            ImGui::Combo("Piste",&t.kind,"Position\0Audio\0État Animator\0");
            ImGui::DragFloat("Début (s)",&t.start,0.02f,0,3600);
            ImGui::DragFloat("Durée (s)",&t.duration,0.02f,0.01f,3600);
            if (t.kind!=1) ImGui::InputText("Nom de l’entité",&t.target);
            if (t.kind==0) {
                ImGui::DragFloat3("De",t.from.data(),0.05f);
                ImGui::DragFloat3("À",t.to.data(),0.05f);
            } else if (t.kind==1) {
                ImGui::InputText("Son assets://",&t.asset);
                ImGui::SliderFloat("Volume",&t.volume,0,1);
            } else ImGui::InputText("État à déclencher",&t.asset);
            if (ImGui::SmallButton("Retirer la piste")) tracks.erase(tracks.begin()+i--);
            ImGui::PopID();
        }
        return true;
    }
};
} // namespace agr::editor
