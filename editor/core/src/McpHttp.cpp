#include "agr/editor/McpHttp.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

#include "agr/core/Crypto.hpp"
#include "agr/core/Log.hpp"
#include "agr/net/Sockets.hpp"

namespace agr::editor::mcp {

namespace {

constexpr usize kMaxHeader = 64 * 1024;
constexpr usize kMaxBody = 16u << 20;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool sameSecret(std::string_view a, std::string_view b) {  // constant time for equal lengths
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (usize i = 0; i < a.size(); ++i) diff |= static_cast<unsigned>(a[i] ^ b[i]);
    return diff == 0;
}

const char* reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 411: return "Length Required";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        default: return "Status";
    }
}

} // namespace

std::string HttpRequest::header(std::string_view name) const {
    const std::string n = lower(name);
    for (const auto& [k, v] : headers)
        if (k == n) return v;
    return {};
}

long parseHttpRequest(std::string_view buffer, HttpRequest& out) {
    const usize end = buffer.find("\r\n\r\n");
    if (end == std::string_view::npos) return buffer.size() > kMaxHeader ? -1 : 0;
    if (end > kMaxHeader) return -1;
    std::string_view head = buffer.substr(0, end);
    out = HttpRequest{};
    usize lineEnd = head.find("\r\n");
    std::string_view first = head.substr(0, lineEnd);
    const usize s1 = first.find(' '), s2 = first.rfind(' ');
    if (s1 == std::string_view::npos || s2 == s1) return -1;
    out.method = std::string(first.substr(0, s1));
    out.target = std::string(first.substr(s1 + 1, s2 - s1 - 1));
    out.version = std::string(first.substr(s2 + 1));
    if (out.version.rfind("HTTP/1.", 0) != 0) return -1;
    while (lineEnd != std::string_view::npos) {
        const usize start = lineEnd + 2;
        lineEnd = head.find("\r\n", start);
        std::string_view line = head.substr(start, lineEnd == std::string_view::npos ? std::string_view::npos : lineEnd - start);
        if (line.empty()) continue;
        const usize colon = line.find(':');
        if (colon == std::string_view::npos || colon == 0) return -1;
        out.headers.emplace_back(lower(trim(line.substr(0, colon))), std::string(trim(line.substr(colon + 1))));
    }
    if (!out.header("transfer-encoding").empty()) return -1;  // chunked bodies are not accepted (411 upstream)
    usize length = 0;
    const std::string cl = out.header("content-length");
    if (!cl.empty()) {
        auto [p, ec] = std::from_chars(cl.data(), cl.data() + cl.size(), length);
        if (ec != std::errc{} || p != cl.data() + cl.size() || length > kMaxBody) return -1;
    }
    const usize total = end + 4 + length;
    if (buffer.size() < total) return 0;
    out.body = std::string(buffer.substr(end + 4, length));
    return static_cast<long>(total);
}

bool localOrigin(std::string_view origin) {
    if (origin.empty()) return true;
    std::string o = lower(origin);
    for (const char* scheme : {"http://", "https://"})
        if (o.rfind(scheme, 0) == 0) {
            o = o.substr(std::string_view(scheme).size());
            const usize slash = o.find('/');
            if (slash != std::string::npos) o = o.substr(0, slash);
            std::string host = o;
            if (!host.empty() && host.front() == '[') host = host.substr(0, host.find(']') + 1);  // [::1]:port
            else host = host.substr(0, host.find(':'));
            return host == "localhost" || host == "127.0.0.1" || host == "[::1]";
        }
    return false;
}

std::string makeToken() {
    static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    u8 bytes[32];
    crypto::randomBytes(bytes, sizeof bytes);
    std::string t;
    for (u8 b : bytes) t += alphabet[b & 63];
    return t;
}

struct HttpServer::Connection {
    std::unique_ptr<net::TcpConnection> tcp;
    std::string in;
    bool waiting = false;       ///< a tool is still working on the current request
    bool closeAfterFlush = false;
    f64 lastActivity = 0.0;
};

HttpServer::HttpServer(Server& server) : m_server(server) {}
HttpServer::~HttpServer() { stop(); }

Status HttpServer::start(const HttpOptions& options) {
    stop();
    if (!options.localOnly && options.token.empty())
        return makeError(Error::Code::InvalidArgument, "Refusing to listen on the network without an access token");
    auto listener = net::TcpServer::listen(options.port, options.localOnly);
    if (!listener) return makeError(Error::Code::IOError, "MCP server: cannot listen on port " + std::to_string(options.port) + " (" + listener.error().message + ")");
    m_listener = std::move(listener.value());
    m_options = options;
    m_options.port = m_listener->port();
    AGR_LOG_INFO("MCP", "listening on http://{}:{}/mcp", options.localOnly ? "127.0.0.1" : "0.0.0.0", m_options.port);
    return {};
}

void HttpServer::stop() {
    if (!m_listener) return;
    m_connections.clear();  // pending tool replies find their connection gone and drop the answer
    m_listener.reset();
    AGR_LOG_INFO("MCP", "server stopped");
}

u16 HttpServer::port() const { return m_listener ? m_listener->port() : m_options.port; }

void HttpServer::poll() {
    if (!m_listener) return;
    const f64 now = clock ? clock() : 0.0;
    for (int i = 0; i < 16; ++i) {
        auto c = m_listener->accept();
        if (!c) break;
        auto conn = std::make_shared<Connection>();
        conn->tcp = std::move(c);
        conn->lastActivity = now;
        m_connections.push_back(std::move(conn));
    }
    for (auto& c : m_connections) {
        c->tcp->poll();
        std::string bytes = c->tcp->receive();
        if (!bytes.empty()) {
            c->in += bytes;
            c->lastActivity = now;
        }
        if (!c->waiting && !c->closeAfterFlush) process(*c);
        c->tcp->poll();
        if (c->closeAfterFlush && c->tcp->pendingBytes() == 0) c->tcp->close();
    }
    std::erase_if(m_connections, [&](const std::shared_ptr<Connection>& c) {
        return c->tcp->closed() || (!c->waiting && clock && now - c->lastActivity > idleTimeout);
    });
}

