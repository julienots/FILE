// "Serveur MCP (IA)" panel: the Model Context Protocol server of the editor (McpServer, McpHttp,
// McpTools). Claude Code, Claude Desktop, ChatGPT or any MCP client connects to it and drives the
// open project through the editor tools; every change it makes is one undo step.
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include "agr/editor/ui/Panels.hpp"
#include "agr/editor/ui/Theme.hpp"

namespace agr::editor {

namespace {

std::string versionString() {
    return std::to_string(AGR_VERSION_MAJOR) + "." + std::to_string(AGR_VERSION_MINOR) + "." + std::to_string(AGR_VERSION_PATCH);
}

/// A read-only block of text to copy (command, configuration), with its "Copier" button.
void copyBlock(const char* id, const std::string& text, float lines) {
    ImGui::PushID(id);
    const float buttonW = ImGui::CalcTextSize("Copier").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float h = ImGui::GetTextLineHeight() * lines + ImGui::GetStyle().FramePadding.y * 2.0f;
    std::string shown = text;  // InputTextMultiline needs a mutable buffer even when read-only
    ImGui::PushStyleColor(ImGuiCol_FrameBg, palette::toVec4(palette::kGraphite950));
    ImGui::InputTextMultiline("##text", &shown, {ImGui::GetContentRegionAvail().x - buttonW - ImGui::GetStyle().ItemSpacing.x, h},
                              ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::Button("Copier", {buttonW, 0})) ImGui::SetClipboardText(text.c_str());
    ImGui::PopID();
}

void step(int n, const char* text) {
    ImGui::TextColored(palette::toVec4(palette::kAmber), "%d.", n);
    ImGui::SameLine();
    ImGui::TextWrapped("%s", text);
}

std::string clock24(f64 seconds) {
    const long t = static_cast<long>(std::max(0.0, seconds));
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02ld:%02ld:%02ld", (t / 3600) % 100, (t / 60) % 60, t % 60);
    return buf;
}

} // namespace

McpPanel::McpPanel() = default;
McpPanel::~McpPanel() { stop(); }

void McpPanel::init(McpEditorHooks hooks, std::function<f64()> clock) {
    if (hooks.editorVersion.empty()) hooks.editorVersion = versionString();
    m_server = std::make_unique<mcp::Server>("agr-engine", hooks.editorVersion, mcpInstructions());
    m_server->clock = clock;
    registerEditorTools(*m_server, std::move(hooks));
    m_http = std::make_unique<mcp::HttpServer>(*m_server);
    m_http->clock = std::move(clock);
}

bool McpPanel::running() const { return m_http && m_http->running(); }

Status McpPanel::start() {
    if (!m_http) return makeError(Error::Code::Unsupported, "MCP server not initialized");
    if (running()) return {};
    if (requireToken && token.empty()) token = mcp::makeToken();
    mcp::HttpOptions o;
    o.port = port;
    o.localOnly = true;  // remote clients come through a tunnel, which connects locally
    o.token = requireToken ? token : std::string{};
    if (Status s = m_http->start(o); !s) {
        m_status = "Démarrage impossible : " + s.error().message;
        m_statusError = true;
        return s;
    }
    m_status.clear();  // the state line says it
    m_statusError = false;
    return {};
}

void McpPanel::stop() {
    if (!running()) return;
    m_http->stop();
    m_status.clear();
    m_statusError = false;
}

void McpPanel::poll() {
    if (running()) m_http->poll();
}

std::string McpPanel::endpoint(bool withToken) const {
    const u16 p = running() ? m_http->port() : port;
    std::string url = "http://127.0.0.1:" + std::to_string(p) + "/mcp";
    if (withToken && requireToken && !token.empty()) url += "/" + token;
    return url;
}

nlohmann::json McpPanel::toJson() const {
    return {{"port", port}, {"autoStart", autoStart}, {"requireToken", requireToken}, {"token", token}};
}

void McpPanel::fromJson(const nlohmann::json& j) {
    if (!j.is_object()) return;
    const int p = j.value("port", static_cast<int>(port));
    if (p > 0 && p < 65536) port = static_cast<u16>(p);
    autoStart = j.value("autoStart", autoStart);
    requireToken = j.value("requireToken", requireToken);
    token = j.value("token", token);
}

void McpPanel::draw(EditorShared& s) {
    if (!s.showMcp) return;
    ImGui::SetNextWindowSize({520, 640}, ImGuiCond_FirstUseEver);
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f - 260.0f, vp->WorkPos.y + 70.0f}, ImGuiCond_FirstUseEver);
    }
    if (!ImGui::Begin("Serveur MCP (IA)", &s.showMcp)) {
        ImGui::End();
        return;
    }
    const bool on = running();

    // ---- state line
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float r = ImGui::GetTextLineHeight() * 0.3f;
        const float pulse = on ? 0.75f + 0.25f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.0f) : 1.0f;
        const ImU32 dot = on ? palette::kSuccess : palette::kTextMuted;
        dl->AddCircleFilled({p.x + r + 1.0f, p.y + ImGui::GetTextLineHeight() * 0.5f}, r * pulse, dot, 20);
        ImGui::Dummy({r * 2.0f + 6.0f, ImGui::GetTextLineHeight()});
        ImGui::SameLine();
        if (on) {
            if (s.fonts.semibold) ImGui::PushFont(s.fonts.semibold, 0.0f);
            ImGui::TextUnformatted("En écoute");
            if (s.fonts.semibold) ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextDisabled("%s", endpoint(false).c_str());
        } else {
            ImGui::TextUnformatted("Arrêté");
        }
        const float bw = ImGui::CalcTextSize("Démarrer").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - bw));
        if (on) {
            if (ImGui::Button("Arrêter", {bw, 0})) stop();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kSelect));
            if (ImGui::Button("Démarrer", {bw, 0})) (void)start();
            ImGui::PopStyleColor();
        }
    }
    ImGui::TextWrapped("Claude, ChatGPT ou tout client MCP pilote l'éditeur : scènes, entités, composants, fichiers, scripts, "
                       "lecture, captures, génération procédurale, control rig. Chaque modification de l'IA est une étape "
                       "d'annulation (Ctrl+Z).");
    if (!m_status.empty()) ImGui::TextColored(palette::toVec4(m_statusError ? palette::kError : palette::kTextMuted), "%s", m_status.c_str());
    ImGui::Spacing();

    // ---- settings
    if (ImGui::CollapsingHeader("Réglages", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginDisabled(on);
        int p = on ? m_http->port() : port;  // the port in use (0 in the settings: any free one)
        ImGui::SetNextItemWidth(120.0f);
        if (ImGui::InputInt("Port", &p, 0, 0)) {
            port = static_cast<u16>(std::clamp(p, 1024, 65535));
            settingsChanged = true;
        }
        if (ImGui::Checkbox("Exiger un jeton (accès par tunnel, ChatGPT)", &requireToken)) {
            if (requireToken && token.empty()) token = mcp::makeToken();
            settingsChanged = true;
        }
        ImGui::EndDisabled();
        if (on) ImGui::TextDisabled("Arrêtez le serveur pour changer le port ou le jeton.");
        if (ImGui::Checkbox("Démarrer avec l'éditeur", &autoStart)) settingsChanged = true;
        if (requireToken) {
            ImGui::TextDisabled("Jeton");
            ImGui::SameLine();
            std::string masked = token.size() > 6 ? token.substr(0, 6) + std::string(token.size() - 6, '*') : token;
            ImGui::TextUnformatted(masked.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Copier##token")) ImGui::SetClipboardText(token.c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(on);
            if (ImGui::SmallButton("Nouveau jeton")) {
                token = mcp::makeToken();
                settingsChanged = true;
            }
            ImGui::EndDisabled();
        }
        ImGui::TextDisabled("Le serveur n'écoute que sur cette machine (127.0.0.1).");
    }

    // ---- client setup
    if (ImGui::CollapsingHeader("Connecter un client", ImGuiTreeNodeFlags_DefaultOpen)) {
        const std::string portArg = std::to_string(running() ? m_http->port() : port);
        if (ImGui::BeginTabBar("##clients")) {
            if (ImGui::BeginTabItem("Claude Code")) {
                step(1, "Démarrez le serveur ci-dessus.");
                step(2, "Dans un terminal, ajoutez le serveur à Claude Code :");
                std::string cmd = "claude mcp add --transport http agr-engine " + endpoint(false);
                if (requireToken && !token.empty()) cmd += " --header \"Authorization: Bearer " + token + "\"";
                copyBlock("cc", cmd, 2.0f);
                step(3, "Demandez par exemple : « Crée un terrain de collines avec des arbres et montre-moi une capture ».");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Claude Desktop")) {
                step(1, "Ouvrez Claude Desktop, Réglages, Développeur, Modifier la configuration.");
                step(2, "Ajoutez ce bloc dans claude_desktop_config.json, puis redémarrez Claude Desktop :");
                nlohmann::ordered_json args = nlohmann::ordered_json::array({"--mcp-stdio", "--port", portArg});
                if (requireToken && !token.empty()) {
                    args.push_back("--token");
                    args.push_back(token);
                }
                const nlohmann::ordered_json cfg = {
                    {"mcpServers", {{"agr-engine", {{"command", executable.empty() ? std::string("agr_editor") : executable}, {"args", args}}}}}};
                copyBlock("cd", cfg.dump(2), 9.0f);
                step(3, "Claude lance un petit relais qui rejoint cet éditeur (il l'ouvre s'il est fermé).");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("ChatGPT")) {
                step(1, "Cochez « Exiger un jeton » dans les réglages, puis démarrez le serveur.");
                step(2, "Exposez le port en HTTPS avec un tunnel gratuit, par exemple cloudflared :");
                copyBlock("tun", "cloudflared tunnel --url http://127.0.0.1:" + portArg, 1.0f);
                step(3, "Dans ChatGPT : Réglages, Applications et connecteurs, mode développeur, créer un connecteur. "
                        "Adresse du serveur MCP, sans authentification (le jeton est dans l'adresse) :");
                const std::string path = requireToken && !token.empty() ? "/mcp/" + token : std::string("/mcp  (activez le jeton d'abord)");
                copyBlock("gpt", "https://<adresse-du-tunnel>" + path, 1.0f);
                ImGui::TextColored(palette::toVec4(palette::kWarning), "Le jeton donne le contrôle de l'éditeur : ne le partagez pas.");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Autres clients")) {
                ImGui::TextWrapped("Tout client compatible MCP (Cursor, VS Code, Codex, Gemini CLI...) : transport HTTP « streamable » à cette "
                                   "adresse, ou transport stdio avec la commande du relais.");
                copyBlock("url", endpoint(true), 1.0f);
                copyBlock("stdio", (executable.empty() ? std::string("agr_editor") : executable) + " --mcp-stdio --port " + portArg, 1.0f);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }

    // ---- journal
    const auto& journal = m_server ? m_server->journal() : std::deque<mcp::CallRecord>{};
    char title[96];
    std::snprintf(title, sizeof title, "Journal des appels (%llu)###journal", static_cast<unsigned long long>(m_server ? m_server->callCount() : 0));
    if (ImGui::CollapsingHeader(title, ImGuiTreeNodeFlags_DefaultOpen)) {
        if (journal.empty()) {
            ImGui::TextDisabled("Aucun appel pour l'instant.");
        } else if (ImGui::BeginTable("##calls", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV,
                                     {0, std::max(120.0f, ImGui::GetContentRegionAvail().y)})) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Heure", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("00:00:00").x);
            ImGui::TableSetupColumn("Outil", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("generate_terrain__").x);
            ImGui::TableSetupColumn("Résultat");
            ImGui::TableHeadersRow();
            for (auto it = journal.rbegin(); it != journal.rend(); ++it) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", clock24(it->time).c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(it->tool.c_str());
                if (ImGui::IsItemHovered() && !it->arguments.empty()) ImGui::SetTooltip("%s", it->arguments.c_str());
                ImGui::TableNextColumn();
                const ImU32 c = it->pending ? palette::kWarning : it->error ? palette::kError : palette::kText;
                ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(c));
                ImGui::TextUnformatted(it->pending ? "en cours..." : it->outcome.c_str());
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && !it->outcome.empty()) ImGui::SetTooltip("%s", it->outcome.c_str());
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

} // namespace agr::editor
