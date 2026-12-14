// MCP server of the editor: protocol (legacy and modern eras), HTTP transport, and the tools on a
// real project (headless engine), each change being one undo step.
#include <doctest/doctest.h>

#include <filesystem>
#include <atomic>
#include <fstream>
#include <sstream>
#include <thread>

#include "agr/animation/ControlRig3D.hpp"
#include "agr/core/Log.hpp"
#include "agr/core/Uuid.hpp"
#include "agr/editor/EditorContext.hpp"
#include "agr/editor/McpHttp.hpp"
#include "agr/editor/McpServer.hpp"
#include "agr/editor/McpStdio.hpp"
#include "agr/editor/McpTools.hpp"
#include "agr/editor/Project.hpp"
#include "agr/editor/SceneTemplates.hpp"
#include "agr/net/Sockets.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/runtime/Input.hpp"
#include "agr/ui/UISystem.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/physics3d/Combat3D.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include "agr/animation/AnimationPlugin.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"

using namespace agr;
using namespace agr::editor;
using mcp::Json;
namespace fs = std::filesystem;

namespace {

/// Sends one message and returns (status, parsed body or null).
std::pair<int, Json> call(mcp::Server& s, const Json& msg, const mcp::HttpInfo* http = nullptr) {
    std::pair<int, Json> out{0, nullptr};
    bool done = false;
    s.handle(msg.dump(), http, [&](mcp::Response r) {
        out.first = r.status;
        if (r.body) out.second = Json::parse(*r.body);
        done = true;
    });
    REQUIRE(done);
    return out;
}

Json req(const char* method, Json params = Json::object(), int id = 1) { return {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}; }

Json modernMeta() { return {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"}, {"io.modelcontextprotocol/clientInfo", {{"name", "test"}, {"version", "1"}}}}; }

struct Fixture {
    fs::path root = fs::temp_directory_path() / ("agr_mcp_" + Uuid::generate().toString());
    EngineConfig config;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<EditorContext> ctx;
    mcp::Server server{"agr-engine", "test", "instructions"};

    explicit Fixture(ProjectMode mode = ProjectMode::Mode3D, bool gamePlugins = false) {
        config.headless = true;
        config.workerThreads = 1;
        config.userDirectory = (root / "user").string();
        config.assetsDirectory = root.string();
        engine = std::make_unique<Engine>(config);
        if (gamePlugins) {  // scripts and 3D physics, as in the editor
            engine->plugins().addStatic(std::make_unique<AnimationPlugin>());
            engine->plugins().addStatic(std::make_unique<Physics3DPlugin>());
            engine->plugins().addStatic(std::make_unique<ScriptPlugin>());
        }
        REQUIRE(engine->initialize(nullptr));
        ctx = std::make_unique<EditorContext>(*engine);
        ProjectSettings settings;
        settings.name = "Jeu IA";
        settings.mode = mode;
        auto project = Project::create(root / "game", settings, defaultTemplateFor(mode), AGR_TEST_TEMPLATE_ASSETS);
        REQUIRE(project);
        REQUIRE(ctx->openProject(std::move(project.value())));
        McpEditorHooks hooks;
        hooks.context = [this] { return ctx.get(); };
        hooks.editorVersion = "test";
        hooks.everyFrame = [this](std::function<bool(f64)> step) { steps.push_back(std::move(step)); };
        registerEditorTools(server, hooks);
    }
    ~Fixture() {
        ctx.reset();
        engine.reset();
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    /// tools/call; returns the result object.
    Json tool(const std::string& name, Json args = Json::object()) {
        auto [status, body] = call(server, req("tools/call", {{"name", name}, {"arguments", args}}));
        REQUIRE(status == 200);
        REQUIRE(body.contains("result"));
        return body["result"];
    }
    static std::string text(const Json& r) {
        std::string t;
        for (const auto& b : r["content"])
            if (b["type"] == "text") t += b["text"].get<std::string>();
        return t;
    }
    Scene& scene() { return ctx->scene(); }
    std::vector<std::function<bool(f64)>> steps;  ///< Timed actions, run by frame() like the editor does.
    void frame(f64 dt) {
        auto now = std::move(steps);
        steps.clear();
        for (auto& f : now)
            if (f(dt)) steps.push_back(std::move(f));
    }
};

} // namespace

TEST_SUITE("mcp") {

TEST_CASE("legacy handshake: initialize negotiates the version, notifications get no answer") {
    mcp::Server s("agr-engine", "1.0", "hello");
    auto [st, r] = call(s, req("initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()}, {"clientInfo", {{"name", "c"}, {"version", "1"}}}}));
    CHECK(st == 200);
    CHECK(r["result"]["protocolVersion"] == "2025-06-18");
    CHECK(r["result"]["serverInfo"]["name"] == "agr-engine");
    CHECK(r["result"]["capabilities"].contains("tools"));
    CHECK(r["result"]["instructions"] == "hello");
    auto [st2, r2] = call(s, req("initialize", {{"protocolVersion", "1999-01-01"}}));
    CHECK(r2["result"]["protocolVersion"] == "2025-11-25");  // unknown: our newest legacy version
    auto [st3, r3] = call(s, Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
    CHECK(st3 == 202);
    CHECK(r3.is_null());
    auto [st4, r4] = call(s, req("ping"));
    CHECK(r4["result"].is_object());
    CHECK_FALSE(r4["result"].contains("resultType"));
    auto [st5, r5] = call(s, req("nothing/here"));
    CHECK(st5 == 200);
    CHECK(r5["error"]["code"] == -32601);
}

TEST_CASE("modern era: discover, per-request version, result types, version and header errors") {
    mcp::Server s("agr-engine", "1.0", "hello");
    s.addTool("echo", "Echo", "Echoes", Json{{"type", "object"}}, [](const Json& a) { return mcp::ToolResult::json(a); }, true);
    auto [st, d] = call(s, req("server/discover", {{"_meta", modernMeta()}}));
    CHECK(d["result"]["resultType"] == "complete");
    CHECK(d["result"]["supportedVersions"][0] == "2026-07-28");
    CHECK(d["result"]["_meta"]["io.modelcontextprotocol/serverInfo"]["name"] == "agr-engine");
    CHECK(d["result"].contains("ttlMs"));
    CHECK(d["result"]["cacheScope"] == "private");

    auto [st2, l] = call(s, req("tools/list", {{"_meta", modernMeta()}}));
    CHECK(l["result"]["resultType"] == "complete");
    CHECK(l["result"]["tools"][0]["name"] == "echo");
    CHECK(l["result"]["tools"][0]["annotations"]["readOnlyHint"] == true);

    auto [st3, c] = call(s, req("tools/call", {{"name", "echo"}, {"arguments", {{"x", 1}}}, {"_meta", modernMeta()}}));
    CHECK(c["result"]["resultType"] == "complete");
    CHECK(c["result"]["structuredContent"]["x"] == 1);
    CHECK(c["result"]["isError"] == false);

    Json old = modernMeta();
    old["io.modelcontextprotocol/protocolVersion"] = "2031-01-01";
    mcp::HttpInfo http{"2031-01-01", "tools/list", ""};
    auto [st4, u] = call(s, req("tools/list", {{"_meta", old}}), &http);
    CHECK(st4 == 400);
    CHECK(u["error"]["code"] == -32022);
    CHECK(u["error"]["data"]["requested"] == "2031-01-01");
    CHECK(u["error"]["data"]["supported"].size() >= 2);

    mcp::HttpInfo mismatch{"2026-07-28", "tools/list", ""};
    auto [st5, m] = call(s, req("tools/call", {{"name", "echo"}, {"_meta", modernMeta()}}), &mismatch);
    CHECK(st5 == 400);
    CHECK(m["error"]["code"] == -32020);
    mcp::HttpInfo badName{"2026-07-28", "tools/call", "other"};
    auto [st6, n] = call(s, req("tools/call", {{"name", "echo"}, {"_meta", modernMeta()}}), &badName);
    CHECK(n["error"]["code"] == -32020);
    mcp::HttpInfo good{"2026-07-28", "nothing", ""};
    auto [st7, nf] = call(s, req("nothing", {{"_meta", modernMeta()}}), &good);
    CHECK(st7 == 404);
    CHECK(nf["error"]["code"] == -32601);
}

TEST_CASE("bad messages, unknown tools, tool errors and late answers") {
    mcp::Server s("agr-engine", "1.0", "");
    bool got = false;
    s.handle("{not json", nullptr, [&](mcp::Response r) {
        got = true;
        CHECK(r.status == 400);
        CHECK(Json::parse(*r.body)["error"]["code"] == -32700);
    });
    CHECK(got);
    auto [st, b] = call(s, Json::array({req("ping")}));
    CHECK(b["error"]["code"] == -32600);
    auto [st2, u] = call(s, req("tools/call", {{"name", "missing"}}));
    CHECK(u["error"]["code"] == -32602);
    s.addTool("fail", "", "", Json{{"type", "object"}}, [](const Json&) { return mcp::ToolResult::error("nope"); });
    auto [st3, f] = call(s, req("tools/call", {{"name", "fail"}}));
    CHECK(f["result"]["isError"] == true);
    CHECK(f["result"]["content"][0]["text"] == "nope");
    CHECK(s.journal().back().error);

    mcp::Reply later;
    mcp::Tool t;
    t.name = "later";
    t.run = [&](const Json&, mcp::Reply r) { later = r; };
    s.addTool(t);
    std::optional<mcp::Response> resp;
    s.handle(req("tools/call", {{"name", "later"}}).dump(), nullptr, [&](mcp::Response r) { resp = r; });
    CHECK_FALSE(resp);
    CHECK(s.journal().back().pending);
    later(mcp::ToolResult::image(std::string("\x89PNG", 4)));
    REQUIRE(resp);
    const Json body = Json::parse(*resp->body);
    CHECK(body["result"]["content"][0]["type"] == "image");
    CHECK(body["result"]["content"][0]["data"] == "iVBORw==");
    CHECK_FALSE(s.journal().back().pending);
    later(mcp::ToolResult::text("twice"));  // ignored
}

TEST_CASE("HTTP: request parsing and local origins") {
    mcp::HttpRequest r;
    CHECK(mcp::parseHttpRequest("POST /mcp HTTP/1.1\r\nContent-Length: 5\r\n\r\nab", r) == 0);
    const std::string full = "POST /mcp HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\nMcp-Method: ping\r\n\r\n{}NEXT";
    CHECK(mcp::parseHttpRequest(full, r) == static_cast<long>(full.size() - 4));
    CHECK(r.method == "POST");
    CHECK(r.target == "/mcp");
    CHECK(r.header("MCP-METHOD") == "ping");
    CHECK(r.body == "{}");
    CHECK(mcp::parseHttpRequest("garbage\r\n\r\n", r) == -1);
    CHECK(mcp::parseHttpRequest("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", r) == -1);
    CHECK(mcp::localOrigin(""));
    CHECK(mcp::localOrigin("http://localhost:6274"));
    CHECK(mcp::localOrigin("http://127.0.0.1"));
    CHECK(mcp::localOrigin("http://[::1]:3000"));
    CHECK_FALSE(mcp::localOrigin("https://evil.example"));
    CHECK_FALSE(mcp::localOrigin("http://localhost.evil.example"));
}

TEST_CASE("HTTP: the public address of a cloudflared quick tunnel is found in its log") {
    const std::string log =
        "2026-12-14T07:50:01Z INF Requesting new quick Tunnel on trycloudflare.com...\n"
        "2026-12-14T07:50:01Z INF POST https://api.trycloudflare.com/tunnel\n"
        "2026-12-14T07:50:03Z INF +--------------------------------------------------------------------------------------------+\n"
        "2026-12-14T07:50:03Z INF |  Your quick Tunnel has been created! Visit it at (it may take some time to be reachable):  |\n"
        "2026-12-14T07:50:03Z INF |  https://bright-forest-copper-lane.trycloudflare.com                                       |\n";
    CHECK(mcp::findTunnelUrl(log) == "https://bright-forest-copper-lane.trycloudflare.com");
    CHECK(mcp::findTunnelUrl("INF Requesting new quick Tunnel on trycloudflare.com...\nPOST https://api.trycloudflare.com/tunnel") == "");
    CHECK(mcp::findTunnelUrl("https://evil.example/x.trycloudflare.com") == "");
}

TEST_CASE("HTTP server: answers over a real socket, refuses foreign origins, enforces the token") {
    mcp::Server s("agr-engine", "1.0", "");
    mcp::HttpServer http(s);
    mcp::HttpOptions o;
    o.port = 0;  // any free port
    REQUIRE(http.start(o));
    auto exchange = [&](const std::string& raw) {
        auto c = net::TcpConnection::connect("127.0.0.1", http.port());
        REQUIRE(c);
        auto& conn = *c.value();
        std::string got;
        bool sent = false;
        for (int i = 0; i < 2000 && got.find("\r\n\r\n") == std::string::npos; ++i) {
            conn.poll();
            if (conn.connected() && !sent) sent = conn.send(raw);
            http.poll();
            conn.poll();
            got += conn.receive();
        }
        for (int i = 0; i < 50; ++i) {  // rest of the body
            http.poll();
            conn.poll();
            got += conn.receive();
        }
        return got;
    };
    const std::string body = req("ping").dump();
    auto post = [&](std::string path, std::string extra) {
        return "POST " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\n" + extra +
               "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    };
    std::string r = exchange(post("/mcp", ""));
    CHECK(r.rfind("HTTP/1.1 200", 0) == 0);
    CHECK(r.find("\"result\"") != std::string::npos);
    const std::string evil = exchange(post("/mcp", "Origin: https://evil.example\r\n"));
    INFO(evil);
    CHECK(evil.rfind("HTTP/1.1 403", 0) == 0);
    CHECK(exchange(post("/mcp", "Origin: http://localhost:6274\r\n")).rfind("HTTP/1.1 200", 0) == 0);
    CHECK(exchange("GET /mcp HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n").rfind("HTTP/1.1 405", 0) == 0);
    CHECK(exchange(post("/other", "")).rfind("HTTP/1.1 404", 0) == 0);

    o.token = "secret-token";
    REQUIRE(http.start(o));
    CHECK(exchange(post("/mcp", "")).rfind("HTTP/1.1 401", 0) == 0);
    CHECK(exchange(post("/mcp", "Authorization: Bearer wrong\r\n")).rfind("HTTP/1.1 401", 0) == 0);
    CHECK(exchange(post("/mcp", "Authorization: Bearer secret-token\r\n")).rfind("HTTP/1.1 200", 0) == 0);
    CHECK(exchange(post("/mcp/secret-token", "")).rfind("HTTP/1.1 200", 0) == 0);
    // With the token, a remote origin (a tunnel, ChatGPT) is accepted.
    CHECK(exchange(post("/mcp/secret-token", "Origin: https://chatgpt.com\r\n")).rfind("HTTP/1.1 200", 0) == 0);

    mcp::HttpOptions open;
    open.localOnly = false;
    CHECK_FALSE(http.start(open));  // the network without a token: refused
    http.stop();
    CHECK(mcp::makeToken().size() == 32);
    CHECK(mcp::makeToken() != mcp::makeToken());
}

TEST_CASE("stdio relay: forwards each line to the editor and writes one answer per line") {
    mcp::Server s("agr-engine", "1.0", "");
    s.addTool("echo", "Echo", "Returns its text", Json{{"type", "object"}}, [](const Json& a) { return mcp::ToolResult::text(a.value("text", "")); }, true);
    mcp::HttpServer http(s);
    mcp::HttpOptions o;
    o.port = 0;
    o.token = "secret-token";
    REQUIRE(http.start(o));

    std::istringstream in(
        req("initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", Json::object()}, {"clientInfo", {{"name", "t"}, {"version", "1"}}}}, 1).dump() + "\n" +
        Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}.dump() + "\n\n" +
        "not json\n" +
        req("tools/call", {{"name", "echo"}, {"arguments", {{"text", "ligne\navec retour"}}}}, 2).dump() + "\n" +
        req("tools/list", {{"_meta", modernMeta()}}, 3).dump() + "\n");
    std::ostringstream out;
    mcp::StdioRelayOptions ro;
    ro.port = http.port();
    ro.token = "secret-token";
    std::atomic<bool> finished{false};
    std::thread relay([&] {
        (void)mcp::runStdioRelay(in, out, ro);
        finished = true;
    });
    for (int i = 0; i < 20000 && !finished; ++i) {  // the editor's frame loop
        http.poll();
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    relay.join();
    REQUIRE(finished);

    std::vector<Json> lines;
    std::istringstream got(out.str());
    for (std::string l; std::getline(got, l);) lines.push_back(Json::parse(l));
    REQUIRE(lines.size() == 4);  // no answer to the notification nor to the blank line
    CHECK(lines[0]["result"]["protocolVersion"] == "2025-06-18");
    CHECK(lines[1]["error"]["code"] == -32700);
    CHECK(lines[2]["result"]["content"][0]["text"] == "ligne\navec retour");  // newline escaped: still one line
    CHECK(lines[3]["result"]["resultType"] == "complete");
    CHECK(lines[3]["result"]["tools"].size() == 1);

    // Without the token the editor refuses; the relay turns it into an error for the client.
    std::istringstream in2(req("ping", {}, 7).dump() + "\n");
    std::ostringstream out2;
    ro.token.clear();
    finished = false;
    std::thread relay2([&] {
        (void)mcp::runStdioRelay(in2, out2, ro);
        finished = true;
    });
    for (int i = 0; i < 20000 && !finished; ++i) {
        http.poll();
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    relay2.join();
    const Json refused = Json::parse(out2.str());
    CHECK(refused["id"] == 7);
    CHECK(refused.contains("error"));

    // Editor not running and no way to start it: a clear error, not silence.
    http.stop();
    std::istringstream in3(req("ping", {}, 8).dump() + "\n");
    std::ostringstream out3;
    ro.launchEditor = [] { return false; };
    (void)mcp::runStdioRelay(in3, out3, ro);
    const Json down = Json::parse(out3.str());
    CHECK(down["error"]["code"] == -32603);
    CHECK(down["error"]["message"].get<std::string>().find("not reachable") != std::string::npos);
}

TEST_CASE("tools: build a scene by reflection, one undo step per call, failures leave no trace") {
    Fixture f;
    const std::string state = Fixture::text(f.tool("editor_state"));
    CHECK(state.find("Jeu IA") != std::string::npos);
    CHECK(f.tool("list_component_types")["isError"] == false);
    const Json tf = f.tool("list_component_types", {{"component", "Transform"}});
    CHECK(Fixture::text(tf).find("position") != std::string::npos);

    const usize entities = f.scene().entityCount();
    const usize history = f.ctx->undoStack().position();
    const Json made = f.tool("create_entity", {{"kind", "Cube"}, {"name", "Caisse"}, {"position", {1, 2, 3}}, {"rotation", {0, 90, 0}},
                                              {"components", {{"RigidBody", {{"mass", 4.5}}}}}});
    REQUIRE(made["isError"] == false);
    const std::string id = made["structuredContent"]["id"];
    CHECK(f.ctx->undoStack().position() == history + 1);  // create + rename + place + component: one step
    CHECK(f.ctx->undoStack().undoLabel() == "IA : Créer Cube");
    const ecs::Entity e = f.scene().findByUuid(Uuid::fromString(id));
    REQUIRE_FALSE(e.isNull());
    CHECK(f.scene().registry().get<NameComponent>(e).name == "Caisse");

    const Json got = f.tool("get_entity", {{"entity", "Caisse"}});
    const Json& comps = got["structuredContent"]["components"];
    CHECK(comps["Transform"]["position"] == Json::array({1, 2, 3}));
    CHECK(comps["Transform"]["rotation"][1].get<float>() == doctest::Approx(90.0f).epsilon(0.001));
    CHECK(comps["RigidBody"]["mass"].get<float>() == doctest::Approx(4.5f));

    const Json set = f.tool("set_fields", {{"entity", id}, {"component", "Transform"}, {"fields", {{"scale", {2, 2, 2}}}}});
    CHECK(set["isError"] == false);
    CHECK(set["structuredContent"]["scale"] == Json::array({2, 2, 2}));

    // A bad field: an error the model can read, and nothing changed.
    const usize before = f.ctx->undoStack().position();
    const Json bad = f.tool("set_fields", {{"entity", id}, {"component", "Transform"}, {"fields", {{"scale", {5, 5, 5}}, {"colour", 1}}}});
    CHECK(bad["isError"] == true);
    CHECK(Fixture::text(bad).find("position") != std::string::npos);  // lists the valid fields
    CHECK(f.ctx->undoStack().position() == before);
    CHECK(f.scene().registry().get<TransformComponent>(f.scene().findByUuid(Uuid::fromString(id))).scale.x == doctest::Approx(2.0f));

    CHECK(f.tool("get_entity", {{"entity", "Nobody"}})["isError"] == true);
    CHECK(Fixture::text(f.tool("scene_tree")).find("Caisse  [" + id + "]") != std::string::npos);
    CHECK(f.tool("find_entities", {{"component", "RigidBody"}})["structuredContent"]["entities"].size() >= 1);

    const Json child = f.tool("create_entity", {{"name", "Enfant"}, {"parent", "Caisse"}});
    CHECK(child["structuredContent"]["path"] == "Caisse/Enfant");
    CHECK(f.tool("get_entity", {{"entity", "Caisse/Enfant"}})["isError"] == false);
    CHECK(f.tool("set_parent", {{"entity", "Caisse"}, {"parent", "Caisse/Enfant"}})["isError"] == true);  // no cycles

    CHECK(f.tool("undo", {{"steps", 2}})["isError"] == false);  // the child, then the scale
    CHECK(f.scene().findByName("Enfant").isNull());
    CHECK(f.tool("delete_entities", {{"entities", {id}}})["isError"] == false);
    CHECK(f.scene().entityCount() == entities);
    f.tool("undo");
    CHECK_FALSE(f.scene().findByUuid(Uuid::fromString(id)).isNull());
}

TEST_CASE("tools: files stay inside the project, scripts are checked, the console is readable") {
    Fixture f;
    const Json w = f.tool("write_file", {{"path", "assets/scripts/ia.lua"}, {"content", "function onUpdate(self, dt)\n  self.x = 1\nend\n"}});
    CHECK(w["isError"] == false);
    CHECK(fs::exists(f.root / "game" / "assets" / "scripts" / "ia.lua"));
    CHECK(Fixture::text(f.tool("read_file", {{"path", "assets://scripts/ia.lua"}})).find("onUpdate") != std::string::npos);
    CHECK(Fixture::text(f.tool("list_files", {{"pattern", "ia.lua"}})).find("assets/scripts/ia.lua") != std::string::npos);
    CHECK(f.tool("read_file", {{"path", "../../etc/passwd"}})["isError"] == true);
    CHECK(f.tool("write_file", {{"path", "/tmp/x.lua"}, {"content", "x"}})["isError"] == true);  // absolute paths refused
    CHECK(f.tool("write_file", {{"path", "assets/../../evil.lua"}, {"content", "x"}})["isError"] == true);
    CHECK(f.tool("write_file", {{"path", "assets/image.png"}, {"content", "x"}})["isError"] == true);

    CHECK(Fixture::text(f.tool("check_script", {{"path", "assets/scripts/ia.lua"}})).rfind("OK", 0) == 0);
    const Json syntax = f.tool("check_script", {{"code", "function broken(\n  return 1\nend"}});
    CHECK(syntax["isError"] == true);
    CHECK(Fixture::text(syntax).find("line") != std::string::npos);
    CHECK(Fixture::text(f.tool("check_script", {{"code", "function onUpdate(self)\n  slef.x = 1\nend"}})).find("slef") != std::string::npos);

    // Writing a file is undoable like a scene edit.
    f.tool("write_file", {{"path", "assets/scripts/ia.lua"}, {"content", "-- v2\n"}});
    f.tool("undo");
    std::ifstream in(f.root / "game" / "assets" / "scripts" / "ia.lua");
    std::string first;
    std::getline(in, first);
    CHECK(first == "function onUpdate(self, dt)");

    AGR_LOG_WARN("Test", "marqueur pour l'IA");
    const std::string log = Fixture::text(f.tool("console_log", {{"min_level", "warning"}, {"contains", "marqueur"}}));
    CHECK(log.find("marqueur pour l'IA") != std::string::npos);
    CHECK(log.find("cursor: ") != std::string::npos);

    const std::string api = Fixture::text(f.tool("lua_api", {{"search", "agr.procgen"}}));
    CHECK(api.find("poisson") != std::string::npos);
}

TEST_CASE("tools: procedural generation and control rig in one call each") {
    Fixture f;
    const Json t = f.tool("generate_terrain", {{"preset", "island"}, {"seed", 5}, {"erosion", false}});
    REQUIRE(t["isError"] == false);
    const ecs::Entity te = f.scene().findByUuid(Uuid::fromString(t["structuredContent"]["id"].get<std::string>()));
    REQUIRE(f.scene().registry().tryGet<TerrainComponent>(te));
    CHECK(t["structuredContent"]["maxHeight"].get<float>() > 0.5f);
    CHECK(f.ctx->undoStack().undoLabel() == "IA : Générer un terrain");
    const Json sc = f.tool("scatter", {{"terrain", t["structuredContent"]["id"]}, {"asset", "sphere"}, {"min_distance", 6}});
    CHECK(sc["isError"] == false);
    CHECK(sc["structuredContent"]["placed"].get<int>() > 3);

    const Json d = f.tool("build_dungeon", {{"seed", 3}, {"width", 24}, {"height", 24}});
    REQUIRE(d["isError"] == false);
    CHECK(d["structuredContent"]["rooms"].get<int>() >= 2);
    CHECK_FALSE(f.scene().findByName("Départ").isNull());

    // A small Mixamo-named skeleton.
    const Json hero = f.tool("create_entity", {{"name", "Hero"}});
    const std::string hid = hero["structuredContent"]["id"];
    Scene& s = f.scene();
    const ecs::Entity root = s.findByUuid(Uuid::fromString(hid));
    const auto hips = s.createEntity("mixamorig:Hips", root);
    s.registry().get<TransformComponent>(hips).position = {0, 1, 0};
    for (int side = 0; side < 2; ++side) {
        const auto th = s.createEntity(side ? "mixamorig:RightUpLeg" : "mixamorig:LeftUpLeg", hips);
        s.registry().get<TransformComponent>(th).position = {side ? -0.1f : 0.1f, 0, 0};
        const auto kn = s.createEntity(side ? "mixamorig:RightLeg" : "mixamorig:LeftLeg", th);
        s.registry().get<TransformComponent>(kn).position = {0, -0.45f, 0.03f};
        const auto an = s.createEntity(side ? "mixamorig:RightFoot" : "mixamorig:LeftFoot", kn);
        s.registry().get<TransformComponent>(an).position = {0, -0.45f, -0.03f};
    }
    s.updateTransforms();
    f.ctx->commit("skeleton");
    const Json rig = f.tool("setup_control_rig", {{"entity", "Hero"}, {"preset", "run"}});
    CHECK(rig["isError"] == false);
    CHECK(Fixture::text(rig).find("mixamorig:LeftLeg") != std::string::npos);
    const auto& cr = s.registry().get<ControlRig3DComponent>(root);
    CHECK(cr.contactSpeed == doctest::Approx(1.2f));
    CHECK(f.tool("setup_control_rig", {{"entity", "Hero"}, {"preset", "fly"}})["isError"] == true);
}

TEST_CASE("tools: send_input holds keys in the running game, then releases them") {
    Fixture f;
    CHECK(f.tool("send_input", {{"keys", {"Right"}}})["isError"] == true);  // not playing
    CHECK(f.tool("click_ui", {{"entity", "Main Camera"}})["isError"] == true);  // not playing
    f.ctx->play();
    REQUIRE(f.ctx->playState() == PlayState::Playing);
    CHECK(f.text(f.tool("send_input", {{"keys", {"Fusée"}}})).find("Unknown key") != std::string::npos);
    {  // a click reaches the game as a UIClickEvent; hidden elements cannot be clicked
        int clicks = 0;
        const auto sub = f.engine->events().subscribe<UIClickEvent>([&](const UIClickEvent&) { ++clicks; });
        CHECK(f.tool("click_ui", {{"entity", "Main Camera"}})["isError"] == false);
        CHECK(clicks == 1);
        ecs::Entity cam = f.scene().findByName("Main Camera");
        f.scene().registry().get<StateComponent>(cam).active = false;
        f.scene().updateTransforms();
        CHECK(f.text(f.tool("click_ui", {{"entity", "Main Camera"}})).find("hidden") != std::string::npos);
        CHECK(clicks == 1);
        f.engine->events().unsubscribe(sub);
        f.scene().registry().get<StateComponent>(cam).active = true;
        f.scene().updateTransforms();
    }

    Json answer;
    bool answered = false;
    f.server.handle(req("tools/call", {{"name", "send_input"}, {"arguments", {{"keys", {"Right", "space"}}, {"seconds", 0.1}}}}).dump(), nullptr,
                    [&](mcp::Response r) {
                        answered = true;
                        answer = Json::parse(*r.body);
                    });
    CHECK_FALSE(answered);  // answers once the keys are released
    Input& in = f.engine->input();
    CHECK(in.keyDown(Key::Right));
    CHECK(in.keyDown(Key::Space));
    f.frame(0.05);
    CHECK(in.keyDown(Key::Right));
    CHECK_FALSE(answered);
    f.frame(0.06);
    CHECK_FALSE(in.keyDown(Key::Right));
    CHECK_FALSE(in.keyDown(Key::Space));
    REQUIRE(answered);
    CHECK(answer["result"]["isError"] == false);
    CHECK(f.text(answer["result"]).find("Right+Space") != std::string::npos);
    CHECK(f.steps.empty());

    // Stopping the game while a key is held releases it and says so.
    answered = false;
    f.server.handle(req("tools/call", {{"name", "send_input"}, {"arguments", {{"keys", {"Left"}}, {"seconds", 5}}}}).dump(), nullptr, [&](mcp::Response r) {
        answered = true;
        answer = Json::parse(*r.body);
    });
    f.ctx->stop();
    f.frame(0.016);
    REQUIRE(answered);
    CHECK(answer["result"]["isError"] == true);
    CHECK_FALSE(in.keyDown(Key::Left));
}

TEST_CASE("tools: game mechanics (character, destructible, damage, progression, script state, pointer)") {
    Fixture f(ProjectMode::Mode3D, true);
    f.tool("create_entity", {{"name", "Hero"}});
    const Json ch = f.tool("setup_character", {{"entity", "Hero"}, {"combo", "slash 12, thrust 18"}, {"team", 1}, {"maxHealth", 150},
                                               {"abilities", {{"enableWallRun", false}}}});
    REQUIRE_MESSAGE(ch["isError"] == false, Fixture::text(ch));
    CHECK(f.ctx->undoStack().undoLabel() == "IA : Personnage");
    Scene& s = f.scene();
    const ecs::Entity hero = s.findByName("Hero");
    CHECK(s.registry().has<CharacterController3DComponent>(hero));
    CHECK_FALSE(s.registry().get<Traversal3DComponent>(hero).enableWallRun);
    CHECK(s.registry().get<Combat3DComponent>(hero).combo == "slash 12, thrust 18");
    CHECK(s.registry().get<Health3DComponent>(hero).maxHealth == doctest::Approx(150));
    CHECK(Fixture::text(ch).find("no ragdoll") != std::string::npos);  // no skeleton
    {  // With a skeleton: the ragdoll is checked, but its parts are not left in the saved scene.
        const ecs::Entity knight = s.createEntity("Knight");
        const auto hips = s.createEntity("mixamorig:Hips", knight);
        s.registry().get<TransformComponent>(hips).position = {0, 1, 0};
        const auto spine = s.createEntity("mixamorig:Spine", hips);
        s.registry().get<TransformComponent>(spine).position = {0, 0.25f, 0};
        for (int side = 0; side < 2; ++side) {
            const auto th = s.createEntity(side ? "mixamorig:RightUpLeg" : "mixamorig:LeftUpLeg", hips);
            s.registry().get<TransformComponent>(th).position = {side ? -0.1f : 0.1f, 0, 0};
            const auto kn = s.createEntity(side ? "mixamorig:RightLeg" : "mixamorig:LeftLeg", th);
            s.registry().get<TransformComponent>(kn).position = {0, -0.45f, 0.03f};
            const auto an = s.createEntity(side ? "mixamorig:RightFoot" : "mixamorig:LeftFoot", kn);
            s.registry().get<TransformComponent>(an).position = {0, -0.45f, -0.03f};
        }
        s.updateTransforms();
        f.ctx->commit("skeleton");
        usize before = 0;
        s.registry().view<NameComponent>().each([&](ecs::Entity, NameComponent&) { ++before; });
        const Json k = f.tool("setup_character", {{"entity", "Knight"}, {"player", false}});
        REQUIRE_MESSAGE(k["isError"] == false, Fixture::text(k));
        CHECK(Fixture::text(k).find("Ragdoll3D") != std::string::npos);
        CHECK(s.registry().has<Ragdoll3DComponent>(knight));
        CHECK_FALSE(s.registry().get<Traversal3DComponent>(knight).autoInput);
        usize after = 0;
        s.registry().view<NameComponent>().each([&](ecs::Entity, NameComponent&) { ++after; });
        CHECK(after == before);
    }
    // A bad ability name changes nothing.
    f.tool("create_entity", {{"name", "Ghost"}});
    CHECK(f.tool("setup_character", {{"entity", "Ghost"}, {"abilities", {{"flying", true}}}})["isError"] == true);
    CHECK_FALSE(s.registry().has<Traversal3DComponent>(s.findByName("Ghost")));

    f.tool("create_entity", {{"name", "Crate"}, {"kind", "Cube"}});
    const Json dc = f.tool("make_destructible", {{"entity", "Crate"}, {"pieces", 20}, {"maxHealth", 40}});
    REQUIRE(dc["isError"] == false);
    CHECK(s.registry().get<Destructible3DComponent>(s.findByName("Crate")).pieces == 20);
    CHECK(s.registry().has<RigidBodyComponent>(s.findByName("Crate")));

    // Progression: works in edit mode too (the data a game starts with).
    REQUIRE(f.tool("write_file", {{"path", "assets/data/items.json"},
                                   {"content", R"({"format": "agr.items", "version": 1, "items": [{"id": "gem", "name": "Gem", "maxStack": 9}]})"}})["isError"] == false);
    Json g = f.tool("gameplay", {{"action", "load"}, {"kind", "items"}, {"path", "assets://data/items.json"}});
    REQUIRE_MESSAGE(g["isError"] == false, Fixture::text(g));
    g = f.tool("gameplay", {{"action", "give"}, {"item", "gem"}, {"count", 3}});
    CHECK(g["structuredContent"]["inventory"][0]["count"] == 3);
    CHECK(f.tool("gameplay", {{"action", "give"}, {"item", "nope"}})["isError"] == true);
    g = f.tool("gameplay", {{"action", "apply"}, {"effects", "gold = 7; gold += 3"}});
    CHECK(g["structuredContent"]["variables"]["gold"] == 10);
    CHECK(f.tool("gameplay", {{"action", "choose"}})["isError"] == true);  // no dialogue

    // Playing: damage, script state, pointer.
    CHECK(f.tool("damage", {{"entity", "Hero"}, {"amount", 10}})["isError"] == true);  // not playing
    REQUIRE(f.tool("write_file", {{"path", "assets/scripts/probe.lua"},
                                  {"content", "local P = { lives = 3 }\nfunction P:onUpdate(dt) self.ticks = (self.ticks or 0) + 1 end\nreturn P\n"}})["isError"] == false);
    f.tool("add_component", {{"entity", "Crate"}, {"component", "Script"}, {"fields", {{"script", "assets://scripts/probe.lua"}}}});
    f.ctx->play();
    REQUIRE(f.ctx->playState() == PlayState::Playing);
    auto* sp = f.engine->service<ScriptPlugin>();
    REQUIRE(sp);
    FrameTime ft;
    ft.deltaSeconds = 1.0 / 60.0;
    for (int i = 0; i < 3; ++i) sp->scripts()->update(f.scene(), ft);
    const Json dmg = f.tool("damage", {{"entity", "Hero"}, {"amount", 30}});
    REQUIRE_MESSAGE(dmg["isError"] == false, Fixture::text(dmg));
    CHECK(dmg["structuredContent"]["amount"] == 30);
    CHECK(dmg["structuredContent"]["health"] == 120);
    const Json st = f.tool("script_state", {{"entity", "Crate"}, {"set", {{"lives", 1}, {"mode", "boss"}}}});
    REQUIRE_MESSAGE(st["isError"] == false, Fixture::text(st));
    CHECK(st["structuredContent"]["lives"] == 1);
    CHECK(st["structuredContent"]["mode"] == "boss");

    Json answer;
    bool answered = false;
    f.server.handle(req("tools/call", {{"name", "pointer"}, {"arguments", {{"x", 0.25}, {"y", 0.5}, {"action", "drag"}, {"toX", 0.75}, {"seconds", 0.2}}}}).dump(),
                    nullptr, [&](mcp::Response r) { answered = true; answer = Json::parse(*r.body); });
    Input& in = f.engine->input();
    f.frame(0.016);
    CHECK(in.mouseDown(MouseButton::Left));
    const float x0 = in.mousePosition().x;
    f.frame(0.1);
    CHECK(in.mousePosition().x > x0);
    CHECK_FALSE(answered);
    f.frame(0.15);
    REQUIRE(answered);
    CHECK_FALSE(in.mouseDown(MouseButton::Left));
    CHECK(Fixture::text(answer["result"]).find("Dragged") != std::string::npos);
    CHECK(f.tool("pointer", {{"x", 2}, {"y", 0}})["isError"] == true);
    f.ctx->stop();
}

TEST_CASE("tools: scenes are created, saved and reopened; tools answer without a project") {
    Fixture f;
    CHECK(f.tool("new_scene", {{"template", "empty3d"}})["isError"] == false);
    f.tool("create_entity", {{"kind", "Sphere"}, {"name", "Boule"}});
    CHECK(f.tool("save_scene")["isError"] == true);  // never saved: needs a path
    CHECK(f.tool("save_scene", {{"path", "scenes/ia"}})["isError"] == false);
    CHECK(fs::exists(f.root / "game" / "scenes" / "ia.agrscene"));
    CHECK(Fixture::text(f.tool("list_scenes")).find("scenes/ia.agrscene") != std::string::npos);
    CHECK(f.tool("open_scene", {{"path", "scenes/ia.agrscene"}, {"new_tab", false}})["isError"] == false);
    CHECK_FALSE(f.scene().findByName("Boule").isNull());

    mcp::Server bare("agr-engine", "t", "");
    McpEditorHooks none;
    none.context = [] { return static_cast<EditorContext*>(nullptr); };
    registerEditorTools(bare, none);
    auto [st, r] = call(bare, req("tools/call", {{"name", "scene_tree"}}));
    CHECK(r["result"]["isError"] == true);
    CHECK(r["result"]["content"][0]["text"].get<std::string>().find("open_project") != std::string::npos);
    auto [st2, l] = call(bare, req("tools/list"));
    CHECK(l["result"]["tools"].size() >= 30);
    for (const auto& t : l["result"]["tools"]) {
        CHECK(t["inputSchema"]["type"] == "object");
        CHECK_FALSE(t["description"].get<std::string>().empty());
    }
}

}
