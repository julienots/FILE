#pragma once
// Streamable HTTP transport of the editor's MCP server: a small HTTP/1.1 server on the editor's
// main thread (poll() once per frame), POST /mcp only.
//
// Security: binds to 127.0.0.1 by default. Browsers' DNS-rebinding attacks are refused by the
// Origin check (only localhost origins, unless the request carries the access token). With a
// token set, every request needs "Authorization: Bearer TOKEN" or the path /mcp/TOKEN (for
// clients that cannot send headers, e.g. a ChatGPT connector through a tunnel).

#include <memory>
#include <string>
#include <vector>

#include "agr/core/Result.hpp"
#include "agr/editor/McpServer.hpp"

namespace agr::net {
class TcpServer;
class TcpConnection;
} // namespace agr::net

namespace agr::editor::mcp {

struct HttpOptions {
    u16 port = 8765;
    bool localOnly = true;   ///< false: every network interface (needs a token)
    std::string token;       ///< "" = no token required (local only)
};

/// A parsed HTTP request (exposed for the tests).
struct HttpRequest {
    std::string method, target, version;
    std::vector<std::pair<std::string, std::string>> headers;  ///< names lower-cased
    std::string body;
    std::string header(std::string_view name) const;
};

/// Parses one request from the front of `buffer`. Returns the bytes consumed (0 = incomplete),
/// or -1 when the request is malformed / too large.
long parseHttpRequest(std::string_view buffer, HttpRequest& out);

/// True when the Origin header value is a localhost origin (any port), or absent.
bool localOrigin(std::string_view origin);

class HttpServer {
public:
    explicit HttpServer(Server& server);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    Status start(const HttpOptions& options);
    void stop();
    bool running() const { return m_listener != nullptr; }
    u16 port() const;
    const HttpOptions& options() const { return m_options; }
    usize connections() const { return m_connections.size(); }
    /// Accepts, reads, answers. Call every frame on the thread that owns the editor.
    void poll();
    /// Seconds without activity before a keep-alive connection is closed.
    f64 idleTimeout = 120.0;
    std::function<f64()> clock;

private:
    struct Connection;
    void process(Connection& c);
    void respond(Connection& c, int status, std::string_view contentType, std::string body, bool close,
                 const std::vector<std::pair<std::string, std::string>>& extra = {});

    Server& m_server;
    HttpOptions m_options;
    std::unique_ptr<net::TcpServer> m_listener;
    std::vector<std::shared_ptr<Connection>> m_connections;
};

/// Random URL-safe access token (32 characters).
std::string makeToken();

/// Public HTTPS address printed by a "cloudflared tunnel --url" quick tunnel
/// (https://<words>.trycloudflare.com), "" until it appears in `log`.
std::string findTunnelUrl(std::string_view log);

} // namespace agr::editor::mcp
