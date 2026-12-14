// "Serveur MCP (IA)" panel: the Model Context Protocol server of the editor (McpServer, McpHttp,
// McpTools). Claude Code, Claude Desktop, ChatGPT or any MCP client connects to it and drives the
// open project through the editor tools; every change it makes is one undo step.
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <SDL3/SDL.h>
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
McpPanel::~McpPanel() {
    stopTunnel();
    stop();
}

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
    stopTunnel();  // nothing left to reach through it
    if (!running()) return;
    m_http->stop();
    m_status.clear();
    m_statusError = false;
}

void McpPanel::poll() {
    if (running()) m_http->poll();
    pollTunnel();
}

// ------------------------------------------------------------------ remote access (tunnel)
namespace {
std::string lastLine(const std::string& log) {
    usize end = log.find_last_not_of(" \r\n\t");
    if (end == std::string::npos) return {};
    const usize begin = log.rfind('\n', end);
    std::string line = log.substr(begin == std::string::npos ? 0 : begin + 1, end + 1 - (begin == std::string::npos ? 0 : begin + 1));
    if (line.size() > 220) line = line.substr(line.size() - 220);
    return line;
}
} // namespace

Status McpPanel::startTunnel() {
    if (m_tunnel) return {};
    m_tunnelError.clear();
    m_tunnelLog.clear();
    m_tunnelUrl.clear();
    // Through a tunnel every request arrives from 127.0.0.1: only the token keeps strangers out.
    if (!requireToken || token.empty()) {
        requireToken = true;
        if (token.empty()) token = mcp::makeToken();
        settingsChanged = true;
        if (running()) {  // the token is fixed when the server starts
            m_http->stop();
        }
    }
    if (!running())
        if (Status st = start(); !st) {
            m_tunnelError = "Le serveur ne démarre pas : " + st.error().message;
            return st;
        }
    const std::string target = "http://127.0.0.1:" + std::to_string(m_http->port());
    const char* args[] = {tunnelCommand.c_str(), "tunnel", "--no-autoupdate", "--url", target.c_str(), nullptr};
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    m_tunnel = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!m_tunnel) {
        m_tunnelError = "cloudflared introuvable. Installez-le (gratuit) puis réessayez.";
        AGR_LOG_WARN("MCP", "cannot start '{}': {}", tunnelCommand, SDL_GetError());
        return makeError(Error::Code::NotFound, m_tunnelError);
    }
    AGR_LOG_INFO("MCP", "starting a cloudflared tunnel to {}", target);
    return {};
}

void McpPanel::stopTunnel() {
    if (!m_tunnel) return;
    SDL_KillProcess(m_tunnel, false);
    SDL_WaitProcess(m_tunnel, true, nullptr);
    SDL_DestroyProcess(m_tunnel);
    m_tunnel = nullptr;
    m_tunnelUrl.clear();
    AGR_LOG_INFO("MCP", "remote access closed");
}

void McpPanel::pollTunnel() {
    if (!m_tunnel) return;
    if (SDL_IOStream* out = SDL_GetProcessOutput(m_tunnel)) {
        char buf[4096];
        for (usize n; (n = SDL_ReadIO(out, buf, sizeof buf)) > 0;) m_tunnelLog.append(buf, n);  // non-blocking pipe
        if (m_tunnelLog.size() > (64u << 10)) m_tunnelLog.erase(0, m_tunnelLog.size() - (32u << 10));
    }
    if (m_tunnelUrl.empty()) {
        m_tunnelUrl = mcp::findTunnelUrl(m_tunnelLog);
        if (!m_tunnelUrl.empty()) AGR_LOG_INFO("MCP", "remote access ready: {}/mcp/<token>", m_tunnelUrl);
    }
    int code = 0;
    if (SDL_WaitProcess(m_tunnel, false, &code)) {  // it ended on its own
        const std::string why = lastLine(m_tunnelLog);
        m_tunnelError = code == 127 ? "cloudflared introuvable. Installez-le (gratuit) puis réessayez."
                                    : "Le tunnel s'est arrêté (code " + std::to_string(code) + ")" + (why.empty() ? "." : " : " + why);
        SDL_DestroyProcess(m_tunnel);
        m_tunnel = nullptr;
        m_tunnelUrl.clear();
    }
}

std::string McpPanel::publicEndpoint() const {
    if (m_tunnelUrl.empty() || token.empty()) return {};
    return m_tunnelUrl + "/mcp/" + token;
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

void McpPanel::drawRemoteAccess(EditorShared& s) {
    (void)s;
    ImGui::TextColored(palette::toVec4(palette::kAmber), "1.");
    ImGui::SameLine();
    if (m_tunnel && !m_tunnelUrl.empty()) {
        ImGui::TextWrapped("Accès à distance ouvert. Adresse à donner à l'IA :");
        copyBlock("pub", publicEndpoint(), 1.0f);
        if (ImGui::Button("Fermer l'accès à distance")) stopTunnel();
        ImGui::SameLine();
        ImGui::TextDisabled("(l'adresse change à chaque ouverture)");
    } else if (m_tunnel) {
        static const char* dots[] = {"", ".", "..", "..."};
        ImGui::Text("Ouverture du tunnel%s", dots[static_cast<int>(ImGui::GetTime() * 3.0) % 4]);
        if (ImGui::SmallButton("Annuler")) stopTunnel();
    } else {
        ImGui::TextWrapped("Les connecteurs passent par Internet : l'éditeur ouvre un tunnel HTTPS gratuit (cloudflared) "
                           "et exige le jeton.");
        ImGui::PushStyleColor(ImGuiCol_Button, palette::toVec4(palette::kSelect));
        if (ImGui::Button("Ouvrir l'accès à distance")) (void)startTunnel();
        ImGui::PopStyleColor();
        if (!m_tunnelError.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, palette::toVec4(palette::kError));
            ImGui::TextWrapped("%s", m_tunnelError.c_str());
            ImGui::PopStyleColor();
            if (m_tunnelError.find("introuvable") != std::string::npos) {
#ifdef _WIN32
                copyBlock("inst", "winget install --id Cloudflare.cloudflared", 1.0f);
#elif defined(__APPLE__)
                copyBlock("inst", "brew install cloudflared", 1.0f);
#else
                copyBlock("inst", "https://github.com/cloudflare/cloudflared/releases/latest", 1.0f);
#endif
            }
        }
    }
    ImGui::TextColored(palette::toVec4(palette::kWarning), "Cette adresse donne le contrôle de l'éditeur : ne la partagez pas.");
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
        if (ImGui::Checkbox("Exiger un jeton (accès à distance)", &requireToken)) {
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
            const ImGuiTabItemFlags remoteFlags = showRemoteTab ? ImGuiTabItemFlags_SetSelected : 0;
            showRemoteTab = false;
            if (ImGui::BeginTabItem("App Claude", nullptr, remoteFlags)) {
                drawRemoteAccess(s);
                step(2, "Sur claude.ai : Réglages, Connecteurs, Ajouter un connecteur personnalisé. Nom : AGR Engine ; "
                        "URL : l'adresse ci-dessus ; pas d'authentification (le jeton est dans l'adresse).");
                step(3, "Le connecteur apparaît aussi dans l'app du téléphone : activez-le dans une conversation (bouton +, "
                        "Connecteurs) et demandez par exemple « montre-moi la scène ouverte ».");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("ChatGPT")) {
                drawRemoteAccess(s);
                step(2, "Dans ChatGPT : Réglages, Applications et connecteurs, mode développeur, créer un connecteur avec "
                        "l'adresse ci-dessus, sans authentification.");
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Autres")) {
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
