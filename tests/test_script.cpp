#include <fstream>
#include <thread>
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>

#include "agr/core/Log.hpp"
#include "agr/audio/Wav.hpp"
#include "agr/core/Uuid.hpp"
#include "agr/runtime/PlatformLayer.hpp"
#include "agr/runtime/SaveStore.hpp"
#include "agr/physics2d/Physics2DWorld.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/script/ScriptComponent.hpp"
#include "agr/navigation/NavigationSystem.hpp"
#include "agr/runtime/InputActions.hpp"
#include "agr/runtime/Localization.hpp"
#include "agr/scene/Prefab.hpp"
#include "agr/scene/SceneSerializer.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/script/TypeCheck.hpp"
#include "agr/net/NetSession.hpp"
#include "agr/net/Replication.hpp"
#include <nlohmann/json.hpp>

using namespace agr;
namespace fs = std::filesystem;

namespace {

struct ScriptFixture {
    fs::path root = fs::temp_directory_path() / ("agr_script_" + Uuid::generate().toString());
    VirtualFileSystem vfs;
    Scene scene;
    Input input;
    ScriptEngine scripts{vfs};
    FrameTime time;

    ScriptFixture() {
        fs::create_directories(root);
        vfs.mount("assets", std::make_unique<NativeFileProvider>(root.string(), false));
        registerRenderComponents();
        registerPhysics2DComponents();
        registerScriptComponent();
        scripts.setInput(&input);
        time.deltaSeconds = 0.1;
        time.fixedDeltaSeconds = 1.0 / 60.0;
    }
    ~ScriptFixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void write(const std::string& uri, const std::string& code) { REQUIRE(vfs.writeText(uri, code)); }
    /// Rewrites a file and moves its date forward (hot reload detection).
    void rewrite(const std::string& relative, const std::string& code) {
        write("assets://" + relative, code);
        const fs::path p = root / relative;
        fs::last_write_time(p, fs::last_write_time(p) + std::chrono::seconds(5));
    }
    ecs::Entity scripted(const char* name, const std::string& uri, const std::string& properties = "") {
        const auto e = scene.createEntity(name);
        auto& s = scene.registry().emplace<ScriptComponent>(e);
        s.script = uri;
        s.properties = properties;
        return e;
    }
    void update(int frames = 1) {
        for (int i = 0; i < frames; ++i) {
            scripts.update(scene, time);
            scene.flushDestroyed();
            scene.updateTransforms();
        }
    }
};

}  // namespace

