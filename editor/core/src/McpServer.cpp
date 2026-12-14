#include "agr/editor/McpServer.hpp"

#include <algorithm>
#include <memory>

namespace agr::editor::mcp {

namespace {

constexpr const char* kMetaVersion = "io.modelcontextprotocol/protocolVersion";
constexpr usize kJournalSize = 200;

// JSON-RPC and MCP error codes.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;
constexpr int kHeaderMismatch = -32020;
constexpr int kUnsupportedVersion = -32022;

std::string base64(std::string_view bytes) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    usize i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const u32 v = (u32(u8(bytes[i])) << 16) | (u32(u8(bytes[i + 1])) << 8) | u32(u8(bytes[i + 2]));
        out += t[v >> 18], out += t[(v >> 12) & 63], out += t[(v >> 6) & 63], out += t[v & 63];
    }
    if (i + 1 == bytes.size()) {
        const u32 v = u32(u8(bytes[i])) << 16;
        out += t[v >> 18], out += t[(v >> 12) & 63], out += "==";
    } else if (i + 2 == bytes.size()) {
        const u32 v = (u32(u8(bytes[i])) << 16) | (u32(u8(bytes[i + 1])) << 8);
        out += t[v >> 18], out += t[(v >> 12) & 63], out += t[(v >> 6) & 63], out += '=';
    }
    return out;
}

std::string clip(std::string s, usize n) {
    for (char& c : s)
        if (c == '\n' || c == '\r') c = ' ';
    if (s.size() > n) {
        usize cut = n;
        while (cut > 0 && (u8(s[cut]) & 0xC0) == 0x80) --cut;  // keep UTF-8 whole
        s = s.substr(0, cut) + "…";
    }
    return s;
}

Response ok(const Json& id, Json result, int status = 200) {
    Json r{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
    return {status, r.dump(-1, ' ', false, Json::error_handler_t::replace)};
}

Response fail(const Json& id, int code, std::string_view message, int status = 200, const Json& data = nullptr) {
    return {status, rpcError(id, code, message, data)};
}

/// "=?base64?...?=" (header value encoding of non-ASCII names): not compared.
bool encodedHeader(std::string_view v) { return v.size() >= 2 && v.substr(0, 2) == "=?"; }

} // namespace

