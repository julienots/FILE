#include "agr/editor/McpStdio.hpp"

#include <chrono>
#include <istream>
#include <ostream>
#include <thread>

#include <nlohmann/json.hpp>

#include "agr/editor/McpServer.hpp"
#include "agr/net/Http.hpp"

namespace agr::editor::mcp {

namespace {

net::HttpResponse forward(const StdioRelayOptions& o, const Json& msg, const std::string& line, const std::string& legacyVersion) {
    net::HttpRequest req;
    req.method = "POST";
    req.url = "http://127.0.0.1:" + std::to_string(o.port) + "/mcp";
    req.direct = true;  // never through a proxy: the editor is on this machine
    req.timeoutSeconds = o.requestTimeoutSeconds;
    req.body = line;
    req.headers.push_back({"Content-Type", "application/json"});
    req.headers.push_back({"Accept", "application/json, text/event-stream"});
    if (!o.token.empty()) req.headers.push_back({"Authorization", "Bearer " + o.token});
    const Json* params = msg.contains("params") && msg["params"].is_object() ? &msg["params"] : nullptr;
    std::string version;
    if (params && params->contains("_meta") && (*params)["_meta"].is_object())
        version = (*params)["_meta"].value("io.modelcontextprotocol/protocolVersion", std::string());
    const bool modern = !version.empty() || msg.value("method", std::string()) == "server/discover";
    if (version.empty() && !modern) version = legacyVersion;
    if (!version.empty()) req.headers.push_back({"MCP-Protocol-Version", version});
    if (modern && msg.contains("method") && msg["method"].is_string()) {
        req.headers.push_back({"Mcp-Method", msg["method"].get<std::string>()});
        if (params && params->contains("name") && (*params)["name"].is_string()) req.headers.push_back({"Mcp-Name", (*params)["name"].get<std::string>()});
    }
    return net::httpRequest(req);
}

} // namespace

int runStdioRelay(std::istream& in, std::ostream& out, const StdioRelayOptions& o) {
    std::string line;
    std::string legacyVersion;  // negotiated by initialize (older clients)
    bool launched = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") == std::string::npos) continue;
        const Json msg = Json::parse(line, nullptr, false);
        const Json id = msg.is_object() && msg.contains("id") ? msg["id"] : Json();
        if (msg.is_discarded() || !msg.is_object()) {
            out << rpcError(nullptr, -32700, "Parse error: one JSON-RPC object per line") << '\n' << std::flush;
            continue;
        }

        net::HttpResponse r = forward(o, msg, line, legacyVersion);
        std::string launchNote;
        if (r.status == 0 && !launched && o.launchEditor) {  // the editor is not running: open it
            launched = true;
            if (!o.launchEditor()) launchNote = " The relay could not start the editor.";
            else {
                launchNote = " The relay started the editor but it did not answer within " + std::to_string(static_cast<int>(o.startTimeoutSeconds)) +
                             " s (no display? another program on that port?).";
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(o.startTimeoutSeconds);
                while (r.status == 0 && std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                    r = forward(o, msg, line, legacyVersion);
                }
            }
        }
        if (r.status == 0) {
            if (!id.is_null())
                out << rpcError(id, -32603,
                                "AGR editor not reachable on 127.0.0.1:" + std::to_string(o.port) +
                                    ". Open the editor and start its MCP server (window Serveur MCP), or run agr_editor --mcp." + launchNote + " (" + r.error + ")")
                    << '\n'
                    << std::flush;
            continue;
        }
        if (r.status == 202 || r.body.empty()) continue;  // notification or client response: nothing to send back
        Json reply = Json::parse(r.body, nullptr, false);
        if (reply.is_discarded()) {
            if (!id.is_null())
                out << rpcError(id, -32603, "Editor answered HTTP " + std::to_string(r.status) + " without JSON") << '\n' << std::flush;
            continue;
        }
        // HTTP-level refusals (bad token, foreign origin) carry no id: give the client its own back.
        if (reply.is_object() && reply.contains("error") && reply.value("id", Json()).is_null() && !id.is_null()) reply["id"] = id;
        if (msg.value("method", std::string()) == "initialize" && reply.contains("result") && reply["result"].is_object())
            legacyVersion = reply["result"].value("protocolVersion", legacyVersion);
        out << reply.dump() << '\n' << std::flush;  // one line: stdio messages must not contain newlines
    }
    return 0;
}

} // namespace agr::editor::mcp
