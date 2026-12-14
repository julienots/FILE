#pragma once
// stdio transport of the MCP server: a relay that clients launching a command (Claude Desktop,
// most IDEs) start as "agr_editor --mcp-stdio". It reads newline-delimited JSON-RPC messages on
// stdin, forwards each one to the editor's HTTP endpoint (McpHttp) and writes the answers on
// stdout, so the AI drives the editor window the user sees.
#include <functional>
#include <iosfwd>
#include <string>

#include "agr/core/Types.hpp"

namespace agr::editor::mcp {

struct StdioRelayOptions {
    u16 port = 8765;
    std::string token;                     ///< Sent as a bearer token when the editor requires one.
    std::function<bool()> launchEditor;    ///< Starts the editor when it is not running (false: could not).
    f64 startTimeoutSeconds = 45.0;        ///< Wait for a launched editor to answer.
    f64 requestTimeoutSeconds = 300.0;     ///< One tool call (screenshots wait for frames, generation takes time).
};

/// Runs until `in` ends; returns the process exit code. Never writes anything but protocol
/// messages to `out`.
int runStdioRelay(std::istream& in, std::ostream& out, const StdioRelayOptions& options);

} // namespace agr::editor::mcp
