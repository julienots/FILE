#pragma once
// Model Context Protocol server core: lets an AI client (Claude, ChatGPT, any MCP client) drive
// the editor through tools. Transport-agnostic: the HTTP transport (McpHttp.hpp) and the stdio
// relay feed it one JSON-RPC message at a time.
//
// Both protocol eras are served:
//   - modern (2026-07-28): stateless, every request carries its version in params._meta,
//     server/discover, resultType / ttlMs / cacheScope in results, HTTP header validation;
//   - legacy (2024-11-05 .. 2025-11-25): initialize handshake, then plain requests.
// Tools run on the thread that calls handle() (the editor's main thread); a tool may answer
// later (a screenshot waits for the next rendered frame) by keeping its Reply.

#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "agr/core/Types.hpp"

namespace agr::editor::mcp {

using Json = nlohmann::ordered_json;

inline constexpr const char* kModernVersion = "2026-07-28";
/// Every version served, newest first.
const std::vector<std::string>& supportedVersions();
bool isLegacyVersion(std::string_view v);

/// What a tool returns: content blocks for the model, optional structured JSON, error flag.
struct ToolResult {
    Json content = Json::array();
    Json structured;  ///< null = none
    bool isError = false;

    static ToolResult text(std::string text);
    static ToolResult error(std::string message);
    /// Structured result; `summary` (or the JSON itself) also goes in a text block.
    static ToolResult json(Json value, std::string summary = {});
    /// A PNG image with an optional caption.
    static ToolResult image(const std::string& pngBytes, std::string caption = {});
};

using Reply = std::function<void(ToolResult)>;

struct Tool {
    std::string name;
    std::string title;
    std::string description;
    Json inputSchema = Json{{"type", "object"}, {"properties", Json::object()}};
    bool readOnly = false;
    bool destructive = false;
    bool idempotent = false;
    /// Answers through `reply`, now or later (exactly once).
    std::function<void(const Json& args, Reply reply)> run;
};

/// HTTP request metadata (empty when the message came from stdio).
struct HttpInfo {
    std::string protocolVersion;  ///< MCP-Protocol-Version header ("" = absent)
    std::string method;           ///< Mcp-Method header
    std::string name;             ///< Mcp-Name header
};

struct Response {
    int status = 200;                 ///< HTTP status (stdio ignores it)
    std::optional<std::string> body;  ///< nullopt: notification accepted, nothing to send (HTTP 202)
};

/// One tool call, for the editor's journal (the user sees what the AI did).
struct CallRecord {
    f64 time = 0.0;
    std::string tool;
    std::string arguments;  ///< compact JSON, truncated
    std::string outcome;    ///< first line of the result, truncated
    bool error = false;
    bool pending = true;
    u64 seq = 0;
};

class Server {
public:
    Server(std::string name, std::string version, std::string instructions);

    void addTool(Tool tool);
    /// Convenience: synchronous tool.
    void addTool(std::string name, std::string title, std::string description, Json inputSchema,
                 std::function<ToolResult(const Json&)> fn, bool readOnly = false, bool destructive = false);
    const std::vector<Tool>& tools() const { return m_tools; }
    const Tool* findTool(std::string_view name) const;

    /// Handles one JSON-RPC message. `done` is called exactly once, maybe after handle() returns.
    void handle(std::string_view body, const HttpInfo* http, std::function<void(Response)> done);

    const std::deque<CallRecord>& journal() const { return m_journal; }
    u64 callCount() const { return m_calls; }
    std::function<f64()> clock;  ///< seconds, for the journal

private:
    void dispatch(const Json& msg, const HttpInfo* http, std::function<void(Response)> done);
    Json toolList(bool modern) const;
    void callTool(const Json& id, const Json& params, bool modern, std::function<void(Response)> done);

    std::string m_name, m_version, m_instructions;
    std::vector<Tool> m_tools;
    std::deque<CallRecord> m_journal;
    u64 m_calls = 0;
};

/// JSON-RPC helpers (also used by the tests and the stdio relay).
std::string rpcError(const Json& id, int code, std::string_view message, const Json& data = nullptr);

} // namespace agr::editor::mcp