void HttpServer::respond(Connection& c, int status, std::string_view contentType, std::string body, bool close,
                         const std::vector<std::pair<std::string, std::string>>& extra) {
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + reason(status) + "\r\n";
    if (!contentType.empty()) out += "Content-Type: " + std::string(contentType) + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\n";
    for (const auto& [k, v] : extra) out += k + ": " + v + "\r\n";
    out += close ? "Connection: close\r\n" : "Connection: keep-alive\r\n";
    out += "\r\n";
    out += body;
    c.tcp->send(out);
    if (close) c.closeAfterFlush = true;
}

void HttpServer::process(Connection& c) {
    HttpRequest req;
    const long used = parseHttpRequest(c.in, req);
    if (used == 0) return;
    if (used < 0) {
        respond(c, c.in.find("ransfer-") != std::string::npos ? 411 : 400, "text/plain", "Bad HTTP request\n", true);
        c.in.clear();
        return;
    }
    c.in.erase(0, static_cast<usize>(used));
    const bool close = lower(req.header("connection")) == "close" || req.version == "HTTP/1.0";
    std::string path = req.target.substr(0, req.target.find('?'));

    // Access token: header or last path segment.
    // tokenOk: a token is configured and this request carries it. Only that lets a non-local
    // origin in (a page in the user's browser cannot know the token).
    bool tokenOk = false;
    if (!m_options.token.empty()) {
        const std::string auth = req.header("authorization");
        if (auth.size() > 7 && lower(auth.substr(0, 7)) == "bearer ") tokenOk = sameSecret(trim(std::string_view(auth).substr(7)), m_options.token);
        const std::string prefix = "/mcp/";
        if (path.rfind(prefix, 0) == 0) {
            tokenOk = tokenOk || sameSecret(std::string_view(path).substr(prefix.size()), m_options.token);
            path = "/mcp";
        }
    }
    const bool authorized = m_options.token.empty() || tokenOk;
    const std::string origin = req.header("origin");
    std::vector<std::pair<std::string, std::string>> cors;
    if (!origin.empty() && (localOrigin(origin) || tokenOk)) {
        cors = {{"Access-Control-Allow-Origin", origin},
                {"Access-Control-Allow-Headers", "Content-Type, Authorization, MCP-Protocol-Version, Mcp-Method, Mcp-Name, Mcp-Session-Id"},
                {"Access-Control-Allow-Methods", "POST, OPTIONS"},
                {"Vary", "Origin"}};
    }
    // DNS rebinding: a web page may reach 127.0.0.1 but cannot fake its Origin.
    if (!origin.empty() && !localOrigin(origin) && !tokenOk) {
        respond(c, 403, "application/json", rpcError(nullptr, -32000, "Forbidden origin: " + origin), close);
        return;
    }
    if (req.method == "OPTIONS") {
        respond(c, 204, "", "", close, cors);
        return;
    }
    if (path == "/" && req.method == "GET") {
        respond(c, 200, "text/plain; charset=utf-8",
                "AGR Engine MCP server. Endpoint: POST /mcp (Model Context Protocol, Streamable HTTP).\n", close, cors);
        return;
    }
    if (path != "/mcp") {
        respond(c, 404, "text/plain", "Not found. The MCP endpoint is /mcp\n", close, cors);
        return;
    }
    if (!authorized) {
        respond(c, 401, "application/json", rpcError(nullptr, -32001, "Missing or wrong access token (Authorization: Bearer TOKEN, or /mcp/TOKEN)"), close, cors);
        return;
    }
    if (req.method != "POST") {
        auto extra = cors;
        extra.emplace_back("Allow", "POST");
        respond(c, 405, "text/plain", "This server does not open SSE streams: POST JSON-RPC messages to /mcp\n", close, extra);
        return;
    }
    HttpInfo info{req.header("mcp-protocol-version"), req.header("mcp-method"), req.header("mcp-name")};
    c.waiting = true;
    // The connection may be gone when a late tool answers: hold it weakly.
    std::weak_ptr<Connection> weak;
    for (auto& sp : m_connections)
        if (sp.get() == &c) weak = sp;
    m_server.handle(req.body, &info, [this, weak, close, cors](Response r) {
        auto conn = weak.lock();
        if (!conn) return;
        conn->waiting = false;
        if (r.body) respond(*conn, r.status, "application/json", std::move(*r.body), close, cors);
        else respond(*conn, r.status == 200 ? 202 : r.status, "", "", close, cors);
        conn->tcp->poll();
    });
}

std::string findTunnelUrl(std::string_view log) {
    static constexpr std::string_view kSuffix = ".trycloudflare.com";
    for (usize at = log.find("https://"); at != std::string_view::npos; at = log.find("https://", at + 1)) {
        usize end = at + 8;
        while (end < log.size() && (std::isalnum(static_cast<unsigned char>(log[end])) || log[end] == '-' || log[end] == '.')) ++end;
        const std::string_view host = log.substr(at + 8, end - at - 8);
        // "api.trycloudflare.com" is the service cloudflared calls, not the tunnel's address
        if (host.size() > kSuffix.size() && host.substr(host.size() - kSuffix.size()) == kSuffix && host != "api.trycloudflare.com")
            return std::string(log.substr(at, end - at));
    }
    return {};
}

} // namespace agr::editor::mcp