TEST_SUITE("script") {

TEST_CASE("lifecycle, properties overridden from the component, entity transform") {
    ScriptFixture f;
    f.write("assets://s/mover.lua", R"lua(
local Mover = { properties = { speed = 2, label = "a", active = true } }
function Mover:onStart() self.starts = (self.starts or 0) + 1 end
function Mover:onUpdate(dt) if self.active then self.entity:translate(self.speed * dt, 0) end end
function Mover:onDestroy() agr.find("Witness"):setName("destroyed " .. self.label) end
return Mover
)lua");
    f.scene.createEntity("Witness");
    const auto e = f.scripted("Mover", "assets://s/mover.lua", R"({"speed": 4, "label": "b"})");
    f.update(10);
    CHECK(f.scene.registry().get<TransformComponent>(e).position.x == doctest::Approx(4.0f));
    CHECK(f.scripts.field(e, "starts").value() == "1");
    CHECK(f.scripts.field(e, "label").value() == "b");
    CHECK(f.scripts.stats().instances == 1);
    f.scene.registry().remove<ScriptComponent>(e);
    f.update();
    CHECK_FALSE(f.scene.findByName("destroyed b").isNull());
    CHECK(f.scripts.stats().instances == 0);
}

TEST_CASE("describe lists properties and callbacks; compile errors carry the line") {
    ScriptFixture f;
    f.write("assets://s/p.lua", "local P = { properties = { speed = 3.5, jump = true, tag = 'hero', ignored = {} } }\n"
                                "function P:onUpdate(dt) end\nfunction P:onStart() end\nreturn P\n");
    const ScriptInfo info = f.scripts.describe("assets://s/p.lua");
    REQUIRE(info.valid);
    REQUIRE(info.properties.size() == 3);
    CHECK(info.properties[0].name == "jump");
    CHECK(info.properties[1].name == "speed");
    CHECK(info.properties[1].number == doctest::Approx(3.5));
    CHECK(info.properties[2].string == "hero");
    CHECK(info.callbacks == std::vector<std::string>{"onStart", "onUpdate"});

    f.write("assets://s/bad.lua", "local B = {}\nfunction B:onUpdate(dt)\n  local x = = 1\nend\nreturn B\n");
    const ScriptInfo bad = f.scripts.describe("assets://s/bad.lua");
    CHECK_FALSE(bad.valid);
    CHECK(bad.error.find("assets://s/bad.lua:3:") != std::string::npos);
    f.write("assets://s/notable.lua", "return 42\n");
    CHECK_FALSE(f.scripts.describe("assets://s/notable.lua").valid);
    CHECK_FALSE(f.scripts.describe("assets://s/missing.lua").valid);
}

TEST_CASE("runtime errors pause the instance, report once, and do not stop others") {
    ScriptFixture f;
    f.write("assets://s/boom.lua", "local B = {}\nfunction B:onUpdate(dt)\n  local t = nil\n  t.x = 1\nend\nreturn B\n");
    f.write("assets://s/ok.lua", "local O = {}\nfunction O:onUpdate(dt) self.entity:translate(1, 0) end\nreturn O\n");
    f.scripted("Boom", "assets://s/boom.lua");
    const auto ok = f.scripted("Ok", "assets://s/ok.lua");
    f.update(5);
    CHECK(f.scripts.stats().errors == 1);
    CHECK(f.scripts.stats().faulted == 1);
    CHECK(f.scene.registry().get<TransformComponent>(ok).position.x == doctest::Approx(5.0f));
    // Fixing the file resumes it (hot reload).
    f.rewrite("s/boom.lua", "local B = {}\nfunction B:onUpdate(dt) self.fixed = true end\nreturn B\n");
    CHECK(f.scripts.reloadChanged() == 1);
    f.update();
    CHECK(f.scripts.stats().faulted == 0);
    CHECK(f.scripts.field(f.scene.findByName("Boom"), "fixed").value() == "true");
}

TEST_CASE("sandbox: no file, OS, debug or bytecode access; require through the VFS") {
    ScriptFixture f;
    CHECK(f.scripts.run("assert(io == nil and os == nil and debug == nil and package == nil)"));
    CHECK(f.scripts.run("assert(load == nil and loadfile == nil and dofile == nil and string.dump == nil)"));
    f.write("assets://s/util.lua", "local U = {}\nfunction U.twice(x) return x * 2 end\nU.loads = (U.loads or 0) + 1\nreturn U\n");
    CHECK(f.scripts.run("local u = require('assets://s/util.lua'); local v = require('assets://s/util.lua')\n"
                        "assert(u.twice(21) == 42 and u == v)"));
    const Status missing = f.scripts.run("require('assets://s/none.lua')");
    CHECK_FALSE(missing);
    CHECK(missing.error().message.find("none.lua") != std::string::npos);
}

TEST_CASE("debugger: breakpoints, call stack, variables, evaluation, stepping") {
    ScriptFixture f;
    f.write("assets://s/dbg.lua",
            "local Dbg = { properties = { speed = 3 } }\n"      // 1
            "local function helper(a)\n"                         // 2
            "  local b = a * 2\n"                                // 3
            "  return b\n"                                       // 4
            "end\n"                                              // 5
            "function Dbg:onUpdate(dt)\n"                        // 6
            "  local n = helper(self.speed)\n"                   // 7
            "  self.total = (self.total or 0) + n\n"             // 8
            "  self.done = true\n"                               // 9
            "end\n"                                              // 10
            "return Dbg\n");
    const auto e = f.scripted("Dbg", "assets://s/dbg.lua");
    std::vector<ScriptBreak> breaks;
    std::vector<std::string> evals;
    std::vector<ScriptDebugAction> answers;
    f.scripts.setBreakHandler([&](const ScriptBreak& b) {
        breaks.push_back(b);
        CHECK(f.scripts.inBreak());
        if (breaks.size() == 1) {
            evals.push_back(f.scripts.evaluate("self.speed * 10").value());
            evals.push_back(f.scripts.evaluate("math.max(dt, 5)").value());
            CHECK_FALSE(f.scripts.evaluate("1 +"));
        }
        const usize i = breaks.size() - 1;
        return i < answers.size() ? answers[i] : ScriptDebugAction::Continue;
    });

    // No breakpoint: runs normally even with a handler.
    f.update();
    CHECK(breaks.empty());
    CHECK(f.scripts.field(e, "total").value() == "6");

    // Breakpoint on line 7: stack, locals and upvalues of onUpdate.
    f.scripts.setBreakpoint("assets://s/dbg.lua", 7);
    CHECK(f.scripts.hasBreakpoint("assets://s/dbg.lua", 7));
    CHECK(f.scripts.breakpoints().size() == 1);
    answers = {ScriptDebugAction::StepInto, ScriptDebugAction::StepOver, ScriptDebugAction::StepOut, ScriptDebugAction::StepOver};
    f.update();
    REQUIRE(breaks.size() == 5);
    CHECK(breaks[0].reason == ScriptBreak::Reason::Breakpoint);
    CHECK(breaks[0].source == "assets://s/dbg.lua");
    CHECK(breaks[0].line == 7);
    REQUIRE_FALSE(breaks[0].stack.empty());
    CHECK(breaks[0].stack[0].function == "onUpdate");
    auto var = [](const ScriptStackFrame& fr, const std::string& name) {
        for (const auto& v : fr.variables)
            if (v.name == name) return v.value;
        return std::string("<missing>");
    };
    CHECK(var(breaks[0].stack[0], "dt") == "0.1");
    CHECK(var(breaks[0].stack[0], "self").find("speed = 3") != std::string::npos);
    CHECK(var(breaks[0].stack[0], "helper") == "function");  // upvalue
    CHECK(evals == std::vector<std::string>{"30", "5"});
    // Step into: first line of helper, called from onUpdate.
    CHECK(breaks[1].reason == ScriptBreak::Reason::Step);
    CHECK(breaks[1].line == 3);
    REQUIRE(breaks[1].stack.size() >= 2);
    CHECK(breaks[1].stack[0].function == "helper");
    CHECK(var(breaks[1].stack[0], "a") == "3");
    CHECK(breaks[1].stack[1].function == "onUpdate");
    CHECK(breaks[1].stack[1].line == 7);
    // Step over: next line of helper, b is set.
    CHECK(breaks[2].line == 4);
    CHECK(var(breaks[2].stack[0], "b") == "6");
    // Step out: back in onUpdate (line 7 finishes the assignment, or line 8).
    CHECK(breaks[3].stack[0].function == "onUpdate");
    CHECK((breaks[3].line == 7 || breaks[3].line == 8));
    CHECK(breaks[4].stack[0].function == "onUpdate");
    CHECK(breaks[4].line > breaks[3].line);
    CHECK(f.scripts.field(e, "total").value() == "12");  // the script finished normally
    CHECK_FALSE(f.scripts.inBreak());
    CHECK_FALSE(f.scripts.evaluate("1"));  // only while stopped

    // Stop: raises an error, the instance is paused.
    breaks.clear();
    answers = {ScriptDebugAction::Stop};
    f.scripts.setBreakOnError(false);
    f.update();
    CHECK(breaks.size() == 1);
    CHECK(f.scripts.stats().faulted == 1);

    // Removing the breakpoint: no more breaks.
    f.scripts.setBreakpoint("assets://s/dbg.lua", 7, false);
    CHECK(f.scripts.breakpoints().empty());
}

TEST_CASE("debugger: conditional breakpoints, hit counts, logpoints") {
    struct Capture final : LogSink {
        std::vector<std::string> lines;
        void write(const LogMessage& m) override { lines.emplace_back(m.text); }
    };
    auto sink = std::make_shared<Capture>();
    Log::addSink(sink);
    Log::setLevel(LogLevel::Info);  // logpoints write at the info level
    ScriptFixture f;
    f.write("assets://s/cond.lua",
            "local C = {}\n"                                  // 1
            "function C:onUpdate(dt)\n"                       // 2
            "  self.n = (self.n or 0) + 1\n"                  // 3
            "  local hp = 100 - self.n * 10\n"                // 4
            "  self.hp = hp\n"                                // 5
            "end\n"                                           // 6
            "return C\n");
    f.scripted("C", "assets://s/cond.lua");
    std::vector<int> stoppedAtN;
    std::vector<std::string> messages;
    f.scripts.setBreakHandler([&](const ScriptBreak& b) {
        stoppedAtN.push_back(std::stoi(f.scripts.evaluate("self.n").value()));
        messages.push_back(b.message);
        return ScriptDebugAction::Continue;
    });
    // Condition: stops only when hp drops below 50 (n >= 6).
    f.scripts.setBreakpoint("assets://s/cond.lua", 5);
    f.scripts.setBreakpointOptions("assets://s/cond.lua", 5, "hp < 50");
    for (int i = 0; i < 7; ++i) f.update();
    CHECK(stoppedAtN == std::vector<int>{6, 7});
    CHECK(f.scripts.breakpointHits("assets://s/cond.lua", 5) == 7);
    // Hit count: from the 3rd time on.
    stoppedAtN.clear();
    f.scripts.setBreakpointOptions("assets://s/cond.lua", 5, "", 3);
    for (int i = 0; i < 4; ++i) f.update();
    CHECK(stoppedAtN == std::vector<int>{10, 11});
    // A broken condition stops and says why.
    stoppedAtN.clear();
    f.scripts.setBreakpointOptions("assets://s/cond.lua", 5, "hp <");
    f.update();
    REQUIRE(stoppedAtN.size() == 1);
    CHECK(messages.back().find("condition error") != std::string::npos);
    // Logpoint: writes the values, never stops.
    stoppedAtN.clear();
    f.scripts.setBreakpointOptions("assets://s/cond.lua", 5, "", 0, "n = {self.n}, hp = {hp}, {'text'}");
    f.update();
    f.update();
    CHECK(stoppedAtN.empty());
    CHECK(f.scripts.stats().logpoints == 2);
    bool logged = false;
    for (const auto& l : sink->lines) logged |= l.find("assets://s/cond.lua:5: n = 14, hp = -40, text") != std::string::npos;
    CHECK(logged);
    Log::setLevel(LogLevel::Warning);
    // Clearing removes the options too.
    f.scripts.clearBreakpoints();
    CHECK(f.scripts.breakpointHits("assets://s/cond.lua", 5) == 0);
    Log::removeSink(sink);
}

TEST_CASE("entity:netInput runs onNetInput (single player: directly)") {
    ScriptFixture f;
    f.write("assets://s/hero.lua",
            "local H = {}\n"
            "function H:onNetInput(input, dt) self.entity:translate(input.x * 5 * dt, 0, 0) end\n"
            "function H:onUpdate(dt) assert(self.entity:netInput({ x = 1 }, 0.1)) end\n"
            "return H\n");
    const auto e = f.scripted("Hero", "assets://s/hero.lua");
    f.update();
    f.update();
    CHECK(f.scene.registry().get<TransformComponent>(e).position.x == doctest::Approx(1.0f));
    CHECK(f.scripts.stats().errors == 0);
}

TEST_CASE("agr.tcp, agr.udp, agr.wsserver from Lua (loopback)") {
    ScriptFixture f;
    const Status st = f.scripts.run(R"(
local server, port = agr.tcp.listen(0, true)
assert(server and port > 0, "listen")
local c = assert(agr.tcp.connect("127.0.0.1", port))
local peer, got = nil, ""
for i = 1, 200000 do
    peer = peer or agr.tcp.accept(server)
    if peer and agr.tcp.state(c) == "open" then break end
end
assert(peer, "accepted")
agr.tcp.send(c, "abc")
for i = 1, 200000 do
    got = got .. agr.tcp.receive(peer)
    if #got >= 3 then break end
end
assert(got == "abc", got)
agr.tcp.close(c)
local state
for i = 1, 200000 do
    agr.tcp.receive(peer)
    state = agr.tcp.state(peer)
    if state == "closed" then break end
end
assert(state == "closed", state)
-- UDP
local a, pa = agr.udp.open()
local b, pb = agr.udp.open()
assert(agr.udp.send(a, "127.0.0.1", pb, "ping"))
local list = {}
for i = 1, 200000 do
    list = agr.udp.receive(b)
    if #list > 0 then break end
end
assert(#list == 1 and list[1].data == "ping" and list[1].port == pa)
-- WebSocket server: listens, and refuses a plain HTTP request
local ws, wp = agr.wsserver.listen(0, true)
assert(ws and wp > 0)
assert(#agr.wsserver.clients(ws) == 0)
agr.wsserver.close(ws)
)");
    CHECK_MESSAGE(st, (st ? "" : st.error().message));
}

TEST_CASE("agr.upnp runs in the background and reports a missing router") {
    ScriptFixture f;
    REQUIRE(f.scripts.run("assert(agr.upnp.status() == 'idle'); agr.upnp.openPort(7777)"));
    REQUIRE(f.scripts.run("assert(agr.upnp.status() == 'working')"));  // the game keeps running meanwhile
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));  // the search gives up after 2 s
    // No UPnP router in the test machine: a clear failure (a real router would give "done", ip).
    REQUIRE(f.scripts.run("local s, why = agr.upnp.status(); assert(s == 'failed' or s == 'done', s); assert(why and #why > 0)"));
}

TEST_CASE("agr.crypto: HMAC (RFC 4231 vector), random bytes, key derivation, authenticated encryption") {
    ScriptFixture f;
    const Status st = f.scripts.run(R"(
-- RFC 4231 test case 2
local mac = agr.crypto.hmac("Jefe", "what do ya want for nothing?")
local hex = mac:gsub(".", function(c) return string.format("%02x", c:byte()) end)
assert(hex == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", hex)
local r1, r2 = agr.crypto.randomBytes(32), agr.crypto.randomBytes(32)
assert(#r1 == 32 and r1 ~= r2)
local k = agr.crypto.deriveKey("mot de passe", "sel", 1000)
assert(#k == 32 and k == agr.crypto.deriveKey("mot de passe", "sel", 1000) and k ~= agr.crypto.deriveKey("autre", "sel", 1000))
local box = agr.crypto.encrypt(k, "score=12345")
assert(#box == 12 + 11 + 16 and not box:find("12345"))
assert(agr.crypto.decrypt(k, box) == "score=12345")
assert(agr.crypto.decrypt("mauvaise clé", box) == nil)
local tampered = box:sub(1, 15) .. string.char((box:byte(16) + 1) % 256) .. box:sub(17)
assert(agr.crypto.decrypt(k, tampered) == nil)
assert(agr.crypto.encrypt(k, "same") ~= agr.crypto.encrypt(k, "same"))  -- random nonce
)");
    CHECK_MESSAGE(st, (st ? "" : st.error().message));
}

TEST_CASE("debugger: pause request and break on error") {
    ScriptFixture f;
    f.write("assets://s/err.lua", "local E = {}\nfunction E:onUpdate(dt)\n  local t = nil\n  local v = 42\n  t.x = v\nend\nreturn E\n");
    f.scripted("Err", "assets://s/err.lua");
    std::vector<ScriptBreak> breaks;
    std::string evalAtError;
    f.scripts.setBreakHandler([&](const ScriptBreak& b) {
        breaks.push_back(b);
        if (b.reason == ScriptBreak::Reason::Error) evalAtError = f.scripts.evaluate("v + 1").value();
        return ScriptDebugAction::Continue;
    });
    f.scripts.requestPause();
    f.update();
    REQUIRE(breaks.size() == 2);
    CHECK(breaks[0].reason == ScriptBreak::Reason::Pause);
    CHECK(breaks[0].line == 1);  // the first line run: the script is loaded
    CHECK(breaks[0].stack[0].function == "main chunk");
    CHECK(breaks[1].reason == ScriptBreak::Reason::Error);
    CHECK(breaks[1].line == 5);
    CHECK(breaks[1].message.find("err.lua:5") != std::string::npos);
    CHECK(evalAtError == "43");
    CHECK(f.scripts.stats().errors == 1);  // still reported
    CHECK(f.scripts.stats().faulted == 1);
}

TEST_CASE("the watchdog stops infinite loops") {
    ScriptFixture f;
    f.scripts.setCallbackBudget(0.05);
    f.write("assets://s/loop.lua", "local L = {}\nfunction L:onStart() while true do end end\nreturn L\n");
    f.scripted("Loop", "assets://s/loop.lua");
    f.update();
    CHECK(f.scripts.stats().faulted == 1);
    const Status s = f.scripts.run("while true do end");
    CHECK_FALSE(s);
    CHECK(s.error().message.find("infinite loop") != std::string::npos);
}

TEST_CASE("components through reflection: get, set, add, has, remove") {
    ScriptFixture f;
    const auto e = f.scene.createEntity("Hero");
    CHECK(f.scripts.run(R"lua(
local e = agr.find("Hero")
e:add("SpriteRenderer")
assert(e:has("SpriteRenderer") and not e:has("Camera"))
e:set("SpriteRenderer", "color", {r = 1, g = 0.5, b = 0, a = 1})
e:set("SpriteRenderer", "size", {2, 3})
e:set("Transform", "rotation", {x = 0, y = 0, z = 90})
local c = e:get("SpriteRenderer", "color")
assert(math.abs(c.y - 0.5) < 1e-6)
assert(e:get("SpriteRenderer", "size").y == 3)
e:add("Camera")
assert(e:get("Camera", "projection") == "Perspective")
e:set("Camera", "projection", "Orthographic")
e:remove("Camera")
local child = agr.spawn("Child", e)
assert(e:find("Child") == child and child:parent() == e and #e:children() == 1)
assert(tostring(e) == "Entity(Hero)")
)lua", &f.scene));
    CHECK(f.scene.registry().get<SpriteRendererComponent>(e).size.y == 3.0f);
    const math::Vec3 euler = f.scene.registry().get<TransformComponent>(e).rotation.toEuler();
    CHECK(math::degrees(euler.z) == doctest::Approx(90.0f).epsilon(0.001));
    CHECK_FALSE(f.scene.registry().has<CameraComponent>(e));
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):get('Nope', 'x')", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):set('Camera', 'projection', 'Fisheye')", &f.scene));
    // Destroyed entities raise clean errors instead of crashing.
    CHECK(f.scripts.run("local c = agr.find('Child'); c:destroy()", &f.scene));
    f.scene.flushDestroyed();
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):children()[1]:name()", &f.scene));
}

TEST_CASE("hot reload keeps instance fields and swaps functions") {
    ScriptFixture f;
    f.write("assets://s/counter.lua", "local C = {}\nfunction C:onUpdate(dt) self.n = (self.n or 0) + 1 end\nreturn C\n");
    const auto e = f.scripted("Counter", "assets://s/counter.lua");
    f.update(3);
    CHECK(f.scripts.field(e, "n").value() == "3");
    f.rewrite("s/counter.lua", "local C = {}\nfunction C:onUpdate(dt) self.n = (self.n or 0) + 100 end\nreturn C\n");
    f.scripts.reloadChanged();
    f.update();
    CHECK(f.scripts.field(e, "n").value() == "103");
    // A broken edit keeps the previous code running.
    f.rewrite("s/counter.lua", "local C = {\n");
    CHECK(f.scripts.reloadChanged() == 0);
    f.update();
    CHECK(f.scripts.field(e, "n").value() == "203");
}

TEST_CASE("input, time and physics bindings; collision callbacks") {
    ScriptFixture f;
    Physics2DWorld physics;
    f.scripts.setPhysics2D(&physics);
    f.write("assets://s/player.lua", R"lua(
local P = { properties = { speed = 3 } }
function P:onUpdate(dt)
  self.axis = agr.input.axis("horizontal")
  self.jump = agr.input.keyPressed("Space")
  local vx, vy = self.entity:velocity()
  self.entity:setVelocity(self.axis * self.speed, vy)
  local hit = agr.physics2d.raycast(0, 10, 0, -1, 50)
  self.groundY = hit and hit.y or -1
end
function P:onCollision(other, began) if began then self.touched = other:name() end end
return P
)lua");
    const auto ground = f.scene.createEntity("Ground");
    f.scene.registry().emplace<Collider2DComponent>(ground).size = {20, 1};
    const auto player = f.scripted("Player", "assets://s/player.lua");
    f.scene.registry().get<TransformComponent>(player).position = {0, 3, 0};
    f.scene.registry().emplace<RigidBody2DComponent>(player).fixedRotation = true;
    f.scene.registry().emplace<Collider2DComponent>(player);
    f.input.beginFrame();
    f.input.setKey(Key::Right, true);
    f.input.setKey(Key::Space, true);
    physics.step(f.scene, 1.0f / 60.0f);
    f.update();
    CHECK(f.scripts.field(player, "axis").value() == "1.0");
    CHECK(f.scripts.field(player, "jump").value() == "true");
    CHECK(std::stod(f.scripts.field(player, "groundY").value()) == doctest::Approx(3.5).epsilon(0.01));  // top of the player's own box
    for (int i = 0; i < 120; ++i) {
        physics.step(f.scene, 1.0f / 60.0f);
        for (const auto& ev : physics.events()) f.scripts.dispatchCollision(f.scene, ev);
        f.update();
    }
    CHECK(f.scripts.field(player, "touched").value() == "Ground");
    CHECK(f.scene.registry().get<TransformComponent>(player).position.x > 2.0f);  // moved right at 3 m/s
    CHECK(f.scripts.run("assert(agr.time.delta() > 0.09)", &f.scene));
}

TEST_CASE("physics queries, polygon points and the 2D character from Lua; points saved in JSON and binary") {
    ScriptFixture f;
    Physics2DWorld physics;
    f.scripts.setPhysics2D(&physics);
    const auto ground = f.scene.createEntity("Ground");
    f.scene.registry().emplace<Collider2DComponent>(ground).size = {20, 1};
    const auto rock = f.scene.createEntity("Rock");
    f.scene.registry().get<TransformComponent>(rock).position = {3, 1, 0};
    f.scene.registry().emplace<Collider2DComponent>(rock);
    const auto hero = f.scene.createEntity("Hero");
    f.scene.registry().get<TransformComponent>(hero).position = {0, 1.5f, 0};
    f.scene.registry().emplace<CharacterController2DComponent>(hero);
    physics.sync(f.scene);
    const auto st = f.scripts.run(R"lua(
local near = agr.physics2d.overlapCircle(3, 1.3, 0.6)
assert(#near == 1 and near[1]:name() == "Rock")
assert(#agr.physics2d.overlapBox(0, 0, 40, 0.8) == 1)
local hit = agr.physics2d.castCircle(-5, 5, 0.5, 0, -1, 20)
assert(hit and hit.entity:name() == "Ground" and math.abs(hit.distance - 4) < 0.05)
assert(agr.physics2d.castBox(10, 5, 1, 1, 0, 0, 1, 20) == nil)
-- Polygon points from Lua: {x, y} pairs or {x = , y = } tables.
local rockE = agr.find("Rock")
rockE:set("Collider2D", "shape", "Polygon")
rockE:set("Collider2D", "points", { {0, 0}, {1, 0}, {x = 0.5, y = 1} })
local pts = rockE:get("Collider2D", "points")
assert(#pts == 3 and pts[3].x == 0.5 and pts[3].y == 1)
agr.find("Hero"):set("CharacterController2D", "velocity", {2, 0})
)lua", &f.scene);
    CHECK_MESSAGE(st, (st ? std::string() : st.error().message));
    for (int i = 0; i < 60; ++i) physics.step(f.scene, 1.0f / 60.0f);
    CHECK(f.scene.registry().get<CharacterController2DComponent>(hero).onFloor);
    CHECK(f.scripts.run("assert(agr.find('Hero'):get('CharacterController2D', 'onFloor') == true)", &f.scene));
    CHECK(f.scene.registry().get<TransformComponent>(hero).position.x > 1.0f);
    // Points survive both scene formats.
    for (int format = 0; format < 2; ++format) {
        Scene copy;
        if (format == 0) {
            REQUIRE(SceneSerializer::fromJson(copy, SceneSerializer::toJson(f.scene)));
        } else {
            const auto bytes = SceneSerializer::toBinary(f.scene);
            REQUIRE(SceneSerializer::fromBinary(copy, bytes));
        }
        const auto& pts = copy.registry().get<Collider2DComponent>(copy.findByName("Rock")).points;
        REQUIRE(pts.size() == 3);
        CHECK(pts[2].x == doctest::Approx(0.5f));
        CHECK(pts[2].y == doctest::Approx(1.0f));
    }
}

TEST_CASE("runtime: signals, events, timers, coroutines, groups and globals") {
    ScriptFixture f;  // 0.1 s per frame
    f.write("assets://s/door.lua", R"lua(
local D = {}
function D:onStart()
  self.opened = 0
  -- a signal of another entity, connected with this one as owner
  agr.find("Lever"):connect("pulled", function(force) self.opened = self.opened + force end, self.entity)
  agr.events.on("score", function(points) agr.globals.score = (agr.globals.score or 0) + points end)
  self.ticks = 0
  self.timer = agr.every(0.3, function() self.ticks = self.ticks + 1 end, self.entity)
  agr.after(0.45, function() self.late = true end, self.entity)
  self.cancelled = agr.after(0.2, function() self.shouldNot = true end)
  self.cancelled:cancel()
  self.steps = {}
  self.task = agr.start(function()
    table.insert(self.steps, "a")
    agr.wait(0.25)
    table.insert(self.steps, "b")
    agr.waitFrames(2)
    table.insert(self.steps, "c")
    agr.waitUntil(function() return self.opened >= 5 end)
    table.insert(self.steps, "d")
    local who, n = agr.waitSignal(agr.find("Lever"), "done")
    table.insert(self.steps, who .. n)
  end, self.entity)
  self.task:onDone(function() self.taskDone = true end)
  local ok, err = pcall(agr.wait, 1)
  self.waitOutside = (not ok) and err:find("agr.start") ~= nil
end
return D
)lua");
    f.scene.createEntity("Lever");
    const auto door = f.scripted("Door", "assets://s/door.lua");
    auto field = [&](const char* name) { return f.scripts.field(door, name).valueOr("nil"); };
    f.update();  // t = 0.1 (timers start with this first tick)
    CHECK(field("waitOutside") == "true");
    CHECK(f.scripts.run("assert(#agr.find('Door'):script().steps == 1)", &f.scene));
    f.update(3);  // t = 0.4
    CHECK(field("ticks") == "1");
    CHECK(f.scripts.run("assert(agr.find('Door'):script().steps[2] == 'b')", &f.scene));
    f.update(1);  // 0.5
    CHECK(field("late") == "true");
    f.update(2);
    CHECK(f.scripts.run("assert(agr.find('Door'):script().steps[3] == 'c')", &f.scene));
    CHECK(f.scripts.run("assert(agr.find('Lever'):emit('pulled', 2) == 1)", &f.scene));
    CHECK(f.scripts.run("agr.find('Lever'):emit('pulled', 3)", &f.scene));
    f.update();
    CHECK(field("opened") == "5");
    CHECK(f.scripts.run("assert(agr.find('Door'):script().steps[4] == 'd')", &f.scene));
    CHECK(f.scripts.run("agr.find('Lever'):emit('done', 'lever', 7)", &f.scene));
    f.update();
    CHECK(f.scripts.run("assert(agr.find('Door'):script().steps[5] == 'lever7')", &f.scene));
    CHECK(field("taskDone") == "true");
    CHECK(field("shouldNot") == "nil");
    // Global events; agr.globals.
    CHECK(f.scripts.run("assert(agr.events.emit('score', 10) == 1); agr.events.emit('score', 5)", &f.scene));
    CHECK(f.scripts.run("assert(agr.globals.score == 15)", &f.scene));
    // Stopping a periodic timer from its callback (return false) and with cancel().
    CHECK(f.scripts.run("local n = 0; agr.every(0.1, function() n = n + 1; _G.everyN = n; if n == 2 then return false end end)", &f.scene));
    f.update(5);
    CHECK(f.scripts.run("assert(_G.everyN == 2)", &f.scene));
    // Groups: added from scripts and in the inspector (component), listed in creation order, saved.
    const auto a = f.scene.createEntity("A");
    f.scene.registry().emplace<GroupsComponent>(a).groups = "enemies, flying";
    CHECK(f.scripts.run(R"lua(
local door = agr.find("Door")
door:addToGroup("enemies"); door:addToGroup("enemies")
local list = agr.group("enemies")
assert(#list == 2 and list[1]:name() == "Door" and list[2]:name() == "A")
assert(agr.find("A"):inGroup("flying") and not door:inGroup("flying"))
assert(#door:groups() == 1)
agr.find("A"):removeFromGroup("enemies")
assert(#agr.group("enemies") == 1)
)lua", &f.scene));
    CHECK(f.scene.registry().get<GroupsComponent>(door).groups == "enemies");
    // Destroying the owner stops its timers and handlers; a new scene keeps globals and unowned events.
    f.scene.destroyEntity(door);
    f.update(5);
    CHECK(f.scripts.run("local t, c, s = agr._runtimeStats(); assert(t == 0 and c == 0)", &f.scene));
    Scene next;
    f.scripts.update(next, f.time);
    CHECK(f.scripts.run("assert(agr.globals.score == 15 and agr.events.emit('score', 1) == 1)", &next));
}

TEST_CASE("scripts drive 3D bodies through the same entity methods") {
    ScriptFixture f;
    registerPhysics3DComponents();
    Physics3DWorld physics;
    f.scripts.setPhysics3D(&physics);
    f.write("assets://s/ball.lua", R"lua(
local B = {}
function B:onStart() self.entity:applyImpulse(0, 0, -5) end
function B:onUpdate(dt)
  local vx, vy, vz = self.entity:velocity()
  self.vz = vz
  local hit = agr.physics3d.raycast(0, 10, -100, 0, -1, 0, 50)
  self.floor = hit and hit.y or -99
end
function B:onCollision(other, began) if began then self.hit = other:name() end end
return B
)lua");
    const auto floor = f.scene.createEntity("Floor");
    f.scene.registry().emplace<ColliderComponent>(floor).size = {400, 1, 400};
    const auto ball = f.scripted("Ball", "assets://s/ball.lua");
    f.scene.registry().get<TransformComponent>(ball).position = {0, 2, 0};
    f.scene.registry().emplace<RigidBodyComponent>(ball).linearDamping = 0.0f;
    auto& col = f.scene.registry().emplace<ColliderComponent>(ball);
    col.shape = ColliderShape3D::Sphere;
    col.density = 1.0f / (4.0f / 3.0f * math::kPi * 0.125f);  // 1 kg sphere of radius 0.5: the impulse gives 5 m/s
    physics.step(f.scene, 1.0f / 60.0f);
    f.update();
    for (int i = 0; i < 60; ++i) {
        physics.step(f.scene, 1.0f / 60.0f);
        for (const auto& ev : physics.events()) f.scripts.dispatchCollision(f.scene, ev);
        f.update();
    }
    CHECK(std::stod(f.scripts.field(ball, "vz").value()) < -1.0);
    CHECK(f.scripts.field(ball, "hit").value() == "Floor");
    CHECK(std::stod(f.scripts.field(ball, "floor").value()) == doctest::Approx(0.5).epsilon(0.01));
}

TEST_CASE("reloading the scene in place drops its script instances") {
    ScriptFixture f;
    f.write("assets://s/a.lua", "local A = {}\nfunction A:onUpdate() end\nreturn A\n");
    f.scripted("A", "assets://s/a.lua");
    f.update();
    CHECK(f.scripts.stats().instances == 1);
    f.scene.clear();
    f.update();
    CHECK(f.scripts.stats().instances == 0);
}

TEST_CASE("audio API: one-shots, buses, entity sources and errors") {
    ScriptFixture f;
    registerAudioComponents();
    AudioSystem audio(f.vfs);
    REQUIRE(audio.initialize({.output = AudioOutput::Manual}));
    f.scripts.setAudio(&audio);
    std::vector<float> samples(4800, 0.25f);
    const ByteBuffer wav = encodeWav16(samples.data(), 4800, 1, 48000);
    REQUIRE(f.vfs.writeBytes("assets://a.wav", wav.data(), wav.size()));
    f.write("assets://s/sound.lua", R"lua(
local T = {}
function T:onStart()
    self.voice = agr.audio.play("assets://a.wav", { bus = "Music", volume = 0.5, loop = true })
    self.missing, self.err = agr.audio.play("assets://none.wav")
    agr.audio.setBusVolume("music", 0.25)
    self.volume = agr.audio.busVolume("Music")
    agr.audio.setBusMuted("Effects", true)
    self.muted = agr.audio.busMuted("Effects")
    self.played = self.entity:playSound()
    self.playing = self.entity:isSoundPlaying() and agr.audio.isPlaying(self.voice)
    self.badBus = not pcall(agr.audio.setBusVolume, "Nope", 1)
    self.noSource = not pcall(function() agr.find("Other"):playSound() end)
end
return T
)lua");
    const auto e = f.scripted("Speaker", "assets://s/sound.lua");
    auto& src = f.scene.registry().emplace<AudioSourceComponent>(e);
    src.clip = "assets://a.wav";
    src.playOnStart = false;
    f.scene.createEntity("Other");
    f.update();
    CHECK(f.scripts.field(e, "voice").value() == "1");
    CHECK(f.scripts.field(e, "missing").value() == "nil");
    CHECK(f.scripts.field(e, "err").value().find("none.wav") != std::string::npos);
    CHECK(f.scripts.field(e, "volume").value() == "0.25");
    CHECK(f.scripts.field(e, "muted").value() == "true");
    CHECK(f.scripts.field(e, "played").value() == "true");
    CHECK(f.scripts.field(e, "playing").value() == "true");
    CHECK(f.scripts.field(e, "badBus").value() == "true");
    CHECK(f.scripts.field(e, "noSource").value() == "true");
    CHECK(audio.stats().voices == 2);
    CHECK(audio.busVolume(AudioBus::Music) == doctest::Approx(0.25f));
    CHECK(f.scripts.run("agr.audio.stop(1)", &f.scene));
    audio.update(0.0);
    CHECK(audio.stats().voices == 1);
    // Bus effects: underwater muffle, then off.
    CHECK(f.scripts.run("local i = agr.audio.addBusEffect('Music', 'LowPass', { cutoff = 400 })\n"
                        "assert(i == 1 and agr.audio.busEffectCount('Music') == 1)\n"
                        "agr.audio.addBusEffect('Music', 'Reverb', { roomSize = 0.9, mix = 0.5 })\n"
                        "agr.audio.setBusEffect('Music', 1, 'cutoff', 800)\n"
                        "agr.audio.setBusEffect('Music', 2, 'enabled', false)",
                        &f.scene));
    REQUIRE(audio.busEffects(AudioBus::Music).size() == 2);
    CHECK(audio.busEffects(AudioBus::Music)[0].cutoff == doctest::Approx(800.0f));
    CHECK_FALSE(audio.busEffects(AudioBus::Music)[1].enabled);
    CHECK_FALSE(f.scripts.run("agr.audio.addBusEffect('Music', 'Wobble')", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.audio.setBusEffect('Music', 3, 'mix', 1)", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.audio.setBusEffect('Music', 1, 'nope', 1)", &f.scene));
    CHECK(f.scripts.run("agr.audio.clearBusEffects('Music')", &f.scene));
    CHECK(audio.busEffects(AudioBus::Music).empty());
}

TEST_CASE("UI API: clicks, slider changes, target messages, texts and visibility") {
    ScriptFixture f;
    registerUIComponents();
    UISystem ui(f.vfs);
    f.scripts.setUI(&ui);
    f.write("assets://s/button.lua", R"lua(
local B = {}
function B:onClick() self.clicks = (self.clicks or 0) + 1 end
return B
)lua");
    f.write("assets://s/hud.lua", R"lua(
local H = {}
function H:onStart() self.label = agr.find("Label") end
function H:play(button) self.played = button:name(); self.label:setText(42) end
function H:volume(slider, v) self.level = v end
function H:onUpdate() self.over = agr.ui.pointerOverUI(); self.held = agr.ui.isPressed(agr.find("Play")) end
function H:hide() self.label:setActive(false); self.visible = self.label:isActive() end
return H
)lua");
    const auto canvas = f.scene.createEntity("Canvas");
    f.scene.registry().emplace<UICanvasComponent>(canvas).scaleMode = UIScaleMode::ConstantPixelSize;
    const auto hud = f.scripted("HUD", "assets://s/hud.lua");
    auto rect = [&](const char* name, math::Vec2 pos, math::Vec2 size) {
        const auto e = f.scene.createEntity(name, canvas);
        auto& r = f.scene.registry().emplace<UIRectComponent>(e);
        r.anchorMin = r.anchorMax = r.pivot = {0, 0};
        r.position = pos;
        r.size = size;
        return e;
    };
    const auto play = rect("Play", {0, 0}, {100, 50});
    f.scene.registry().emplace<UIImageComponent>(play);
    auto& b = f.scene.registry().emplace<UIButtonComponent>(play);
    b.target = hud;
    b.message = "play";
    f.scene.registry().emplace<ScriptComponent>(play).script = "assets://s/button.lua";
    const auto slider = rect("Volume", {0, 100}, {220, 20});
    auto& sl = f.scene.registry().emplace<UISliderComponent>(slider);
    sl.target = hud;
    sl.message = "volume";
    const auto label = rect("Label", {0, 200}, {100, 40});
    f.scene.registry().emplace<UITextComponent>(label).text = "0";
    f.update();
    ui.layout(f.scene, 800, 600);

    auto pump = [&](std::initializer_list<UIPointer> p) {
        ui.processInput(f.scene, std::span<const UIPointer>(p.begin(), p.size()));
        for (const UIEvent& e : ui.takeEvents()) {
            if (e.type == UIEventType::Click) f.scripts.dispatchUI(f.scene, UIClickEvent{e.entity});
            else f.scripts.dispatchUI(f.scene, UIValueChangedEvent{e.entity, e.value});
        }
        f.update();
    };
    pump({{0, {50, 25}, true}});
    CHECK(f.scripts.field(hud, "over").value() == "true");
    CHECK(f.scripts.field(hud, "held").value() == "true");
    pump({{0, {50, 25}, false}});
    CHECK(f.scripts.field(play, "clicks").value() == "1");
    CHECK(f.scripts.field(hud, "played").value() == "Play");
    CHECK(f.scene.registry().get<UITextComponent>(label).text == "42");
    pump({{0, {60, 110}, true}});  // usable range 10 .. 210
    CHECK(f.scripts.field(hud, "level").value() == "0.25");
    CHECK(f.scripts.run("local h = agr.find('HUD'):script(); h:hide(); assert(h.visible == false)", &f.scene));
    CHECK_FALSE(f.scene.registry().get<StateComponent>(label).active);
    CHECK_FALSE(f.scripts.run("agr.find('Play'):setText('x')", &f.scene));  // no UIText: clear error
}

TEST_CASE("animation API: parameters, triggers, states and animation events") {
    ScriptFixture f;
    registerAnimationComponents();
    AnimationSystem anim(f.vfs);
    f.scripts.setAnimation(&anim);
    AnimationClip run;
    run.track("", "Transform", "position", 1).curve.setKey(0.0f, 3.0f);
    run.events = {{0.05f, "step"}};
    REQUIRE(f.vfs.writeText("assets://run.agranim", run.toJson()));
    AnimatorController ctrl;
    ctrl.parameters = {{"speed", ParameterType::Float, 0.0f}, {"hit", ParameterType::Trigger, 0.0f}};
    ctrl.states = {{"Idle", "", "", 1.0f, {}}, {"Run", "assets://run.agranim", "", 1.0f, {}}};
    ctrl.transitions = {{"Idle", "Run", {{"speed", ConditionOp::Greater, 0.5f}}, -1.0f, 0.0f}};
    AnimatorLayer upper;
    upper.name = "Upper";
    upper.weight = 0.0f;
    upper.states = {{"Rest", "", "", 1.0f, {}}, {"Wave", "", "", 1.0f, {}}};
    ctrl.layers = {upper};
    REQUIRE(f.vfs.writeText("assets://hero.agrctrl", ctrl.toJson()));
    f.write("assets://s/anim.lua", R"lua(
local A = { }
function A:onStart()
    self.entity:setParameter("speed", 1)
    self.speed = self.entity:getParameter("speed")
    self.bad = not pcall(function() self.entity:setParameter("nope", 1) end)
    self.events = ""
end
function A:onStateEnter(name, layer)
    if layer then self.layerEvents = (self.layerEvents or "") .. layer .. ":" .. name .. ";" return end
    self.events = self.events .. "enter:" .. name .. ";"
end
function A:onAnimationEvent(name) self.events = self.events .. name .. ";"; self.state = self.entity:currentState() end
return A
)lua");
    const auto e = f.scripted("Hero", "assets://s/anim.lua");
    f.scene.registry().emplace<AnimatorComponent>(e).controller = "assets://hero.agrctrl";
    auto frame = [&] {
        f.update();
        anim.update(f.scene, 0.1f);
        for (const AnimationEvent& ev : anim.takeEvents()) f.scripts.dispatchAnimation(f.scene, ev);
    };
    frame();
    frame();
    CHECK(f.scripts.field(e, "speed").value() == "1.0");
    CHECK(f.scripts.field(e, "bad").value() == "true");
    CHECK(f.scripts.field(e, "events").value() == "enter:Idle;enter:Run;step;");
    CHECK(f.scripts.field(e, "state").value() == "Run");
    CHECK(f.scripts.field(e, "layerEvents").value() == "Upper:Rest;");
    CHECK(f.scene.registry().get<TransformComponent>(e).position.y == doctest::Approx(3.0f));
    CHECK(f.scripts.run("agr.find('Hero'):playState('Idle')", &f.scene));
    CHECK(anim.currentState(e) == "Idle");
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):playState('Fly')", &f.scene));
    // Layers: weight and states from scripts.
    CHECK(f.scripts.run("local h = agr.find('Hero'); h:setLayerWeight('Upper', 0.8); assert(math.abs(h:layerWeight('Upper') - 0.8) < 1e-6)\n"
                        "h:playState('Wave', 0.2, 'Upper'); assert(h:currentState('Upper') == 'Wave' and h:currentState() == 'Idle')",
                        &f.scene));
    CHECK(anim.layerWeight(f.scene, e, "Upper").value() == doctest::Approx(0.8f));
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):setLayerWeight('Nope', 1)", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.find('Hero'):playState('Idle', 0, 'Upper')", &f.scene));
    CHECK(f.scripts.run("assert(agr.find('Hero'):layerWeight('Nope') == nil)", &f.scene));
}

TEST_CASE("mobile API: local save, device services, motion sensors") {
    ScriptFixture f;
    f.vfs.mount("user", std::make_unique<NativeFileProvider>((f.root / "user").string(), false));
    SaveStore save(f.vfs, "user://save.json");
    f.scripts.setSaveStore(&save);
    struct FakePhone final : PlatformLayer {
        Status initialize(const EngineConfig&) override { return {}; }
        void shutdown() override {}
        bool pollEvents(EventBus&, Input&) override { return true; }
        void present() override {}
        bool canRender() const override { return false; }
        math::Vec2 framebufferSize() const override { return {1080, 2400}; }
        const char* name() const override { return "Fake"; }
        math::Vec4 safeAreaInsets() const override { return {0, 90, 0, 40}; }
        void vibrate(float seconds, float strength) override { vibrated += seconds * strength; }
        bool canVibrate() const override { return true; }
        float vibrated = 0.0f;
    } phone;
    f.scripts.setPlatform(&phone);

    CHECK(f.scripts.run(R"lua(
        agr.save.set("level", 3)
        agr.save.set("name", "Héros")
        agr.save.set("best", 12.5)
        agr.save.set("unlocked", { "forest", "cave" })
        agr.save.set("options", { music = 0.5, haptics = true, keys = { jump = "Space" } })
        assert(agr.save.get("level") == 3 and math.type(agr.save.get("level")) == "integer")
        assert(agr.save.get("missing") == nil and agr.save.get("missing", 7) == 7)
        assert(agr.save.has("name") and not agr.save.has("missing"))
        assert(agr.save.get("unlocked")[2] == "cave")
        assert(agr.save.get("options").keys.jump == "Space")
        agr.save.set("temp", 1); agr.save.remove("temp"); assert(not agr.save.has("temp"))
        assert(not pcall(agr.save.set, "bad", function() end))
        assert(agr.save.flush())
    )lua"));
    CHECK(f.vfs.exists("user://save.json"));
    save.reload();  // as after restarting the game
    CHECK(save.get("best").get<double>() == doctest::Approx(12.5));
    CHECK(save.get("name").get<std::string>() == "Héros");
    CHECK(save.get("options")["haptics"].get<bool>());
    REQUIRE(f.vfs.writeText("user://save.json", "{ damaged"));
    save.reload();
    CHECK_FALSE(save.has("level"));  // a damaged file starts an empty save instead of failing

    CHECK(f.scripts.run(R"lua(
        local l, t, r, b = agr.device.safeArea()
        assert(t == 90 and b == 40 and l == 0)
        assert(agr.device.canVibrate())
        agr.device.vibrate(0.2, 0.5)
        assert(type(agr.device.platform()) == "string")
        assert(agr.input.accelerometer() == nil)
    )lua"));
    CHECK(phone.vibrated == doctest::Approx(0.1f));
    f.input.setAccelerometer({0.0f, -9.81f, 0.5f});
    CHECK(f.scripts.run("local x, y, z = agr.input.accelerometer(); assert(math.abs(y + 9.81) < 1e-4 and z == 0.5)"));
}


TEST_CASE("RPCs from scripts: declared functions only, authority, local calls, sender") {
    ScriptFixture f;
    net::registerNetComponents();
    net::Replicator rep;
    f.scripts.setReplicator(&rep);
    f.write("assets://s/ship.lua", R"lua(
local S = { rpc = { fire = "any,local", hit = "authority", secret = false } }
function S:onStart() self.log = "" end
function S:fire(n) self.log = self.log .. "fire" .. n .. "/" .. agr.net.sender() .. ";" end
function S:hit(d) self.log = self.log .. "hit" .. d .. ";" end
function S:secret() self.log = self.log .. "secret;" end
function S:shoot() self.sent = self.entity:rpc("fire", 3) end
return S
)lua");
    const auto e = f.scripted("Ship", "assets://s/ship.lua");
    f.scene.registry().emplace<net::NetSyncComponent>(e).owner = 3;
    f.update();
    // Offline: a ",local" RPC runs here at once.
    CHECK(f.scripts.run("agr.find('Ship'):rpc('fire', 7)", &f.scene));
    CHECK(f.scripts.field(e, "log").value() == "fire7/0;");
    CHECK_FALSE(f.scripts.run("agr.find('Ship'):rpc('nope')", &f.scene));  // not declared
    CHECK(f.scripts.run("assert(agr.find('Ship'):owner() == 3)", &f.scene));
    // Received from the network: declared only, "authority" from the owner or the host.
    CHECK(f.scripts.callRpc(f.scene, e, "fire", "[1]", 2));
    CHECK_FALSE(f.scripts.callRpc(f.scene, e, "secret", "[]", 1));
    CHECK_FALSE(f.scripts.callRpc(f.scene, e, "onStart", "[]", 1));
    CHECK_FALSE(f.scripts.callRpc(f.scene, e, "hit", "[5]", 2));  // player 2 does not own it
    CHECK(f.scripts.callRpc(f.scene, e, "hit", "[5]", 3));        // its owner
    CHECK(f.scripts.callRpc(f.scene, e, "hit", "[6]", 1));        // the host
    CHECK(f.scripts.field(e, "log").value() == "fire7/0;fire1/0;hit5;hit6;");
}
}  // TEST_SUITE

TEST_CASE("agr.instantiate spawns prefab instances whose scripts run") {
    ScriptFixture f;
    PrefabLibrary prefabs(f.vfs);
    prefabs.install();
    f.write("assets://coin.lua", R"lua(
local Coin = {}
function Coin:onStart() self.entity:set("Transform", "scale", {2, 2, 2}) end
return Coin
)lua");
    {
        Scene author;
        const auto coin = author.createEntity("Coin");
        author.registry().emplace<ScriptComponent>(coin).script = "assets://coin.lua";
        author.createEntity("Sparkle", coin);
        REQUIRE(prefabs.save("assets://coin.agrprefab", prefab::fromEntity(author, coin)));
    }
    f.write("assets://spawner.lua", R"lua(
local Spawner = {}
function Spawner:onStart()
    for i = 1, 3 do
        local c = agr.instantiate("assets://coin.agrprefab", self.entity)
        c:set("Transform", "position", {i, 0, 0})
    end
    local none, err = agr.instantiate("assets://missing.agrprefab")
    assert(none == nil and err:find("missing"))
end
return Spawner
)lua");
    const auto spawner = f.scripted("Spawner", "assets://spawner.lua");
    f.update(3);
    const auto kids = f.scene.children(spawner);
    REQUIRE(kids.size() == 3);
    for (auto c : kids) {
        CHECK(prefab::isInstanceRoot(f.scene, c));
        CHECK(f.scene.children(c).size() == 1);
        CHECK(f.scene.registry().get<TransformComponent>(c).scale.x == doctest::Approx(2.0f));  // its script started
    }
    CHECK(f.scripts.stats().errors == 0);
    setPrefabResolver(nullptr);
}

TEST_CASE("input actions and gamepads from Lua") {
    ScriptFixture f;
    InputActions actions;
    actions.setMap(InputMap::defaults());
    f.scripts.setActions(&actions);
    f.input.setKey(Key::Space, true);
    f.input.gamepadConnect(5, "Pad");
    f.input.setGamepadAxis(5, GamepadAxis::LeftX, -1.0f);
    f.input.setGamepadButton(5, GamepadButton::North, true);
    actions.update(f.input, {800, 600});
    CHECK(f.scripts.run(R"lua(
assert(agr.input.down("jump") and agr.input.pressed("jump") and not agr.input.released("jump"))
assert(agr.input.value("move_x") == -1)
assert(agr.input.gamepadCount() == 1)
assert(agr.input.gamepadDown("North") and agr.input.gamepadDown("North", 1) and not agr.input.gamepadDown("South"))
assert(agr.input.gamepadAxis("LeftX") == -1)
)lua", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.input.down('teleport')", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.input.gamepadDown('Z')", &f.scene));
    CHECK_FALSE(f.scripts.run("agr.input.gamepadAxis('LeftX', 9)", &f.scene));
}

TEST_CASE("agr.tr and agr.locale") {
    ScriptFixture f;
    Localization l;
    REQUIRE(l.parse("key,fr,en\nhud.score,Score : {1} / {2},Score: {1} / {2}\nhello,Bonjour,Hello\nlife.one,{1} vie de {2},\nlife.other,{1} vies de {2},\n"));
    std::string remembered;
    f.scripts.setLocalization(&l, [&](std::string_view c) {
        if (!l.setLanguage(c)) return false;
        remembered = l.language();
        return true;
    });
    CHECK(f.scripts.run(R"lua(
assert(agr.tr("hello") == "Bonjour")
assert(agr.tr("hud.score", 3, 10) == "Score : 3 / 10")
assert(agr.trn("life", 1, "Ada") == "1 vie de Ada" and agr.trn("life", 4, "Ada") == "4 vies de Ada")
assert(agr.locale.get() == "fr")
local langs = agr.locale.list()
assert(#langs == 2 and langs[2] == "en")
assert(agr.locale.set("en-GB") and agr.locale.get() == "en")
assert(agr.tr("hello") == "Hello")
assert(not agr.locale.set("xx"))
assert(agr.tr("not.a.key") == "not.a.key")
)lua", &f.scene));
    CHECK(remembered == "en");
}

TEST_CASE("navigation from Lua: navigateTo, status, agr.nav.path") {
    ScriptFixture f;
    registerPhysics3DComponents();
    registerNavigationComponents();
    NavigationSystem nav;
    f.scripts.setNavigation(&nav);
    const auto ground = f.scene.createEntity("Ground");
    f.scene.registry().get<TransformComponent>(ground).position = {0, -0.5f, 0};
    f.scene.registry().emplace<ColliderComponent>(ground).size = {20, 1, 20};
    const auto guard = f.scene.createEntity("Guard");
    f.scene.registry().emplace<NavAgentComponent>(guard).speed = 10.0f;
    f.scene.updateTransforms();
    CHECK(f.scripts.run(R"lua(
local g = agr.find("Guard")
assert(g:navigationStatus() == "idle")
assert(g:navigateTo(4, 0, 3))
assert(g:navigationStatus() == "moving")
local p = g:navigationPath()
assert(#p >= 1 and math.abs(p[#p].x - 4) < 0.1)
local route = agr.nav.path(-5, 0, -5, 5, 0, 5)
assert(route and #route >= 2)
assert(agr.nav.path(-5, 0, -5, 500, 0, 500) == nil or #agr.nav.path(-5, 0, -5, 500, 0, 500) >= 1)
)lua", &f.scene));
    for (int i = 0; i < 120; ++i) {
        nav.update(f.scene, 1.0f / 60.0f);
        f.scene.updateTransforms();
    }
    CHECK(f.scripts.run(R"lua(assert(agr.find("Guard"):navigationStatus() == "arrived"))lua", &f.scene));
    CHECK(f.scene.registry().get<TransformComponent>(guard).position.x == doctest::Approx(4.0f).epsilon(0.05));
    CHECK_FALSE(f.scripts.run(R"lua(agr.find("Ground"):navigateTo(1, 0, 1))lua", &f.scene));  // no NavAgent
}

TEST_CASE("agr.clone copies prototypes with their scripts; agr.camera maps screen and world") {
    ScriptFixture f;
    f.write("assets://s/coin.lua", R"lua(
local Coin = { properties = { value = 1 } }
function Coin:onStart() self.started = true end
return Coin
)lua");
    f.write("assets://s/game.lua", R"lua(
local Game = {}
function Game:onStart()
    local proto = agr.find("CoinProto")
    self.copies = {}
    for i = 1, 3 do
        local c = agr.clone(proto)
        c:setName("Coin" .. i)
        c:setPosition(i, 0, 0)
        self.copies[i] = c
    end
    self.wx, self.wy, self.wz = agr.camera.screenToWorld(960, 540)
    self.rx = agr.camera.screenToWorld(1920, 540)
    self.sx, self.sy, self.visible = agr.camera.worldToScreen(0, 0, 0)
end
return Game
)lua");
    const auto cam = f.scene.createEntity("Camera");
    auto& c = f.scene.registry().emplace<CameraComponent>(cam);
    c.projection = Projection::Orthographic;
    c.orthographicSize = 5.0f;
    f.scene.registry().get<TransformComponent>(cam).position = {0.0f, 0.0f, 10.0f};
    const auto proto = f.scripted("CoinProto", "assets://s/coin.lua", R"({"value": 5})");
    f.scene.registry().get<StateComponent>(proto).active = false;  // hidden prototype
    f.scene.createEntity("Child", proto);
    const auto game = f.scripted("Game", "assets://s/game.lua");
    f.scripts.setScreenSize({1920.0f, 1080.0f});
    f.scene.updateTransforms();
    f.update(2);
    for (int i = 1; i <= 3; ++i) {
        const auto copy = f.scene.findByName("Coin" + std::to_string(i));
        REQUIRE_FALSE(copy.isNull());
        CHECK(f.scene.registry().get<StateComponent>(copy).active);
        CHECK(f.scene.children(copy).size() == 1);
        CHECK(f.scene.registry().get<ScriptComponent>(copy).properties == R"({"value": 5})");
        CHECK(f.scripts.field(copy, "started").value() == "true");
        CHECK(std::stod(f.scripts.field(copy, "value").value()) == 5.0);
    }
    CHECK_FALSE(static_cast<bool>(f.scripts.field(proto, "started")));  // the inactive prototype does not run
    CHECK(std::stod(f.scripts.field(game, "wx").value()) == doctest::Approx(0.0).epsilon(1e-4));
    CHECK(std::stod(f.scripts.field(game, "wz").value()) == doctest::Approx(0.0).epsilon(1e-4));
    CHECK(std::stod(f.scripts.field(game, "rx").value()) == doctest::Approx(5.0 * 1920.0 / 1080.0).epsilon(1e-3));
    CHECK(std::stod(f.scripts.field(game, "sx").value()) == doctest::Approx(960.0).epsilon(1e-3));
    CHECK(f.scripts.field(game, "visible").value() == "true");

    // Perspective camera above the ground: a tap at the center hits the point it looks at.
    f.scene.registry().get<CameraComponent>(cam).projection = Projection::Perspective;
    math::Vec3 sc;
    auto& t = f.scene.registry().get<TransformComponent>(cam);
    math::decompose(math::inverse(math::Mat4::lookAt({0, 10, 10}, {2, 0, 3}, {0, 1, 0})), t.position, t.rotation, sc);
    f.scene.updateTransforms();
    f.write("assets://s/probe.lua", R"lua(
local P = {}
function P:onStart() self.x, self.y, self.z = agr.camera.screenToWorld(960, 540) ; self.miss = agr.camera.screenToWorld(960, 0, 50) == nil end
return P
)lua");
    const auto probe = f.scripted("Probe", "assets://s/probe.lua");
    f.update();
    CHECK(std::stod(f.scripts.field(probe, "x").value()) == doctest::Approx(2.0).epsilon(1e-3));
    CHECK(std::stod(f.scripts.field(probe, "y").value()) == doctest::Approx(0.0).epsilon(1e-3));
    CHECK(std::stod(f.scripts.field(probe, "z").value()) == doctest::Approx(3.0).epsilon(1e-3));
    CHECK(f.scripts.field(probe, "miss").value() == "true");  // plane above the camera: behind the ray
}

TEST_CASE("agr.net: a scripted client joins a host and exchanges tables") {
    ScriptFixture f;
    net::NetSession host, client;
    REQUIRE(host.host(0, 4));
    f.scripts.setNet(&client);
    f.write("assets://s/client.lua", R"lua(
local C = { properties = { port = 0 } }
function C:onStart()
    self.ok = agr.net.join("127.0.0.1", self.port)
    self.received = 0
end
function C:onUpdate(dt)
    for _, e in ipairs(agr.net.poll()) do
        if e.type == "connected" then
            self.id = agr.net.id()
            self.role = agr.net.role()
            agr.net.send(1, { kind = "hello", name = "Ana", pos = { 1.5, 2 } }, true)
        elseif e.type == "message" then
            self.received = self.received + 1
            self.lastScore = e.data.score
        end
    end
end
return C
)lua");
    const auto c = f.scripted("Client", "assets://s/client.lua", "{\"port\": " + std::to_string(host.port()) + "}");
    f64 now = 0.0;
    std::vector<net::NetEvent> hostEvents;
    for (int i = 0; i < 300 && hostEvents.size() < 2; ++i) {
        now += 0.01;
        host.update(now);
        client.update(now);
        f.update();
        for (auto& e : host.takeEvents()) hostEvents.push_back(std::move(e));
    }
    CHECK(f.scripts.field(c, "ok").value() == "true");
    CHECK(f.scripts.field(c, "role").value() == "client");
    REQUIRE(hostEvents.size() == 2);
    CHECK(hostEvents[1].type == net::NetEvent::Type::Message);
    const auto msg = nlohmann::json::parse(hostEvents[1].data);
    CHECK(msg["kind"] == "hello");
    CHECK(msg["pos"][0].get<double>() == doctest::Approx(1.5));
    host.send(net::NetSession::kBroadcast, R"({"score": 42})", true);
    for (int i = 0; i < 50; ++i) {
        now += 0.01;
        host.update(now);
        client.update(now);
        f.update();
    }
    CHECK(f.scripts.field(c, "received").value() == "1");
    CHECK(f.scripts.field(c, "lastScore").value() == "42");
    client.close();
}

#include "agr/ui/UIComponents.hpp"
#include "agr/ui/UISystem.hpp"
#include "agr/core/Profiler.hpp"

TEST_SUITE("script fx") {

TEST_CASE("agr.tween: easing, loops, callbacks, colors, stop; agr.time scale and hit stop") {
    ScriptFixture f;
    registerUIComponents();
    f.write("assets://s/t.lua", R"lua(
local T = {}
function T:onStart()
    self.done = 0
    agr.tween(agr.find("Mover"), { position = { 10, 0, 0 } }, 1.0, { onDone = function() self.done = self.done + 1 end })
    agr.tween(agr.find("Pulse"), { scale = 2 }, 0.5, { loop = "yoyo", ease = "inOutSine" })
    agr.tween(agr.find("Spin"), { rotation = { 0, 90, 0 } }, 0.5, { delay = 0.5 })
    agr.tween(agr.find("Fade"), { alpha = 0 }, 0.5)
    self.stopId = agr.tween(agr.find("Stopped"), { position = { 0, 5, 0 } }, 1.0)
    self.bad = not pcall(agr.tween, agr.find("Mover"), { nothing = 1 }, 1)
    self.badEase = not pcall(agr.tween, agr.find("Mover"), { scale = 1 }, 1, { ease = "wobbly" })
end
function T:stop() agr.stopTween(self.stopId) end
function T:slow() agr.time.setScale(0.5); self.scale = agr.time.scale() end
function T:hit() agr.fx.hitStop(0.25) end
return T
)lua");
    const auto mover = f.scene.createEntity("Mover");
    const auto pulse = f.scene.createEntity("Pulse");
    const auto spin = f.scene.createEntity("Spin");
    const auto fade = f.scene.createEntity("Fade");
    f.scene.registry().emplace<UIImageComponent>(fade).color = {1.0f, 0.5f, 0.25f, 1.0f};
    const auto stopped = f.scene.createEntity("Stopped");
    const auto t = f.scripted("Tweens", "assets://s/t.lua");
    double scale = 1.0;
    f.scripts.setTimeControl([&](double s) { scale = s; }, [&] { return scale; });
    f.update();  // onStart (tweens created after the frame's effects step)
    CHECK(f.scripts.field(t, "bad").value() == "true");
    CHECK(f.scripts.field(t, "badEase").value() == "true");
    f.update(5);  // 0.5 s
    auto pos = [&](ecs::Entity e) { return f.scene.registry().get<TransformComponent>(e).position; };
    CHECK(pos(mover).x == doctest::Approx(5.0f).epsilon(0.02));  // linear
    CHECK(f.scene.registry().get<TransformComponent>(pulse).scale.x == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(f.scene.registry().get<UIImageComponent>(fade).color.w == doctest::Approx(0.0f).epsilon(0.02));
    CHECK(f.scene.registry().get<UIImageComponent>(fade).color.x == doctest::Approx(1.0f));  // only alpha changes
    REQUIRE(f.scripts.run("agr.find(\'Tweens\'):script():stop()", &f.scene));
    f.update(5);  // 1.0 s
    CHECK(pos(mover).x == doctest::Approx(10.0f));
    CHECK(f.scripts.field(t, "done").value() == "1");
    CHECK(f.scene.registry().get<TransformComponent>(pulse).scale.x == doctest::Approx(1.0f).epsilon(0.02));  // yoyo came back
    CHECK(math::degrees(f.scene.registry().get<TransformComponent>(spin).rotation.toEuler().y) == doctest::Approx(90.0f).epsilon(0.02));
    CHECK(pos(stopped).y < 3.0f);  // stopped halfway
    const float stoppedY = pos(stopped).y;
    f.update(5);
    CHECK(pos(stopped).y == doctest::Approx(stoppedY));
    CHECK(f.scripts.field(t, "done").value() == "1");  // onDone once
    // Time scale and hit stop (real time).
    REQUIRE(f.scripts.run("agr.find(\'Tweens\'):script():slow()", &f.scene));
    CHECK(scale == doctest::Approx(0.5));
    CHECK(f.scripts.field(t, "scale").value() == "0.5");
    REQUIRE(f.scripts.run("agr.find(\'Tweens\'):script():hit()", &f.scene));
    CHECK(scale == doctest::Approx(0.05));
    f.time.unscaledDeltaSeconds = 0.1;
    f.update(4);
    CHECK(scale == doctest::Approx(0.5));  // restored to the game's scale
    f.scripts.reset();                     // the game stops: normal speed again
    CHECK(scale == doctest::Approx(1.0));
}

TEST_CASE("UI from scripts: text field events, toggle messages, agr.ui.isTyping / focus") {
    ScriptFixture f;
    registerUIComponents();
    f.write("assets://s/form.lua", R"lua(
local F = { properties = { typed = "", sent = "", music = -1 } }
function F:onTextChanged(text) self.typed = text end
function F:onSubmit(text) self.sent = text end
function F:musicChanged(toggle, value) self.music = value end
function F:focusName() agr.ui.focus(agr.find("Name")); self.typing = agr.ui.isTyping() end
return F
)lua");
    const auto field = f.scripted("Name", "assets://s/form.lua");
    f.scene.registry().emplace<UIInputFieldComponent>(field);
    const auto toggle = f.scene.createEntity("Music");
    auto& t = f.scene.registry().emplace<UIToggleComponent>(toggle);
    t.target = field;
    t.message = "musicChanged";
    UISystem ui(f.vfs);
    f.scripts.setUI(&ui);
    f.update();
    f.scripts.dispatchUI(f.scene, UITextEvent{field, "Zoé", false});
    CHECK(f.scripts.field(field, "typed").value() == "Zoé");
    f.scripts.dispatchUI(f.scene, UITextEvent{field, "Zoé!", true});
    CHECK(f.scripts.field(field, "sent").value() == "Zoé!");
    f.scripts.dispatchUI(f.scene, UIValueChangedEvent{toggle, 1.0f});
    CHECK(f.scripts.field(field, "music").value() == "1.0");
    REQUIRE(f.scripts.run("agr.find('Name'):script():focusName()", &f.scene));
    CHECK(f.scripts.field(field, "typing").value() == "true");
    CHECK(ui.focusedField() == field);
}

TEST_CASE("agr.profile: script sections appear in the profiler; unbalanced calls are caught") {
    ScriptFixture f;
    f.write("assets://s/prof.lua", R"lua(
local P = {}
function P:onUpdate(dt)
    agr.profile.begin("pathfinding")
    local x = 0
    for i = 1, 1000 do x = x + i end
    agr.profile.finish()
    agr.profile.begin("left open")
end
return P
)lua");
    f.scripted("Prof", "assets://s/prof.lua");
    Profiler::instance().reset();
    Profiler::instance().beginFrame();
    f.update();
    CHECK(Profiler::instance().depth() == 0);  // the open section was closed at the end of the update
    Profiler::instance().endFrame();
    bool found = false;
    for (const auto& r : Profiler::instance().snapshot())
        if (r.name == "pathfinding" && r.path.find("assets://s/prof.lua/") == 0) found = r.calls == 1;
    CHECK(found);
    CHECK_FALSE(f.scripts.run("agr.profile.finish()", &f.scene));
    Profiler::instance().reset();
}

TEST_CASE("agr.fx: bursts clean up, popups float and vanish, flash and fade overlay, camera shake returns") {
    ScriptFixture f;
    registerUIComponents();
    f.write("assets://s/fx.lua", R"lua(
local F = {}
function F:burst() self.b = agr.fx.burst(1, 2, 3, { count = 20, color = { 1, 0, 0 }, life = 0.4, spread = "up" }) end
function F:popup() agr.fx.popup(0, 0, 0, "+10", { color = { 1, 1, 0 }, duration = 0.5 }) end
function F:flash() agr.fx.flash(1, 0, 0, 0.8, 0.3) end
function F:fade(a) agr.fx.fade(a, 0.4) end
function F:shake() agr.fx.shake(0.8, 0.5) end
return F
)lua");
    const auto cam = f.scene.createEntity("Camera");
    f.scene.registry().emplace<CameraComponent>(cam);
    f.scene.registry().get<TransformComponent>(cam).position = {0.0f, 2.0f, 10.0f};
    f.scripted("Fx", "assets://s/fx.lua");
    f.scripts.setScreenSize({1920.0f, 1080.0f});
    f.time.unscaledDeltaSeconds = 0.1;
    f.scene.updateTransforms();
    f.update();
    // Burst: a one-shot emitter, destroyed after its particles' life.
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():burst()", &f.scene));
    const auto burst = f.scene.findByName("__fx burst");
    REQUIRE_FALSE(burst.isNull());
    const auto& em = f.scene.registry().get<ParticleEmitter3DComponent>(burst);
    CHECK_FALSE(em.loop);
    CHECK(em.burst == 20u);
    CHECK(em.startColor.x == doctest::Approx(1.0f));
    CHECK(em.startColor.w == doctest::Approx(1.0f));
    CHECK(f.scene.registry().get<TransformComponent>(burst).position.z == doctest::Approx(3.0f));
    f.update(8);
    CHECK(f.scene.findByName("__fx burst").isNull());
    // Popup: UI text over the world point, then removed.
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():popup()", &f.scene));
    f.update();
    const auto popup = f.scene.findByName("__fx popup");
    REQUIRE_FALSE(popup.isNull());
    CHECK(f.scene.registry().get<UITextComponent>(popup).text == "+10");
    const auto& rect = f.scene.registry().get<UIRectComponent>(popup);
    CHECK(rect.anchorMin.x == doctest::Approx(0.5f).epsilon(0.01));  // straight ahead of the camera
    CHECK(rect.anchorMin.y > 0.5f);                                  // below its eye height
    f.update(6);
    CHECK(f.scene.findByName("__fx popup").isNull());
    // Flash then fade on one overlay.
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():flash()", &f.scene));
    f.update();
    const auto overlay = f.scene.findByName("__fx overlay");
    REQUIRE_FALSE(overlay.isNull());
    CHECK(f.scene.registry().get<UIImageComponent>(overlay).color.w > 0.3f);
    f.update(4);
    CHECK(f.scene.registry().get<UIImageComponent>(overlay).color.w == doctest::Approx(0.0f));
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():fade(1.0)", &f.scene));
    f.update(5);
    CHECK(f.scene.registry().get<UIImageComponent>(overlay).color.w == doctest::Approx(1.0f));
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():fade(0.0)", &f.scene));
    f.update(5);
    CHECK(f.scene.registry().get<UIImageComponent>(overlay).color.w == doctest::Approx(0.0f));
    // Shake: the camera moves, then settles back exactly.
    REQUIRE(f.scripts.run("agr.find(\'Fx\'):script():shake()", &f.scene));
    f.update(2);
    const math::Vec3 shaken = f.scene.registry().get<TransformComponent>(cam).position;
    CHECK(math::length(shaken - math::Vec3{0.0f, 2.0f, 10.0f}) > 0.01f);
    f.update(10);
    const math::Vec3 rest = f.scene.registry().get<TransformComponent>(cam).position;
    CHECK(rest.x == doctest::Approx(0.0f));
    CHECK(rest.y == doctest::Approx(2.0f));
    CHECK(rest.z == doctest::Approx(10.0f));
}

}

TEST_CASE("lint: unknown globals and missing agr paths, with their lines; clean scripts pass") {
    ScriptFixture f;
    const std::string good = "local M = { properties = { speed = 2 } }\n"
                             "function M:onUpdate(dt)\n"
                             "    local p = self.entity\n"
                             "    agr.log(math.floor(self.speed * dt), tostring(p))\n"
                             "    helper()\n"
                             "end\n"
                             "function helper() end\n"
                             "return M\n";
    CHECK(f.scripts.lint(good).empty());
    const std::string bad = "local M = {}\n"
                            "function M:onUpdate(dt)\n"
                            "    slef.x = 1\n"
                            "    agr.lgo('typo')\n"
                            "    agr.log(undefinedThing)\n"
                            "end\n"
                            "return M\n";
    const auto w = f.scripts.lint(bad, "bad.lua");
    REQUIRE(w.size() == 3);
    CHECK(w[0].line == 3);
    CHECK(w[0].message.find("slef") != std::string::npos);
    CHECK(w[1].line == 4);
    CHECK(w[1].message.find("agr.lgo") != std::string::npos);
    CHECK(w[2].line == 5);
    CHECK(w[2].message.find("undefinedThing") != std::string::npos);
    CHECK(f.scripts.lint("local x = = 1").empty());  // syntax errors are checkSyntax's job
    CHECK(f.scripts.lint("agr.globals.score = (agr.globals.score or 0) + 1").empty());  // game data, not API
}

TEST_CASE("signal connections made in the editor call the target script's function with the arguments") {
    ScriptFixture f;
    f.write("assets://chest.lua", R"(local M = { signals = { opened = {"number"}, locked = {} } }
function M:onStart() self.ticks = 0 end
function M:onUpdate(dt)
    self.ticks = self.ticks + 1
    if self.ticks == 2 then self.calls = self.entity:emit("opened", 50) end
end
return M
)");
    f.write("assets://score.lua", R"(local M = {}
function M:onStart() self.total = 0 self.hits = 0 end
function M:addGold(amount) self.total = self.total + amount self.hits = self.hits + 1 end
function M:onLocked() self.locked = true end
return M
)");
    const auto chest = f.scripted("Chest", "assets://chest.lua");
    const auto score = f.scripted("Score", "assets://score.lua");
    // What the inspector writes: opened -> Score.addGold, plus a connection to a deleted entity
    // and a malformed line, both ignored.
    std::vector<SignalConnection> conns{{"opened", f.scene.uuidOf(score), "addGold"},
                                        {"opened", Uuid::generate(), "addGold"},
                                        {"locked", f.scene.uuidOf(score), "onLocked"}};
    std::string text = formatSignalConnections(conns) + "\nbroken line";
    CHECK(parseSignalConnections(text) == conns);
    f.scene.registry().get<ScriptComponent>(chest).connections = text;
    f.update(4);
    auto total = f.scripts.field(score, "total");
    REQUIRE(total);
    CHECK(total.value() == "50");
    CHECK(f.scripts.field(score, "hits").value() == "1");
    CHECK(f.scripts.field(chest, "calls").value() == "1");  // emit counts the wired call
    CHECK(f.scripts.field(score, "locked").value() == "nil");
    // Connected in code and in the editor at once: both run.
    REQUIRE(f.scripts.run("local c = agr.find('Chest'); local n = 0; c:connect('locked', function() n = n + 1 end);"
                          "assert(c:emit('locked') == 2); assert(n == 1)", &f.scene));
    CHECK(f.scripts.field(score, "locked").value() == "true");
    // describe() lists the declared signals and the functions (the inspector's choices).
    const ScriptInfo info = f.scripts.describe("assets://chest.lua");
    CHECK(info.signals == std::vector<std::string>{"locked", "opened"});
    const ScriptInfo target = f.scripts.describe("assets://score.lua");
    CHECK(std::find(target.callbacks.begin(), target.callbacks.end(), "addGold") != target.callbacks.end());
}

TEST_CASE("gradual typing: ---@param / ---@return / ---@type checked on literals, never on unknown values") {
    using agr::script::checkTypes;
    const std::string good = R"(local M = { properties = { speed = 2 } }
---@param amount number
---@param who? string
---@return boolean
local function heal(amount, who)
    if amount > 0 then return true end
    return amount == 0 and who ~= nil
end

---@param dir "left"|"right"
---@param e Entity
function M:turn(dir, e) return dir end

---@type integer
local lives = 3
---@type string|nil
local title = nil

function M:onUpdate(dt)
    heal(5)
    heal(2.5, "potion")
    heal(dt * 2, self.name)       -- not literals: never judged
    self:turn("left", self.entity)
    lives = lives - 1
    lives = 2
    title = "Niveau 1"
    local s = "text --[[ not a comment ]] ---@param fake number"
    print([[ heal("not code") ]], s)
end
return M
)";
    const auto clean = checkTypes(good);
    for (const auto& w : clean) FAIL_CHECK("line ", w.line, ": ", w.message);

    const std::string bad = R"(---@param amount number
---@return boolean
local function heal(amount)
    if amount > 100 then return "too much" end
    return
end
---@param count integer
---@param name string
function spawn(count, name) end
---@type integer
local lives = "three"
lives = 2.5
heal("ten")
heal(1, 2)
spawn(1.5, "orc")
spawn(3, true)
spawn(3)
spawn(nil, "x")
---@param ghost number
function oops(real) end
)";
    const auto w = checkTypes(bad);
    std::vector<int> lines;
    for (const auto& x : w) lines.push_back(x.line);
    auto has = [&](int line, const char* text) {
        for (const auto& x : w)
            if (x.line == line && x.message.find(text) != std::string::npos) return true;
        return false;
    };
    CHECK(has(4, "retourne une chaîne"));
    CHECK(has(5, "ne retourne rien"));
    CHECK(has(11, "reçoit une chaîne"));
    CHECK(has(12, "nombre décimal"));
    CHECK(has(13, "'amount' attend number"));
    CHECK(has(14, "attend 1 argument"));
    CHECK(has(15, "'count' attend integer"));
    CHECK(has(16, "'name' attend string, reçoit un booléen"));
    CHECK(has(17, "'name' (string) manquant"));
    CHECK(has(18, "reçoit nil"));
    CHECK(has(20, "ghost"));
    CHECK_MESSAGE(w.size() == 11, w.size());

    // Inference: typed variables, parameters inside their function, annotated calls, operators.
    const std::string inferred = R"(---@param n integer
---@return string
local function label(n) return "x" .. n end
---@param s string
local function shout(s) return s end
---@param x number
---@return integer
local function half(x)
    shout(x)                 -- a number parameter is not a string
    x = "oops"               -- parameter reassigned with another type
    return x / 2             -- '/' gives a float, not an integer
end
---@type boolean
local ready = 1 < 2          -- fine: comparisons are booleans
---@type integer
local count = #"abc" + 1     -- fine: integer arithmetic
local name = label(3)
shout(label(3))              -- fine: label returns a string
shout(count)                 -- integer is not a string
shout(not ready)             -- boolean
shout("n=" .. count)         -- fine: concatenation is a string
shout(unknownThing + 1)      -- unknown operand: never judged
shout(ready and "a" or "b")  -- and / or: never judged
---@type string
local t = half(4)            -- integer returned
)";
    const auto iw = checkTypes(inferred);
    auto hasIn = [&](int line, const char* text) {
        for (const auto& x : iw)
            if (x.line == line && x.message.find(text) != std::string::npos) return true;
        return false;
    };
    CHECK(hasIn(9, "'s' attend string, reçoit une valeur number"));
    CHECK(hasIn(10, "'x' est de type number, reçoit une chaîne"));
    CHECK(hasIn(11, "doit retourner integer, retourne une valeur number"));
    CHECK(hasIn(19, "reçoit une valeur integer"));
    CHECK(hasIn(20, "reçoit une valeur boolean"));
    CHECK(hasIn(25, "'t' est de type string, reçoit une valeur integer"));
    CHECK(iw.size() == 6);

    // Through the engine's lint (editor warnings), sorted by line with the other checks.
    ScriptFixture f;
    const auto lint = f.scripts.lint("---@param n number\nlocal function f(n) end\nf('x')\nslef.y = 1\n", "t.lua");
    REQUIRE(lint.size() == 2);
    CHECK(lint[0].line == 3);
    CHECK(lint[0].message.find("attend number") != std::string::npos);
    CHECK(lint[1].line == 4);
}

TEST_CASE("lint: self fields never defined, unknown self methods and entity methods") {
    ScriptFixture f;
    const std::string good = "local M = { properties = { speed = 2 } }\n"
                             "function M:onStart() self.hits = 0 end\n"
                             "function M:hurt(n) self.hits = self.hits + n end\n"
                             "function M:onUpdate(dt)\n"
                             "    self:hurt(self.speed * dt)\n"
                             "    self.entity:setPosition(0, 0, 0)\n"
                             "    local e = self.entity\n"
                             "    e:translate(1, 0, 0)\n"
                             "end\n"
                             "return M\n";
    for (const auto& w : f.scripts.lint(good)) CHECK_MESSAGE(false, w.line, ": ", w.message);
    const std::string bad = "local M = { properties = { speed = 2 } }\n"
                            "function M:onUpdate(dt)\n"
                            "    agr.log(self.sped)\n"
                            "    self:jump()\n"
                            "    self.entity:setPositon(0, 0, 0)\n"
                            "end\n"
                            "return M\n";
    const auto w = f.scripts.lint(bad, "bad.lua");
    REQUIRE(w.size() == 3);
    CHECK(w[0].line == 3);
    CHECK(w[0].message.find("self.sped") != std::string::npos);
    CHECK(w[1].line == 4);
    CHECK(w[1].message.find("jump") != std::string::npos);
    CHECK(w[2].line == 5);
    CHECK(w[2].message.find("setPositon") != std::string::npos);
    // Fields that may come from elsewhere: no self-field warnings.
    CHECK(f.scripts.lint("local Base = require('base')\nlocal M = setmetatable({}, {__index = Base})\n"
                         "function M:onUpdate() agr.log(self.inherited) end\nreturn M\n")
              .empty());
    CHECK(f.scripts.lint("local M = {}\nfunction M:onStart() for k, v in pairs({a = 1}) do self[k] = v end end\n"
                         "function M:onUpdate() agr.log(self.a) end\nreturn M\n")
              .empty());
}

TEST_CASE("lint: every shipped template script passes the static checks") {
    ScriptFixture f;
    int scripts = 0;
    for (const auto& e : std::filesystem::recursive_directory_iterator(std::filesystem::path(AGR_SOURCE_DIR) / "editor/resources/templates")) {
        if (e.path().extension() != ".lua") continue;
        std::ifstream in(e.path(), std::ios::binary);
        const std::string code((std::istreambuf_iterator<char>(in)), {});
        INFO(e.path().string());
        for (const auto& w : f.scripts.lint(code, e.path().filename().string())) CHECK_MESSAGE(false, "line ", w.line, ": ", w.message);
        ++scripts;
    }
    CHECK(scripts >= 40);
}

TEST_CASE("data helpers: agr.json, agr.file (user://), agr.base64, agr.sha256") {
    ScriptFixture f;
    const fs::path user = f.root / "user";
    fs::create_directories(user);
    f.vfs.mount("user", std::make_unique<NativeFileProvider>(user.string(), false));
    const Status st = f.scripts.run(R"(
        local t = agr.json.decode('{"name":"Zoé","items":[1,2,3],"ok":true}')
        assert(t.name == "Zoé" and #t.items == 3 and t.ok == true)
        local back = agr.json.decode(agr.json.encode({score = 12, tags = {"a", "b"}}))
        assert(back.score == 12 and back.tags[2] == "b")
        local bad, err = agr.json.decode("{oops")
        assert(bad == nil and err)
        assert(agr.file.write("user://notes.txt", "bonjour"))
        assert(agr.file.exists("user://notes.txt"))
        assert(agr.file.read("user://notes.txt") == "bonjour")
        assert(not pcall(agr.file.write, "assets://x.txt", "no"))   -- game data is read-only
        assert(agr.base64.encode("Hello") == "SGVsbG8=")
        assert(agr.base64.decode("SGVsbG8=") == "Hello")
        assert(agr.sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
        assert(agr.sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
    )");
    CHECK_MESSAGE(st.ok(), (st ? "" : st.error().message));
    CHECK(fs::exists(user / "notes.txt"));
}

TEST_CASE("agr.http: the callback runs on the main thread with the response (here a refused connection)") {
    ScriptFixture f;
    f.write("assets://s/net.lua", R"(
local S = {}
function S:onStart()
    local e = self.entity
    self.id = agr.http.get("http://127.0.0.1:1/scores", function(r)
        e:setName(r.ok and "ok" or ("failed " .. r.status))
    end)
end
return S
)");
    f.scripted("Net", "assets://s/net.lua");
    bool done = false;
    for (int i = 0; i < 300 && !done; ++i) {
        f.update();
        done = !f.scene.findByName("failed 0").isNull();
        if (!done) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(done);
    CHECK(f.scripts.stats().errors == 0);
}

TEST_CASE("agr.ws: callbacks on the main thread; a refused connection calls onClose with the error, not onOpen") {
    ScriptFixture f;
    f.write("assets://s/ws.lua", R"(
local S = {}
function S:onStart()
    local e = self.entity
    self.id = agr.ws.connect("ws://127.0.0.1:1/live", {
        onOpen = function() e:setName("opened") end,
        onClose = function(code, err) if err ~= "" then e:setName("closed with error") end end,
    })
    if agr.ws.state(self.id) ~= "connecting" then e:setName("bad state") end
end
return S
)");
    f.scripted("Ws", "assets://s/ws.lua");
    bool done = false;
    for (int i = 0; i < 300 && !done; ++i) {
        f.update();
        done = !f.scene.findByName("closed with error").isNull();
        if (!done) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(done);
    CHECK(f.scene.findByName("opened").isNull());
    CHECK(f.scene.findByName("bad state").isNull());
    CHECK(f.scripts.stats().errors == 0);
}

TEST_CASE("declared signals: a misspelled name or a wrong argument type is reported once; correct use is silent") {
    struct Capture final : LogSink {
        std::vector<std::string> warnings;
        void write(const LogMessage& m) override {
            if (m.level == LogLevel::Warning) warnings.emplace_back(m.text);
        }
    };
    auto sink = std::make_shared<Capture>();
    Log::addSink(sink);
    ScriptFixture f;
    f.write("assets://s/door.lua", R"(
local Door = {}
Door.signals = { opened = {"entity"}, damaged = {"number", "string?"} }
function Door:onStart()
    local me = self.entity
    me:connect("opened", function(who) end)
    me:connect("opend", function() end)        -- typo
    me:emit("opened", me)                       -- fine
    me:emit("damaged", 5)                        -- fine (optional string omitted)
    me:emit("damaged", "lots")                   -- wrong type
    me:emit("damaged", "lots")                   -- reported only once
end
return Door
)");
    f.write("assets://s/free.lua", R"(
local Free = {}
function Free:onStart() self.entity:emit("anything", 1) end   -- no declarations: no checks
return Free
)");
    f.scripted("Door", "assets://s/door.lua");
    f.scripted("Free", "assets://s/free.lua");
    f.update();
    Log::removeSink(sink);
    auto count = [&](const std::string& needle) {
        return std::count_if(sink->warnings.begin(), sink->warnings.end(), [&](const std::string& w) { return w.find(needle) != std::string::npos; });
    };
    CHECK(count("'opend' is not declared") == 1);
    CHECK(count("declared: damaged, opened") == 1);
    CHECK(count("'damaged' argument 1: number expected, got string") == 1);
    CHECK(count("'opened'") == 0);
    CHECK(count("anything") == 0);
    CHECK(f.scripts.stats().errors == 0);
}

TEST_SUITE("script") {
TEST_CASE("lint: emit / connect / waitSignal of the entity's own undeclared signals are flagged with their line") {
    ScriptFixture f;
    const std::string code = "local Chest = {}\n"
                             "Chest.signals = { opened = {\"entity\", \"number\"}, locked = {} }\n"
                             "function Chest:onStart()\n"
                             "    self.entity:emit(\"opened\", self.entity, 3)\n"
                             "    self.entity:emit(\"opend\", self.entity, 3)\n"
                             "    self.entity:connect('locked', function() end)\n"
                             "    agr.start(function() agr.waitSignal(self.entity, \"lockd\") end)\n"
                             "end\n"
                             "return Chest\n";
    const auto issues = f.scripts.lint(code);
    REQUIRE(issues.size() == 2);
    CHECK(issues[0].line == 5);
    CHECK(issues[0].message.find("opend") != std::string::npos);
    CHECK(issues[0].message.find("locked, opened") != std::string::npos);
    CHECK(issues[1].line == 7);
    // Without a declaration nothing is checked (any name is allowed).
    CHECK(f.scripts.lint("local M = {}\nfunction M:onStart() self.entity:emit('anything') end\nreturn M\n").empty());
}
}

TEST_SUITE("script") {
TEST_CASE("agr.procgen: dungeon rooms all connected, one cave, WFC keeps the example's adjacencies; tilemap cells from Lua") {
    ScriptFixture f;
    registerRenderComponents();
    const auto map = f.scene.createEntity("Map");
    f.scene.registry().emplace<TilemapComponent>(map);
    const Status st = f.scripts.run(R"lua(
local function flood(g, sx, sy)   -- 4-connected floor cells reachable from (sx, sy)
    local seen, n, stack = {}, 0, { { sx, sy } }
    while #stack > 0 do
        local c = table.remove(stack)
        local x, y = c[1], c[2]
        local k = y * 10000 + x
        if g[y] and g[y][x] == 1 and not seen[k] then
            seen[k] = true ; n = n + 1
            stack[#stack + 1] = { x + 1, y } ; stack[#stack + 1] = { x - 1, y }
            stack[#stack + 1] = { x, y + 1 } ; stack[#stack + 1] = { x, y - 1 }
        end
    end
    return n
end
local function count(g, v) local n = 0 for _, row in ipairs(g) do for _, c in ipairs(row) do if c == v then n = n + 1 end end end return n end

local g, rooms = agr.procgen.dungeon(60, 40, { seed = 7, rooms = 10 })
assert(#g == 40 and #g[1] == 60)
assert(#rooms >= 6, "rooms placed: " .. #rooms)
assert(flood(g, rooms[1].cx, rooms[1].cy) == count(g, 1), "every floor cell reachable from the first room")
for x = 1, 60 do assert(g[1][x] == 0 and g[40][x] == 0, "border walls") end
local g2 = agr.procgen.dungeon(60, 40, { seed = 7, rooms = 10 })
assert(table.concat(g2[20], ",") == table.concat(g[20], ","), "same seed, same dungeon")

local cave = agr.procgen.caves(50, 30, { seed = 3 })
local floor = count(cave, 1)
assert(floor > 300, "a real cave: " .. floor)
local fx, fy
for y, row in ipairs(cave) do for x, c in ipairs(row) do if c == 1 and not fx then fx, fy = x, y end end end
assert(flood(cave, fx, fy) == floor, "one connected cave")

-- WFC: water (1) never touches sand (3) directly, grass (2) is always between.
local sample = {
    { 1, 1, 2, 3, 3 },
    { 1, 1, 2, 3, 3 },
    { 2, 2, 2, 2, 2 },
    { 3, 3, 2, 1, 1 },
    { 3, 3, 2, 1, 1 },
}
local out = assert(agr.procgen.wfc(sample, 24, 16, { seed = 11, attempts = 30 }), "WFC found a map")
assert(#out == 16 and #out[1] == 24)
local kinds = {}
for y = 1, 16 do
    for x = 1, 24 do
        local v = out[y][x]
        kinds[v] = true
        if x < 24 then local r = out[y][x + 1] assert(not ((v == 1 and r == 3) or (v == 3 and r == 1)), "water next to sand") end
        if y < 16 then local u = out[y + 1][x] assert(not ((v == 1 and u == 3) or (v == 3 and u == 1)), "water above sand") end
    end
end
assert(kinds[1] and kinds[2] and kinds[3], "all three tiles used")

-- Tilemap cells.
local m = agr.find("Map")
m:setTiles(rooms and g, { [0] = 5, [1] = -1 })
local w, h = m:tilemapSize()
assert(w == 60 and h == 40)
assert(m:tile(1, 1) == 5 and m:tile(rooms[1].cx, rooms[1].cy) == -1)
m:setTile(2, 2, 9) ; assert(m:tile(2, 2) == 9)
assert(m:tile(0, 0) == -1 and m:tile(999, 1) == -1)

-- Coherent noise and Poisson disks.
local a, b = agr.procgen.noise(1.3, 2.7, 5), agr.procgen.noise(1.3, 2.7, 5)
assert(a == b and a >= -1 and a <= 1, "noise is seeded and bounded")
assert(agr.procgen.noise(1.3, 2.7, 6) ~= a, "another seed, another field")
assert(math.abs(agr.procgen.noise(3, 4)) < 1e-6, "zero on the lattice")
local f = agr.procgen.fbm(0.4, 0.9, 2, 6) ; assert(f >= -1 and f <= 1)
local r = agr.procgen.ridged(0.4, 0.9, 2) ; assert(r >= 0 and r <= 1)
assert(math.abs(agr.procgen.noise3(0.5, 0.25, 0.75, 3)) <= 1)
local f1, f2, id = agr.procgen.cellular(2.5, 7.25, 4) ; assert(f1 <= f2 and math.type(id) == "integer")
local pts = agr.procgen.poisson(20, 10, 1.5, 9)
assert(#pts > 20)
for i = 1, #pts do
    for j = i + 1, #pts do
        local dx, dy = pts[i].x - pts[j].x, pts[i].y - pts[j].y
        assert(dx * dx + dy * dy >= 1.5 * 1.5 - 1e-4, "points too close")
    end
end
)lua", &f.scene);
    CHECK_MESSAGE(st, (st ? std::string() : st.error().message));
    CHECK(f.scene.registry().get<TilemapComponent>(map).width == 60);
    CHECK_FALSE(f.scripts.run("agr.procgen.wfc({}, 5, 5)", &f.scene));
}
}