const std::vector<std::string>& supportedVersions() {
    static const std::vector<std::string> v{kModernVersion, "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
    return v;
}

bool isLegacyVersion(std::string_view v) {
    const auto& all = supportedVersions();
    return v != kModernVersion && std::find(all.begin(), all.end(), v) != all.end();
}

std::string rpcError(const Json& id, int code, std::string_view message, const Json& data) {
    Json e{{"code", code}, {"message", message}};
    if (!data.is_null()) e["data"] = data;
    Json r{{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(e)}};
    return r.dump(-1, ' ', false, Json::error_handler_t::replace);
}

ToolResult ToolResult::text(std::string text) {
    ToolResult r;
    r.content.push_back({{"type", "text"}, {"text", std::move(text)}});
    return r;
}

ToolResult ToolResult::error(std::string message) {
    ToolResult r = text(std::move(message));
    r.isError = true;
    return r;
}

ToolResult ToolResult::json(Json value, std::string summary) {
    ToolResult r = text(summary.empty() ? value.dump(1, ' ', false, Json::error_handler_t::replace)
                                        : summary + "\n" + value.dump(1, ' ', false, Json::error_handler_t::replace));
    r.structured = std::move(value);
    return r;
}

ToolResult ToolResult::image(const std::string& pngBytes, std::string caption) {
    ToolResult r;
    if (!caption.empty()) r.content.push_back({{"type", "text"}, {"text", std::move(caption)}});
    r.content.push_back({{"type", "image"}, {"data", base64(pngBytes)}, {"mimeType", "image/png"}});
    return r;
}

Server::Server(std::string name, std::string version, std::string instructions)
    : m_name(std::move(name)), m_version(std::move(version)), m_instructions(std::move(instructions)) {}

void Server::addTool(Tool tool) {
    std::erase_if(m_tools, [&](const Tool& t) { return t.name == tool.name; });
    m_tools.push_back(std::move(tool));
}

void Server::addTool(std::string name, std::string title, std::string description, Json inputSchema,
                     std::function<ToolResult(const Json&)> fn, bool readOnly, bool destructive) {
    Tool t;
    t.name = std::move(name);
    t.title = std::move(title);
    t.description = std::move(description);
    t.inputSchema = std::move(inputSchema);
    t.readOnly = readOnly;
    t.destructive = destructive;
    t.idempotent = readOnly;
    t.run = [fn = std::move(fn)](const Json& args, Reply reply) { reply(fn(args)); };
    addTool(std::move(t));
}

const Tool* Server::findTool(std::string_view name) const {
    for (const Tool& t : m_tools)
        if (t.name == name) return &t;
    return nullptr;
}

void Server::handle(std::string_view body, const HttpInfo* http, std::function<void(Response)> done) {
    Json msg = Json::parse(body, nullptr, false);
    if (msg.is_discarded()) return done(fail(nullptr, kParseError, "Parse error: the body is not JSON", 400));
    if (!msg.is_object()) return done(fail(nullptr, kInvalidRequest, "Invalid request: one JSON-RPC object per message (no batches)", 400));
    dispatch(msg, http, std::move(done));
}

void Server::dispatch(const Json& msg, const HttpInfo* http, std::function<void(Response)> done) {
    // A response from the client (we never send requests): accept and ignore.
    if (!msg.contains("method") && (msg.contains("result") || msg.contains("error"))) return done({202, std::nullopt});
    const Json id = msg.contains("id") ? msg["id"] : Json();
    const bool notification = !msg.contains("id");
    if (!msg.contains("method") || !msg["method"].is_string() || msg.value("jsonrpc", "") != "2.0")
        return done(fail(id, kInvalidRequest, "Invalid request: needs jsonrpc \"2.0\" and a method", 400));
    if (!id.is_null() && !id.is_string() && !id.is_number_integer())
        return done(fail(nullptr, kInvalidRequest, "Invalid request: id must be a string or an integer", 400));
    const std::string method = msg["method"].get<std::string>();
    const Json params = msg.contains("params") && msg["params"].is_object() ? msg["params"] : Json::object();

    // Protocol era: modern requests carry their version in _meta.
    std::string bodyVersion;
    if (params.contains("_meta") && params["_meta"].is_object() && params["_meta"].contains(kMetaVersion) && params["_meta"][kMetaVersion].is_string())
        bodyVersion = params["_meta"][kMetaVersion].get<std::string>();
    const bool modern = !bodyVersion.empty() || method == "server/discover";
    const std::string requested = !bodyVersion.empty() ? bodyVersion : (http ? http->protocolVersion : std::string());

    if (notification) return done({202, std::nullopt});  // initialized, cancelled, progress...

    if (http) {
        if (modern) {
            if (!http->protocolVersion.empty() && !bodyVersion.empty() && http->protocolVersion != bodyVersion)
                return done(fail(id, kHeaderMismatch, "Header mismatch: MCP-Protocol-Version '" + http->protocolVersion + "' does not match _meta '" + bodyVersion + "'", 400));
            if (!http->method.empty() && http->method != method)
                return done(fail(id, kHeaderMismatch, "Header mismatch: Mcp-Method '" + http->method + "' does not match body method '" + method + "'", 400));
            const std::string bodyName = params.value("name", params.value("uri", std::string()));
            if (!http->name.empty() && !encodedHeader(http->name) && !bodyName.empty() && http->name != bodyName)
                return done(fail(id, kHeaderMismatch, "Header mismatch: Mcp-Name '" + http->name + "' does not match body '" + bodyName + "'", 400));
        }
        // Legacy clients after initialize name their version in the header.
        if (!modern && method != "initialize" && !http->protocolVersion.empty() && !isLegacyVersion(http->protocolVersion) && http->protocolVersion != kModernVersion)
            return done(fail(id, kUnsupportedVersion, "Unsupported protocol version", 400, Json{{"supported", supportedVersions()}, {"requested", http->protocolVersion}}));
    }
    if (modern && !requested.empty() && requested != kModernVersion)
        return done(fail(id, kUnsupportedVersion, "Unsupported protocol version", http ? 400 : 200, Json{{"supported", supportedVersions()}, {"requested", requested}}));

    auto withType = [&](Json r) {
        if (modern) r["resultType"] = "complete";
        return r;
    };

    if (method == "initialize") {
        const std::string asked = params.value("protocolVersion", std::string());
        const std::string chosen = isLegacyVersion(asked) ? asked : std::string("2025-11-25");
        Json r{{"protocolVersion", chosen},
               {"capabilities", {{"tools", {{"listChanged", false}}}}},
               {"serverInfo", {{"name", m_name}, {"title", "AGR Engine"}, {"version", m_version}}},
               {"instructions", m_instructions}};
        return done(ok(id, std::move(r)));
    }
    if (method == "server/discover") {
        Json r{{"resultType", "complete"},
               {"supportedVersions", supportedVersions()},
               {"capabilities", {{"tools", Json::object()}}},
               {"_meta", {{"io.modelcontextprotocol/serverInfo", {{"name", m_name}, {"title", "AGR Engine"}, {"version", m_version}}}}},
               {"instructions", m_instructions},
               {"ttlMs", 0},
               {"cacheScope", "private"}};
        return done(ok(id, std::move(r)));
    }
    if (method == "ping") return done(ok(id, withType(Json::object())));
    if (method == "tools/list") {
        Json r = withType({{"tools", toolList(modern)}});
        if (modern) r["ttlMs"] = 0, r["cacheScope"] = "private";  // the tool set can change with the editor version
        return done(ok(id, std::move(r)));
    }
    if (method == "tools/call") return callTool(id, params, modern, std::move(done));
    if (method == "resources/list") {
        Json r = withType({{"resources", Json::array()}});
        if (modern) r["ttlMs"] = 0, r["cacheScope"] = "private";
        return done(ok(id, std::move(r)));
    }
    if (method == "prompts/list") {
        Json r = withType({{"prompts", Json::array()}});
        if (modern) r["ttlMs"] = 0, r["cacheScope"] = "private";
        return done(ok(id, std::move(r)));
    }
    if (method == "logging/setLevel") return done(ok(id, withType(Json::object())));
    return done(fail(id, kMethodNotFound, "Method not found: " + method, http && modern ? 404 : 200));
}

Json Server::toolList(bool modern) const {
    (void)modern;
    Json list = Json::array();
    for (const Tool& t : m_tools) {
        Json j{{"name", t.name}, {"description", t.description}, {"inputSchema", t.inputSchema}};
        if (!t.title.empty()) j["title"] = t.title;
        j["annotations"] = {{"title", t.title.empty() ? t.name : t.title},
                            {"readOnlyHint", t.readOnly},
                            {"destructiveHint", t.destructive},
                            {"idempotentHint", t.idempotent},
                            {"openWorldHint", false}};
        list.push_back(std::move(j));
    }
    return list;
}

void Server::callTool(const Json& id, const Json& params, bool modern, std::function<void(Response)> done) {
    if (!params.contains("name") || !params["name"].is_string()) return done(fail(id, kInvalidParams, "tools/call needs a tool name"));
    const std::string name = params["name"].get<std::string>();
    const Tool* tool = findTool(name);
    if (!tool) return done(fail(id, kInvalidParams, "Unknown tool: " + name));
    const Json args = params.contains("arguments") && params["arguments"].is_object() ? params["arguments"] : Json::object();

    CallRecord rec;
    rec.time = clock ? clock() : 0.0;
    rec.tool = name;
    rec.arguments = clip(args.dump(-1, ' ', false, Json::error_handler_t::replace), 160);
    rec.seq = ++m_calls;
    m_journal.push_back(rec);
    while (m_journal.size() > kJournalSize) m_journal.pop_front();
    const u64 seq = rec.seq;

    // The reply may come later (next frame): the tool must call it exactly once.
    auto answered = std::make_shared<bool>(false);
    Reply reply = [this, id, modern, seq, done, answered](ToolResult r) {
        if (*answered) return;
        *answered = true;
        for (CallRecord& c : m_journal)
            if (c.seq == seq) {
                c.pending = false;
                c.error = r.isError;
                std::string first;
                for (const Json& b : r.content)
                    if (b.value("type", "") == "text") {
                        first = b.value("text", "");
                        break;
                    } else if (b.value("type", "") == "image") {
                        first = "image";
                    }
                c.outcome = clip(first.substr(0, first.find('\n')), 120);
            }
        Json result{{"content", std::move(r.content)}, {"isError", r.isError}};
        if (!r.structured.is_null()) result["structuredContent"] = r.structured.is_object() ? std::move(r.structured) : Json{{"value", std::move(r.structured)}};
        if (modern) result["resultType"] = "complete";
        done(ok(id, std::move(result)));
    };
    try {
        tool->run(args, reply);
    } catch (const std::exception& e) {
        reply(ToolResult::error(std::string("Internal error in ") + name + ": " + e.what()));
    }
}

} // namespace agr::editor::mcp
