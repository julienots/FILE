#pragma once
#include <chrono>
#include <memory>
#include <string>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <nlohmann/json.hpp>
#include "agr/net/Sockets.hpp"

namespace agr::editor {

class RemoteInspector {
    using Json = nlohmann::json;
    using Clock = std::chrono::steady_clock;
    std::unique_ptr<net::TcpConnection> peer;
    std::string ticket, pending, status, uri = "assets://scripts/player.lua";
    int line = 1;
    bool ready = false, measuring = true;
    Json stop, sample;
    Clock::time_point nextPing{};
    void send(const Json& request) {
        if (peer && !peer->send(request.dump() + "\n")) peer->close();
    }
    void disconnect() {
        peer.reset();
        ready = false;
        sample = stop = nullptr;
        pending.clear();
    }
public:
    void poll() {
        if (!peer) return;
        peer->poll();
        if (peer->closed()) {
            status = "Déconnecté. Vérifiez le code, la connexion USB et le port.";
            disconnect();
            return;
        }
        if (!peer->connected()) return;
        if (Clock::now() >= nextPing) {
            send({{"op", "ping"}});
            nextPing = Clock::now() + std::chrono::seconds(1);
        }
        pending += peer->receive();
        if (pending.size() > 1024 * 1024) { disconnect(); return; }
        for (auto end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            auto msg = Json::parse(pending.begin(), pending.begin() + end, nullptr, false);
            pending.erase(0, end + 1);
            if (!msg.is_object()) continue;
            if (msg["type"] == "ready") {
                status = "Connecté";
                ready = true;
                send({{"op", "profile"}, {"on", measuring}});
            } else if (msg["type"] == "profile") sample = std::move(msg);
            else if (msg["type"] == "break") stop = std::move(msg);
            else if (msg["type"] == "running") stop = nullptr;
            else if (msg["type"] == "set") status = "Point actif sur " + msg["uri"].dump() + " ligne " + msg["line"].dump();
        }
    }

    bool draw() {
        if (!ImGui::CollapsingHeader("Appareil distant (USB / localhost)")) return false;
        ImGui::TextWrapped("Android en mode débogage avec adb forward tcp:47683 tcp:47683 ou lecteur local avec --inspect.");
        if (!peer) {
            ImGui::InputText("Code de session", &ticket, ImGuiInputTextFlags_Password);
            ImGui::BeginDisabled(ticket.size() < 16 || ticket.size() > 96);
            if (ImGui::Button("Se connecter")) {
                auto conn = net::TcpConnection::connect("127.0.0.1", 47683);
                if (conn) {
                    peer = std::move(conn.value());
                    send({{"op", "hello"}, {"ticket", ticket}});
                    status = "Connexion…";
                } else status = conn.error().message;
            }
            ImGui::EndDisabled();
        } else if (ImGui::Button("Déconnecter")) {
            disconnect();
            status.clear();
        }
        ImGui::TextWrapped("%s", status.c_str());
        if (!ready) return true;
        ImGui::InputText("Script Lua", &uri);
        ImGui::InputInt("Ligne", &line);
        if (ImGui::Button("Point d’arrêt") && line > 0 && uri.starts_with("assets://"))
            send({{"op", "breakpoint"}, {"uri", uri}, {"line", line}});
        ImGui::SameLine();
        if (ImGui::Button("Effacer les points")) { send({{"op", "clear"}}); status = "Points effacés"; }
        if (stop.is_null()) {
            if (ImGui::Button("Suspendre le script")) send({{"op", "pause"}});
        } else {
            if (ImGui::Button("Continuer")) send({{"op", "continue"}});
            ImGui::SameLine();
            if (ImGui::Button("Pas suivant")) send({{"op", "step"}});
            ImGui::SameLine();
            if (ImGui::Button("Entrer")) send({{"op", "into"}});
            for (auto& f : stop["stack"]) {
                if (!f.is_object()) continue;
                ImGui::TextWrapped("%s · %s · ligne %s", f["name"].dump().c_str(), f["uri"].dump().c_str(), f["line"].dump().c_str());
                for (auto& v : f["locals"]) if (v.is_string()) ImGui::BulletText("%s", v.get_ref<const std::string&>().c_str());
            }
        }
        if (ImGui::Checkbox("Mesurer sur l’appareil", &measuring)) send({{"op", "profile"}, {"on", measuring}});
        if (!sample.is_object() || !sample["ms"].is_number()) return true;
        ImGui::Text("Dernière image %.2f ms", sample["ms"].get<double>());
        if (ImGui::BeginTable("RemoteScopes", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg)) {
            for (const char* title : {"Section", "ms", "Moy.", "Pic", "Appels"}) ImGui::TableSetupColumn(title);
            ImGui::TableHeadersRow();
            for (auto& row : sample["rows"]) {
                if (!row.is_array() || row.size()!=5 || !row[0].is_string()) continue;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(row[0].get_ref<const std::string&>().c_str());
                for (int i=1; i<=4; ++i) if (row[i].is_number()) {
                    ImGui::TableSetColumnIndex(i);
                    ImGui::Text(i==4 ? "%.0f" : "%.2f", row[i].get<double>());
                }
            }
            ImGui::EndTable();
        }
        return true;
    }
};
} // namespace agr::editor
