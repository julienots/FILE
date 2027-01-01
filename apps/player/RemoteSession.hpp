#pragma once
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <nlohmann/json.hpp>
#include "agr/core/Profiler.hpp"
#include "agr/net/Sockets.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include "agr/script/ScriptEngine.hpp"

namespace agr {

// One opt-in inspector, loopback only. ADB forwards the phone's port over USB.
// The command vocabulary deliberately excludes evaluation and filesystem access.
class RemoteSession {
    using Json = nlohmann::json;
    using Clock = std::chrono::steady_clock;
    std::unique_ptr<net::TcpServer> listener;
    std::unique_ptr<net::TcpConnection> peer;
    ScriptEngine* lua = nullptr;
    std::string ticket, pending;
    bool authenticated = false, measuring = false, wasEnabled = false;
    Clock::time_point lastMessage{}, nextSample{};
    std::optional<ScriptDebugAction> resume;

    void send(const Json& message) {
        if (peer && !peer->send(message.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n")) peer->close();
    }

    void reset() {
        if (authenticated) {
            lua->clearBreakpoints();
            lua->setBreakHandler({});
            Profiler::instance().setEnabled(wasEnabled);
        }
        peer.reset();
        authenticated = measuring = false;
        pending.clear();
    }

    ScriptDebugAction stopped(const ScriptBreak& b) {
        Json frames = Json::array();
        for (const auto& frame : b.stack) {
            Json vars = Json::array();
            for (const auto& v : frame.variables) {
                vars.push_back(v.name.substr(0, 100) + " = " + v.value.substr(0, 160));
                if (vars.size() == 32) break;
            }
            frames.push_back({{"name", frame.function}, {"uri", frame.source}, {"line", frame.line}, {"locals", vars}});
            if (frames.size() == 16) break;
        }
        send({{"type", "break"}, {"uri", b.source}, {"line", b.line}, {"stack", frames}});
        resume.reset();
        while (pump(true) && !resume) std::this_thread::sleep_for(std::chrono::milliseconds(8));
        if (resume) send({{"type", "running"}});
        return resume.value_or(ScriptDebugAction::Continue);
    }

    bool command(const Json& j, bool paused) {
        if (!j.is_object() || !j.contains("op") || !j["op"].is_string()) return false;
        const auto& op = j["op"];
        if (!authenticated) {
            if (op != "hello" || !j.contains("ticket") || j["ticket"] != ticket) return false;
            authenticated = true;
            wasEnabled = Profiler::instance().enabled();
            lua->setBreakHandler([this](const ScriptBreak& b) { return stopped(b); });
            send({{"type", "ready"}});
        } else if (op == "profile" && j.contains("on") && j["on"].is_boolean()) {
            measuring = j["on"].get<bool>();
            Profiler::instance().setEnabled(measuring || wasEnabled);
        } else if (paused && op == "continue") resume = ScriptDebugAction::Continue;
        else if (paused && op == "step") resume = ScriptDebugAction::StepOver;
        else if (paused && op == "into") resume = ScriptDebugAction::StepInto;
        else if (!paused && op == "pause") lua->requestPause();
        else if (op == "clear") lua->clearBreakpoints();
        else if (op == "breakpoint" && j.contains("uri") && j["uri"].is_string() &&
                 j.contains("line") && j["line"].is_number_integer() && j["line"] > 0 && j["line"] <= 1000000) {
            const auto uri = j["uri"].get<std::string>();
            if (!uri.starts_with("assets://") || uri.size() > 512) return false;
            lua->setBreakpoint(uri, j["line"].get<int>());
            send({{"type", "set"}, {"uri", uri}, {"line", j["line"]}});
        }
        lastMessage = Clock::now();
        return true;
    }

    bool pump(bool paused) {
        peer->poll();
        if (peer->closed() || Clock::now() - lastMessage > std::chrono::seconds(6)) return false;
        pending += peer->receive();
        if (pending.size() > 16384) return false;
        for (auto end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            auto j = Json::parse(pending.begin(), pending.begin() + end, nullptr, false);
            pending.erase(0, end + 1);
            if (!command(j, paused)) { peer->close(); return false; }
        }
        return true;
    }
public:
    bool start(ScriptEngine* scripts, const std::string& code) {
        if (!scripts || code.size() < 16 || code.size() > 96) return false;
        auto socket = net::TcpServer::listen(47683, true);
        if (!socket) return false;
        listener = std::move(socket.value());
        ticket = code;
        lua = scripts;
        return true;
    }
    void update() {
        if (!listener) return;
        if (!peer) {
            peer = listener->accept();
            lastMessage = Clock::now();
            if (!peer) return;
        }
        if (!pump(false)) { reset(); return; }
        if (!measuring || Clock::now() < nextSample) return;
        nextSample = Clock::now() + std::chrono::milliseconds(250);
        auto& prof = Profiler::instance();
        Json rows = Json::array();
        for (const auto& row : prof.snapshot()) {
            rows.push_back({row.path.substr(0, 200), row.lastMs, row.avgMs, row.maxMs, row.calls});
            if (rows.size() == 256) break;
        }
        send({{"type", "profile"}, {"ms", prof.lastFrameMs()}, {"rows", rows}});
    }
    void stop() {
        reset();
        listener.reset();
    }
};

} // namespace agr
