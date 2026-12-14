#include "agr/script/Rewind.hpp"
#include "agr/script/ScriptPlugin.hpp"

#include "agr/net/NetPlugin.hpp"

#include "agr/audio/AudioPlugin.hpp"
#include "agr/ui/UIPlugin.hpp"
#include "agr/animation/AnimationPlugin.hpp"
#include "agr/physics2d/Physics2DPlugin.hpp"
#include "agr/navigation/NavigationPlugin.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/script/ScriptComponent.hpp"

namespace agr {

PluginInfo ScriptPlugin::info() const {
    return {"Script", "1.0", "Lua 5.4 gameplay scripts", "Superessence Studio", {}};
}

Status ScriptPlugin::onLoad(Engine& engine) {
    registerScriptComponent();
    registerRewindComponent();
    m_engine = &engine;
    m_scripts = std::make_unique<ScriptEngine>(engine.vfs());
    m_scripts->setInput(&engine.input());
    m_scripts->setDedicatedServer(engine.config().dedicatedServer);
    m_scripts->setGestures(&engine.gestures());
    m_scripts->setActions(&engine.actions());
    m_scripts->setLocalization(&engine.localization(), [&engine](std::string_view code) { return engine.setLanguage(code); });
    m_scripts->setPlatform(&engine.platform());
    m_scripts->setSaveStore(&engine.save());
    m_scripts->setSceneLoader([&engine](std::string uri) { engine.requestScene(std::move(uri)); });
    ScriptEngine::AsyncSceneLoading async;
    async.begin = [&engine](std::string uri, bool autoSwitch) { engine.beginSceneLoad(std::move(uri), autoSwitch); };
    async.state = [&engine](float& progress, std::string& status, std::string& error) {
        const Engine::SceneLoadState st = engine.sceneLoadState();
        progress = st.progress;
        status = st.ready ? "ready" : st.failed ? "failed" : st.loading ? "loading" : "none";
        error = st.error;
    };
    async.switchNow = [&engine] { engine.switchToLoadedScene(); };
    m_scripts->setAsyncSceneLoading(std::move(async));
    m_scripts->setTimeControl([&engine](double s) { engine.setTimeScale(s); }, [&engine] { return engine.time().timeScale; });
    engine.registerService<ScriptPlugin>(this);
    m_collisions = engine.events().subscribe<Collision2DEvent>([this](const Collision2DEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchCollision(m_engine->scene(), e);
    });
    m_collisions3D = engine.events().subscribe<Collision3DEvent>([this](const Collision3DEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchCollision(m_engine->scene(), e);
    });
    m_breaks2D = engine.events().subscribe<JointBreak2DEvent>([this](const JointBreak2DEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchJointBreak(m_engine->scene(), e.entity, e.force);
    });
    m_breaks3D = engine.events().subscribe<JointBreak3DEvent>([this](const JointBreak3DEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchJointBreak(m_engine->scene(), e.entity, e.force);
    });
    m_damage3D = engine.events().subscribe<Damage3DEvent>([this](const Damage3DEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchDamage(m_engine->scene(), e);
    });
    m_uiClicks = engine.events().subscribe<UIClickEvent>([this](const UIClickEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchUI(m_engine->scene(), e);
    });
    m_uiValues = engine.events().subscribe<UIValueChangedEvent>([this](const UIValueChangedEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchUI(m_engine->scene(), e);
    });
    m_uiTexts = engine.events().subscribe<UITextEvent>([this](const UITextEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchUI(m_engine->scene(), e);
    });
    m_animEvents = engine.events().subscribe<AnimationEvent>([this](const AnimationEvent& e) {
        if (m_running && !m_paused && m_engine) m_scripts->dispatchAnimation(m_engine->scene(), e);
    });
    return {};
}

void ScriptPlugin::onUnload(Engine& engine) {
    engine.events().unsubscribe(m_collisions);
    engine.events().unsubscribe(m_collisions3D);
    engine.events().unsubscribe(m_breaks2D);
    engine.events().unsubscribe(m_breaks3D);
    engine.events().unsubscribe(m_damage3D);
    engine.events().unsubscribe(m_uiClicks);
    engine.events().unsubscribe(m_uiValues);
    engine.events().unsubscribe(m_uiTexts);
    engine.events().unsubscribe(m_animEvents);
    engine.registerService<ScriptPlugin>(nullptr);
    if (auto* net = engine.service<NetPlugin>()) {
        net->replicator().setRpcHandler(nullptr);
        net->replicator().setInputHandler(nullptr);
    }
    m_scripts.reset();
    m_engine = nullptr;
}

void ScriptPlugin::bindPhysics(Engine& engine) {
    // The physics plugins may be registered after this one: looked up lazily.
    auto* p2 = engine.service<Physics2DPlugin>();
    auto* p3 = engine.service<Physics3DPlugin>();
    m_scripts->setPhysics2D(p2 ? &p2->world() : nullptr);
    m_scripts->setPhysics3D(p3 ? &p3->world() : nullptr);
    auto* nav = engine.service<NavigationPlugin>();
    m_scripts->setNavigation(nav ? &nav->navigation() : nullptr);
    auto* audio = engine.service<AudioPlugin>();
    m_scripts->setAudio(audio ? &audio->audio() : nullptr);
    auto* ui = engine.service<UIPlugin>();
    m_scripts->setUI(ui ? &ui->ui() : nullptr);
    auto* anim = engine.service<AnimationPlugin>();
    m_scripts->setAnimation(anim ? &anim->animation() : nullptr);
    m_net = engine.service<NetPlugin>();
    m_scripts->setNet(m_net ? &m_net->session() : nullptr);
    m_scripts->setReplicator(m_net ? &m_net->replicator() : nullptr);
    if (m_net)
        m_net->replicator().setRpcHandler([this](Scene& scene, ecs::Entity e, const std::string& fn, const nlohmann::json& args, u32 sender) {
            if (m_scripts) m_scripts->callRpc(scene, e, fn, args.dump(), sender);
        });
    if (m_net)
        m_net->replicator().setInputHandler([this](Scene& scene, ecs::Entity e, const nlohmann::json& input, float dt) {
            if (m_scripts) m_scripts->callNetInput(scene, e, input.dump(), dt);
        });
}

void ScriptPlugin::setRunning(bool running) {
    if (m_running && !running && m_scripts) {
        m_scripts->reset();
        if (m_net) m_net->session().close();  // the game stopped (editor): leave its session
    }
    m_running = running;
}

void ScriptPlugin::onFixedUpdate(Engine& engine, const FrameTime& time) {
    if (!m_running || m_paused) return;
    // Physics may have been registered after this plugin: look it up lazily.
    bindPhysics(engine);
    m_scripts->fixedUpdate(engine.scene(), time);
}

void ScriptPlugin::onUpdate(Engine& engine, const FrameTime& time) {
    if (m_hotReload) {
        m_reloadTimer += time.unscaledDeltaSeconds;
        if (m_reloadTimer >= 0.5) {
            m_reloadTimer = 0.0;
            m_scripts->reloadChanged();
        }
    }
    if (!m_running || m_paused) return;
    bindPhysics(engine);
    m_scripts->setScreenSize(engine.platform().windowSize());
    m_scripts->update(engine.scene(), time);
}

} // namespace agr
