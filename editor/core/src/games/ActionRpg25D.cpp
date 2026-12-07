// "Les Échos d'Ombreval" — a complete 2.5D action-RPG: five regions side by side in one scene (a
// village hub, a forest, mines, a sanctuary, the Guardian's lair), 3D ground, houses and walls seen
// from a tilted camera, 2D sprite characters leaning toward it. Hero with health, mana, experience
// and levels, a three-hit sword combo, a dodge roll, a magic bolt and potions; villagers to talk
// to, a main quest and two side quests, a forge and a shop, shrines (rest, save, fast travel),
// gates opened by the Echoes, a two-phase boss, journal, options, saved progress.
// The world is data (regions() below); games/scripts/ombre_*.lua run the game.
#include <cctype>
#include <cmath>
#include <map>
#include <vector>

#include "../GameTemplates.hpp"
#include "agr/animation/AnimationSystem.hpp"
#include "agr/navigation/NavigationComponents.hpp"
#include "agr/twod/SpriteAnimator.hpp"

namespace agr::editor::games {

namespace {

constexpr float kSpacing = 90.0f, kHalfW = 22.0f, kHalfD = 12.0f;
constexpr float kLean = -38.0f;  // sprites lean back toward the camera (its pitch)
constexpr int kRegionCount = 5;

struct Spot {
    float x, z;
};
struct Named {
    const char* what;  // kind of enemy / npc id / sign text
    float x, z;
};
struct Box {  // a solid block: center on the ground, size, color
    float x, z, w, d, h;
    Vec4 color;
    bool roof = false;  // houses get a darker roof slab
};

struct Region {
    const char* name;
    Vec4 floor, wall, light;
    const char* floorTexture;
    std::vector<Box> blocks;
    std::vector<Spot> trees, bushes, crystals, pillars;
    std::vector<Spot> coins, potions, herbs, shards;
    std::vector<Spot> pots, chests, spikes, plates;
    std::vector<Named> signs, npcs, foes;
    Spot echo{0.0f, 0.0f};
    bool hasEcho = false;
    Spot well{0.0f, 0.0f};
    bool hasWell = false;
    Spot campfire{0.0f, 0.0f};
    bool hasCampfire = false;
};

const Vec4 kPlaster{0.92f, 0.86f, 0.74f, 1.0f}, kTimber{0.62f, 0.45f, 0.32f, 1.0f}, kStone{0.62f, 0.6f, 0.58f, 1.0f};

const std::vector<Region>& regions() {
    static const std::vector<Region> r = [] {
        std::vector<Region> v(kRegionCount);
        {  // 1. the village: the hub with the elder, the smith, the merchant
            Region& a = v[0];
            a.name = "Village de Brumeval";
            a.floor = {0.62f, 0.78f, 0.45f, 1};
            a.wall = {0.7f, 0.62f, 0.5f, 1};
            a.light = {1.0f, 0.8f, 0.5f, 1};
            a.floorTexture = "assets://terrain/grass.png";
            a.blocks = {{-13, -8, 7, 4.5f, 2.6f, kPlaster, true}, {-2, -9, 6, 4, 2.4f, kTimber, true}, {11, -8, 8, 4.5f, 2.8f, kStone, true},
                        {-13, 7.5f, 6, 3.5f, 2.4f, kPlaster, true}, {14, 7.5f, 6, 3.5f, 2.4f, kTimber, true},
                        {4.5f, 4.2f, 3.2f, 1.0f, 0.9f, {0.55f, 0.38f, 0.25f, 1}},   // Lio's stall
                        {14.5f, -4.6f, 1.4f, 1.0f, 1.0f, {0.3f, 0.3f, 0.32f, 1}}};  // Bram's anvil
            a.trees = {{-20, -10}, {-20, 9}, {20, -10}, {20, 10}, {-7, 10}, {7, 10.5f}, {-20, 0.5f}};
            a.bushes = {{-9, -5}, {5, -5.5f}, {-16, 4}, {18, 4}, {0, 9}};
            a.coins = {{-18, -6}, {18, -2}, {-4, 10}};
            a.pots = {{-9.5f, -6}, {-9, 5.5f}, {9, 5.5f}, {16, -5}};
            a.chests = {{19, 8}};
            a.signs = {{"Brumeval — Village. À l'est : le Bois des Murmures.", 18, 3}, {"Le sanctuaire guérit, sauvegarde et permet de voyager.", -16, -3}};
            a.npcs = {{"elder", -4, -3}, {"smith", 12.5f, -4.5f}, {"merchant", 4.5f, 3}};
            a.well = {0.0f, -1.5f};
            a.hasWell = true;
            a.campfire = {-6, 4};
            a.hasCampfire = true;
        }
        {  // 2. the forest: slimes and wolves, moon herbs, first Echo
            Region& a = v[1];
            a.name = "Bois des Murmures";
            a.floor = {0.42f, 0.62f, 0.36f, 1};
            a.wall = {0.42f, 0.38f, 0.3f, 1};
            a.light = {0.7f, 1.0f, 0.6f, 1};
            a.floorTexture = "assets://terrain/grass.png";
            a.trees = {{-14, -8}, {-10, 6}, {-6, -4}, {-2, 9}, {1, -9}, {4, 2}, {8, -6}, {10, 8}, {14, -2}, {16, 6}, {-17, 9}, {19, -9},
                       {-12, -1}, {6, 10}, {12, -10}};
            a.bushes = {{-8, -9}, {-3, 4}, {7, -2}, {13, 3}, {18, 9}, {-15, 3}};
            a.coins = {{-9, -7}, {-1, 5}, {9, 3}, {17, -6}, {3, -6}};
            a.potions = {{-18, -9}};
            a.herbs = {{-16, 7}, {-4, -10}, {3, 8}, {11, -8}, {18, 2}};
            a.pots = {{-19, 5}, {15, 9}};
            a.chests = {{-1, -10}, {20, 9}};
            a.signs = {{"Les herbes de lune brillent la nuit... et ici, tout le temps.", -15, -3}};
            a.foes = {{"slime", -8, 2}, {"slime", -2, -6}, {"slime", 6, 6}, {"wolf", 2, -2}, {"wolf", 10, -3}, {"wolf", 12, 5}, {"slime", 16, -6},
                      {"wolf", 17, 1}};
            a.echo = {19, -3};
            a.hasEcho = true;
        }
        {  // 3. the mines: bats, archers, brutes, spike traps, amberiron shards, second Echo
            Region& a = v[2];
            a.name = "Mines d'Ambrefer";
            a.floor = {0.55f, 0.5f, 0.48f, 1};
            a.wall = {0.5f, 0.45f, 0.42f, 1};
            a.light = {1.0f, 0.6f, 0.3f, 1};
            a.floorTexture = "assets://terrain/rock.png";
            a.pillars = {{-10, -5}, {-10, 5}, {0, -6}, {0, 6}, {10, -5}, {10, 5}};
            a.crystals = {{-17, -9}, {-5, 10}, {6, -10}, {18, 9}, {15, -9}};
            a.coins = {{-14, 8}, {-6, -8}, {4, 8}, {13, 0}, {19, -6}};
            a.potions = {{-3, 0}};
            a.shards = {{-13, -9}, {5, 10}, {20, -9}};
            a.pots = {{-19, 9}, {-18, -9}, {16, 10}};
            a.chests = {{8, -10}};
            a.spikes = {{-6, -2}, {-6, 0}, {-6, 2}, {5, -2}, {5, 0}, {5, 2}, {15, 5}, {15, 7}};
            a.signs = {{"Les pics sortent après avoir tremblé. Roulez au bon moment !", -15, 2}};
            a.foes = {{"bat", -12, 0}, {"slime", -3, 4}, {"archer", 3, -8}, {"bat", 7, 4}, {"brute", 12, 0}, {"archer", 18, 6}, {"bat", 16, -4},
                      {"brute", 1, 2}};
            a.echo = {20, 0};
            a.hasEcho = true;
        }
        {  // 4. the sanctuary: mages, archers, the plates puzzle, third Echo
            Region& a = v[3];
            a.name = "Sanctuaire des Échos";
            a.floor = {0.58f, 0.54f, 0.7f, 1};
            a.wall = {0.66f, 0.62f, 0.78f, 1};
            a.light = {0.7f, 0.55f, 1.0f, 1};
            a.floorTexture = "assets://terrain/rock.png";
            a.pillars = {{-12, -6}, {-12, 6}, {12, -6}, {12, 6}, {-4, -9}, {4, -9}};
            a.crystals = {{-18, 9}, {18, -9}, {0, 10}};
            a.coins = {{-16, -6}, {-8, 8}, {8, 8}, {16, 0}, {0, -6}};
            a.potions = {{-18, -9}, {19, 9}};
            a.pots = {{-19, 5}, {19, -5}};
            a.chests = {{0, -10}};
            a.plates = {{-2, -2}, {2, -2}, {-2, 2}, {2, 2}};
            a.signs = {{"Allumez les quatre dalles. Chaque pas inverse une dalle et ses voisines.", -6, 0}};
            a.foes = {{"mage", -8, -4}, {"archer", -14, 9}, {"mage", 8, 4}, {"wolf", 6, -5}, {"archer", 16, -8}, {"mage", 15, 6}, {"wolf", -6, 6}};
            a.echo = {0, 0};
            a.hasEcho = true;
        }
        {  // 5. the Guardian's lair
            Region& a = v[4];
            a.name = "Antre du Gardien";
            a.floor = {0.62f, 0.42f, 0.36f, 1};
            a.wall = {0.6f, 0.4f, 0.34f, 1};
            a.light = {1.0f, 0.45f, 0.25f, 1};
            a.floorTexture = "assets://terrain/dirt.png";
            a.pillars = {{-9, -6}, {-9, 6}, {9, -6}, {9, 6}};
            a.crystals = {{-19, -9}, {-19, 9}};
            a.potions = {{-18, 0}};
            a.pots = {{-19, -5}, {-19, 5}};
            a.foes = {{"boss", 8, 0}};
        }
        return v;
    }();
    return r;
}

ecs::Entity block(Builder& b, const std::string& name, Vec3 center, Vec3 size, Vec4 color, const char* texture, ecs::Entity parent) {
    const auto e = b.mesh(name, PrimitiveMesh::Cube, center, size, color, parent);
    auto& mr = b.reg.get<MeshRendererComponent>(e);
    mr.texture = texture;
    mr.uvScale = {std::max(1.0f, std::max(size.x, size.z) / 2.0f), std::max(1.0f, size.y / 2.0f)};
    mr.roughness = 0.85f;
    b.reg.emplace<RigidBodyComponent>(e).type = BodyType3D::Static;
    b.reg.emplace<ColliderComponent>(e);  // unit box scaled by the transform
    return e;
}

/// Skeletons of tools/generate_ombreval_models.py: name, parent index, translation relative to the
/// parent. The entities below "Model" mirror the glTF nodes so the skin and the clips find them.
struct JointDef {
    const char* name;
    int parent;
    Vec3 local;
};
constexpr JointDef kHumanoid[] = {{"Hips", -1, {0.0f, 0.50f, 0.0f}},  {"Spine", 0, {0.0f, 0.22f, 0.0f}}, {"Head", 1, {0.0f, 0.28f, 0.0f}},
                                  {"ArmL", 1, {0.31f, 0.18f, 0.0f}},  {"ArmR", 1, {-0.31f, 0.18f, 0.0f}},
                                  {"LegL", 0, {0.13f, -0.04f, 0.0f}}, {"LegR", 0, {-0.13f, -0.04f, 0.0f}}};
constexpr JointDef kWolf[] = {{"Body", -1, {0.0f, 0.55f, 0.0f}},     {"Head", 0, {0.0f, 0.13f, 0.42f}},    {"LegFL", 0, {0.14f, -0.10f, 0.28f}},
                              {"LegFR", 0, {-0.14f, -0.10f, 0.28f}}, {"LegBL", 0, {0.14f, -0.10f, -0.28f}}, {"LegBR", 0, {-0.14f, -0.10f, -0.28f}},
                              {"Tail", 0, {0.0f, 0.07f, -0.42f}}};
constexpr JointDef kBat[] = {{"Body", -1, {0.0f, 0.0f, 0.0f}}, {"WingL", 0, {0.12f, 0.05f, 0.0f}}, {"WingR", 0, {-0.12f, 0.05f, 0.0f}}};

std::string modelUri(const std::string& file) { return "assets://games/ombre/models/" + file + ".glb"; }

bool animated(const std::string& file) {
    return file == "hero" || file == "elder" || file == "smith" || file == "merchant" || file == "skeleton" || file == "mage" || file == "golem" ||
           file == "guardian" || file == "wolf" || file == "bat";
}

/// A 3D model of tools/generate_ombreval_models.py on a "Sprite" pivot (the name the scripts look
/// for: squash, bob, facing, tint), feet at the parent's origin. Skinned characters get their
/// joints and an Animator (parameter "speed", trigger "attack") on the pivot.
ecs::Entity model3d(Builder& b, ecs::Entity parent, const std::string& file, float scale, Vec4 tint = {1, 1, 1, 1}) {
    auto& reg = b.reg;
    const auto pivot = b.entity("Sprite", {}, parent);
    const auto model = b.entity("Model", {}, pivot);
    reg.get<TransformComponent>(model).scale = Vec3{scale};
    const bool rig = animated(file);
    auto mesh = [&](const char* name, int index, Vec3 pos) {
        const auto e = b.entity(name, pos, model);
        auto& mr = reg.emplace<MeshRendererComponent>(e);
        mr.model = modelUri(file);
        mr.meshIndex = index;
        mr.skin = rig ? 0 : -1;
        mr.color = tint;
        return e;
    };
    if (file == "chest") {
        mesh("Base", 0, {});
        mesh("Lid", 1, {0.0f, 0.555f, -0.325f});  // hinge: back top edge (ombre_prop.lua opens it)
    } else {
        mesh("Skin", 0, {});
    }
    if (rig) {
        const JointDef* defs = file == "wolf" ? kWolf : file == "bat" ? kBat : kHumanoid;
        const usize count = file == "wolf" ? std::size(kWolf) : file == "bat" ? std::size(kBat) : std::size(kHumanoid);
        std::vector<ecs::Entity> joints(count);
        for (usize j = 0; j < count; ++j) joints[j] = b.entity(defs[j].name, defs[j].local, defs[j].parent < 0 ? model : joints[static_cast<usize>(defs[j].parent)]);
        reg.emplace<AnimatorComponent>(pivot).controller = "assets://games/ombre/models/" + file + ".agrctrl";
    }
    return pivot;
}

/// Sprite lying on the ground (shadows, plates, danger zones).
ecs::Entity flat(Builder& b, const std::string& name, ecs::Entity parent, const std::string& texture, Vec2 size, Vec4 color, float y = 0.02f) {
    const auto s = b.entity(name, {0.0f, y, 0.0f}, parent);
    b.reg.get<TransformComponent>(s).rotation = math::Quat::fromEuler({math::radians(-90.0f), 0.0f, 0.0f});
    auto& sr = b.reg.emplace<SpriteRendererComponent>(s);
    sr.texture = texture;
    sr.size = size;
    sr.color = color;
    sr.sortingLayer = 0;
    return s;
}

ecs::Entity groundShadow(Builder& b, ecs::Entity parent, float size, float alpha = 0.55f) {
    return flat(b, "Shadow", parent, "assets://games/shadow.png", {size, size * 0.75f}, {1.0f, 1.0f, 1.0f, alpha});
}

/// Static round obstacle (tree trunk, well, shrine) without a mesh.
void post(Builder& b, ecs::Entity e, float radius) {
    auto& c = b.reg.emplace<ColliderComponent>(e);
    c.shape = ColliderShape3D::Capsule;
    c.radius = radius;
    c.height = 2.0f;
    c.offset = {0.0f, 1.0f, 0.0f};
}

ecs::Entity pointLight(Builder& b, ecs::Entity e, Vec4 color, float intensity, float range) {
    auto& l = b.reg.emplace<PointLightComponent>(e);
    l.color = color;
    l.intensity = intensity;
    l.range = range;
    return e;
}

void fire(Builder& b, ecs::Entity e, Vec4 from, Vec4 to, float size, float rate) {
    auto& f = b.reg.emplace<ParticleEmitter3DComponent>(e);
    f.rate = rate;
    f.maxParticles = 50;
    f.lifetimeMin = 0.4f;
    f.lifetimeMax = 0.9f;
    f.speedMin = 0.6f;
    f.speedMax = 1.3f;
    f.shape = EmitterShape3D::Cone;
    f.coneAngle = math::radians(15.0f);
    f.startColor = from;
    f.endColor = to;
    f.startSize = size;
    f.endSize = size * 0.25f;
    f.additive = true;
}

/// Model file and scale of each enemy kind.
std::pair<const char*, float> foeModel(const std::string& kind) {
    if (kind == "bat") return {"bat", 1.6f};
    if (kind == "archer") return {"skeleton", 1.15f};
    if (kind == "brute") return {"golem", 1.5f};
    if (kind == "wolf") return {"wolf", 1.3f};
    if (kind == "mage") return {"mage", 1.25f};
    if (kind == "boss") return {"guardian", 2.8f};
    if (kind == "minion") return {"skeleton", 0.8f};
    return {"slime", 1.1f};
}

ecs::Entity enemy(Builder& b, const std::string& name, ecs::Entity parent, Vec3 pos, const std::string& kind) {
    const auto e = b.entity(name, pos, parent);
    const bool bat = kind == "bat", boss = kind == "boss";
    const float size = boss ? 4.6f : kind == "brute" ? 2.2f : kind == "wolf" ? 1.6f : kind == "mage" ? 1.9f : kind == "archer" ? 1.7f
                     : bat ? 1.3f : kind == "minion" ? 0.9f : 1.2f;
    groundShadow(b, e, boss ? 3.8f : size * 0.85f, bat ? 0.35f : 0.55f);
    const auto [file, scale] = foeModel(kind);
    model3d(b, e, file, scale, kind == "minion" ? Vec4{0.7f, 0.6f, 0.9f, 1.0f} : Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    if (boss) flat(b, "Telegraph", e, "assets://games/disc.png", {7.0f, 7.0f}, {1.0f, 0.2f, 0.1f, 0.0f}, 0.03f);  // the slam's danger zone
    if (!bat) {
        auto& agent = b.reg.emplace<NavAgentComponent>(e);
        agent.speed = boss ? 3.0f : kind == "wolf" ? 4.2f : kind == "brute" ? 1.8f : kind == "mage" ? 2.0f : kind == "archer" ? 2.2f : 2.4f;
        agent.stoppingDistance = boss ? 1.6f : 0.5f;
        agent.faceMovement = false;
    }
    b.script(e, "assets://games/scripts/ombre_enemy.lua", "{\"kind\": \"" + kind + "\"}");
    return e;
}

ecs::Entity prop(Builder& b, const std::string& name, ecs::Entity parent, Vec3 pos, const std::string& kind, const std::string& extra = {}) {
    const auto e = b.entity(name, pos, parent);
    b.script(e, "assets://games/scripts/ombre_prop.lua", "{\"kind\": \"" + kind + "\"" + extra + "}");
    return e;
}

std::string jsonText(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}

void buildRegion(Builder& b, ecs::Entity world, int k, const Region& a) {
    auto& reg = b.reg;
    const float cx = static_cast<float>(k) * kSpacing;
    const auto area = b.entity("Region " + std::to_string(k + 1), {cx, 0.0f, 0.0f}, world);
    const char* rock = "assets://terrain/rock.png";
    block(b, "Floor", {0.0f, -0.5f, 0.0f}, {kHalfW * 2.0f + 8.0f, 1.0f, kHalfD * 2.0f}, a.floor, a.floorTexture, area);
    block(b, "Wall N", {0.0f, 1.25f, -kHalfD - 0.5f}, {kHalfW * 2.0f + 2.0f, 2.5f, 1.0f}, a.wall, rock, area);
    block(b, "Wall S", {0.0f, 0.35f, kHalfD + 0.5f}, {kHalfW * 2.0f + 2.0f, 0.7f, 1.0f}, a.wall, rock, area);  // low: the camera sees over it
    // West / east walls with a 5 m doorway (none at the ends of the world).
    for (int side = -1; side <= 1; side += 2) {
        const float x = side * (kHalfW + 0.5f);
        const bool open = side < 0 ? k > 0 : k < kRegionCount - 1;
        const char* tag = side < 0 ? "W" : "E";
        if (!open) {
            block(b, std::string("Wall ") + tag, {x, 1.25f, 0.0f}, {1.0f, 2.5f, kHalfD * 2.0f}, a.wall, rock, area);
            continue;
        }
        block(b, std::string("Wall ") + tag + "1", {x, 1.25f, -7.25f}, {1.0f, 2.5f, 9.5f}, a.wall, rock, area);
        block(b, std::string("Wall ") + tag + "2", {x, 0.35f, 7.25f}, {1.0f, 0.7f, 9.5f}, a.wall, rock, area);
        if (side > 0) {  // the gate to the next region (opened by the quest / the Echoes)
            const auto gate = block(b, "Gate", {x, 1.3f, 0.0f}, {0.6f, 2.6f, 5.0f}, {0.55f, 0.75f, 1.0f, 1.0f}, "", area);
            auto& mr = reg.get<MeshRendererComponent>(gate);
            mr.metallic = 0.5f;
        }
        const auto lantern = b.entity(std::string("Door Light ") + tag, {x - side * 1.2f, 2.2f, -3.0f}, area);
        pointLight(b, lantern, a.light, 4.0f, 6.0f);
    }
    // Shrine near the west entrance: rest, save, fast travel.
    {
        const auto s = prop(b, "Shrine", area, {-kHalfW + 4.0f, 0.0f, -5.0f}, "shrine");
        groundShadow(b, s, 2.0f, 0.5f);
        model3d(b, s, "shrine", 1.1f);
        post(b, s, 0.6f);
        pointLight(b, s, {0.5f, 0.8f, 1.0f, 1.0f}, 4.0f, 6.0f);
    }
    int n = 0;
    for (const Box& h : a.blocks) {
        ++n;
        const auto e = block(b, (h.roof ? "House " : "Block ") + std::to_string(n), {h.x, h.h * 0.5f, h.z}, {h.w, h.h, h.d}, h.color, "", area);
        if (h.roof) {
            const auto roof = b.entity("Roof", {0.0f, 0.5f, 0.0f}, e);  // gable roof model (unit size, scaled with the house)
            reg.get<TransformComponent>(roof).scale = {1.16f, 0.42f, 1.24f};
            auto& rm = reg.emplace<MeshRendererComponent>(roof);
            rm.model = modelUri("roof");
            const auto door = b.mesh("Door", PrimitiveMesh::Cube, {0.0f, -0.18f, 0.51f}, {0.16f, 0.62f, 0.02f}, {0.35f, 0.22f, 0.14f, 1.0f}, e);
            reg.get<MeshRendererComponent>(door).castShadows = false;
            for (int w = -1; w <= 1; w += 2) {
                const auto win = b.mesh("Window", PrimitiveMesh::Cube, {w * 0.3f, 0.08f, 0.51f}, {0.12f, 0.2f, 0.02f}, {1.0f, 0.85f, 0.5f, 1.0f}, e);
                reg.get<MeshRendererComponent>(win).castShadows = false;
            }
        }
    }
    n = 0;
    for (const Spot& p : a.pillars)
        block(b, "Pillar " + std::to_string(++n), {p.x, 1.6f, p.z}, {1.3f, 3.2f, 1.3f}, a.wall, rock, area);
    const auto decor = b.entity("Decor", {}, area);
    n = 0;
    for (const Spot& t : a.trees) {
        const auto e = b.entity("Tree " + std::to_string(++n), {t.x, 0.0f, t.z}, decor);
        groundShadow(b, e, 2.6f, 0.5f);
        model3d(b, e, k == 1 && n % 2 == 0 ? "pine" : "tree", 1.0f + 0.12f * static_cast<float>(n % 3));
        b.reg.get<TransformComponent>(e).rotation = math::Quat::fromEuler({0.0f, static_cast<float>(n) * 1.7f, 0.0f});
        post(b, e, 0.45f);
    }
    n = 0;
    for (const Spot& t : a.bushes) {
        const auto e = b.entity("Bush " + std::to_string(++n), {t.x, 0.0f, t.z}, decor);
        groundShadow(b, e, 1.2f, 0.4f);
        model3d(b, e, "bush", 0.9f);
        b.reg.get<TransformComponent>(e).rotation = math::Quat::fromEuler({0.0f, static_cast<float>(n) * 2.3f, 0.0f});
    }
    n = 0;
    for (const Spot& t : a.crystals) {
        const auto e = b.entity("Crystal " + std::to_string(++n), {t.x, 0.0f, t.z}, decor);
        model3d(b, e, "crystal", 1.2f);
        b.reg.get<TransformComponent>(e).rotation = math::Quat::fromEuler({0.0f, static_cast<float>(n) * 1.3f, 0.0f});
        pointLight(b, e, a.light, 3.0f, 5.0f);
    }
    if (a.hasWell) {
        const auto e = b.entity("Well", {a.well.x, 0.0f, a.well.z}, decor);
        groundShadow(b, e, 2.4f, 0.5f);
        model3d(b, e, "well", 1.0f);
        post(b, e, 1.0f);
    }
    if (a.hasCampfire) {
        const auto e = b.entity("Campfire", {a.campfire.x, 0.0f, a.campfire.z}, decor);
        model3d(b, e, "campfire", 1.0f);
        const auto flame = b.entity("Flame", {0.0f, 0.5f, 0.0f}, e);
        pointLight(b, flame, {1.0f, 0.6f, 0.25f, 1.0f}, 5.0f, 7.0f);
        fire(b, flame, {1.0f, 0.75f, 0.3f, 1.0f}, {1.0f, 0.3f, 0.1f, 0.0f}, 0.4f, 22.0f);
    }
    // Torches along the north wall.
    for (int i = 0; i < 4; ++i) {
        const auto torch = b.entity("Torch " + std::to_string(i + 1), {-15.0f + static_cast<float>(i) * 10.0f, 2.6f, -kHalfD + 0.3f}, decor);
        pointLight(b, torch, a.light, 4.5f, 8.0f);
        fire(b, torch, {1.0f, 0.75f, 0.3f, 1.0f}, {1.0f, 0.3f, 0.1f, 0.0f}, 0.35f, 16.0f);
    }
    // Items picked up on contact: coins, potions, moon herbs, amberiron shards, the Echo.
    const auto items = b.entity("Items", {}, area);
    auto item = [&](const std::string& name, Spot s, const char* file, float size) {
        const auto e = b.entity(name, {s.x, 0.3f, s.z}, items);
        reg.get<TransformComponent>(groundShadow(b, e, size * 0.8f, 0.35f)).position.y = -0.28f;
        model3d(b, e, file, size);  // spun by ombre_game.lua
        return e;
    };
    n = 0;
    for (const Spot& s : a.coins) item("Coin " + std::to_string(++n), s, "coin", 1.0f);
    n = 0;
    for (const Spot& s : a.potions) item("Potion " + std::to_string(++n), s, "potion", 1.0f);
    n = 0;
    for (const Spot& s : a.herbs) {
        const auto e = item("Herb " + std::to_string(++n), s, "herb", 1.0f);
        pointLight(b, e, {0.7f, 1.0f, 0.8f, 1.0f}, 1.5f, 2.5f);
    }
    n = 0;
    for (const Spot& s : a.shards) {
        const auto e = item("Shard " + std::to_string(++n), s, "shard", 1.0f);
        pointLight(b, e, {0.6f, 0.85f, 1.0f, 1.0f}, 2.0f, 3.0f);
    }
    if (a.hasEcho) {
        const auto e = item("Echo", a.echo, "echo", 1.0f);
        pointLight(b, e, {1.0f, 0.9f, 0.6f, 1.0f}, 4.0f, 5.0f);
        b.hide(e);  // appears when the region's trial is done
    }
    // Props: villagers, pots, chests, signs, spike traps, pressure plates.
    const auto props = b.entity("Props", {}, area);
    n = 0;
    for (const Named& p : a.npcs) {
        const std::string id = p.what;
        const char* name = id == "elder" ? "Maelle" : id == "smith" ? "Bram" : "Lio";
        const auto e = prop(b, name, props, {p.x, 0.0f, p.z}, "npc", ", \"npc\": \"" + id + "\"");
        groundShadow(b, e, 1.2f, 0.5f);
        model3d(b, e, id, 1.25f);
        const auto mark = b.entity("Mark", {0.0f, 2.35f, 0.0f}, e);  // "!" over villagers with something to say
        reg.get<TransformComponent>(mark).rotation = math::Quat::fromEuler({math::radians(kLean), 0.0f, 0.0f});
        auto& sr = reg.emplace<SpriteRendererComponent>(mark);
        sr.texture = "assets://games/ombre/icon_quest.png";
        sr.size = {0.6f, 0.6f};
        sr.sortingLayer = 2;
    }
    n = 0;
    for (const Spot& p : a.pots) {
        const auto e = prop(b, "Pot " + std::to_string(++n), props, {p.x, 0.0f, p.z}, "pot");
        groundShadow(b, e, 0.9f, 0.45f);
        model3d(b, e, "pot", 1.0f);
    }
    n = 0;
    for (const Spot& p : a.chests) {
        const auto e = prop(b, "Chest " + std::to_string(++n), props, {p.x, 0.0f, p.z}, "chest");
        groundShadow(b, e, 1.5f, 0.5f);
        model3d(b, e, "chest", 1.0f);
    }
    n = 0;
    for (const Named& s : a.signs) {
        const auto e = prop(b, "Sign " + std::to_string(++n), props, {s.x, 0.0f, s.z}, "sign", ", \"text\": \"" + jsonText(s.what) + "\"");
        groundShadow(b, e, 0.9f, 0.4f);
        model3d(b, e, "sign", 1.0f);
    }
    n = 0;
    for (const Spot& s : a.spikes) {
        const float phase = static_cast<float>(n % 3) * 0.6f;
        const auto e = prop(b, "Spikes " + std::to_string(++n), props, {s.x, 0.0f, s.z}, "spikes", ", \"phase\": " + std::to_string(phase));
        flat(b, "Base", e, "assets://games/plate.png", {1.9f, 1.9f}, {0.35f, 0.32f, 0.3f, 1.0f});
        model3d(b, e, "spikes", 1.0f);
    }
    n = 0;
    for (const Spot& p : a.plates) {
        ++n;
        const auto e = prop(b, "Plate " + std::to_string(n), props, {p.x, 0.0f, p.z}, "plate", ", \"index\": " + std::to_string(n));
        model3d(b, e, "plate", 1.0f, {0.5f, 0.45f, 0.55f, 1.0f});
        pointLight(b, e, {0.7f, 0.55f, 1.0f, 1.0f}, 0.0f, 3.0f);  // lit by the puzzle
    }
    // Enemies.
    const auto foes = b.entity("Enemies", {}, area);
    std::map<std::string, int> count;
    for (const Named& f : a.foes) {
        std::string label = f.what;
        label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
        if (label == "Boss") label = "Guardian";
        else label += " " + std::to_string(++count[f.what]);
        enemy(b, label, foes, {f.x, std::string(f.what) == "bat" ? 1.6f : 0.0f, f.z}, f.what);
    }
    if (k == kRegionCount - 1) {  // falling boulders of the Guardian's fury, announced by a red circle
        for (int i = 0; i < 4; ++i) {
            const auto r = b.entity("Boulder " + std::to_string(i + 1), {}, foes);
            flat(b, "Zone", r, "assets://games/disc.png", {2.6f, 2.6f}, {1.0f, 0.2f, 0.1f, 0.0f}, 0.03f);
            const auto stone = model3d(b, r, "boulder", 1.0f);
            reg.get<TransformComponent>(stone).position.y = 12.0f;
            b.hide(r);
        }
    }
}

/// Horizontal gauge: background panel and a "<name>Fill" child the script resizes.
ecs::Entity gauge(Builder& b, const std::string& name, ecs::Entity parent, Vec2 pos, Vec2 size, Vec4 fill, const char* icon) {
    const auto bg = b.panel(name, parent, {0.0f, 0.0f}, pos, size, {0.05f, 0.04f, 0.04f, 0.85f});
    b.panel(name + "Fill", bg, {0.0f, 0.0f}, {0.0f, 0.0f}, size, fill);
    b.label(name + "Text", bg, {0.0f, 0.0f}, {12.0f, 0.0f}, {size.x - 24.0f, size.y}, "", size.y * 0.7f, UIHAlign::Right);
    if (icon) {
        const auto i = templates::uiElement(b.scene, name + "Icon", bg, {0.0f, 0.5f}, {-size.y * 1.35f, 0.0f}, {size.y * 1.2f, size.y * 1.2f});
        auto& img = b.reg.emplace<UIImageComponent>(i);
        img.texture = icon;
        img.blocksPointer = false;
    }
    return bg;
}

ecs::Entity touchButton(Builder& b, ecs::Entity hud, const std::string& name, Vec2 pos, Vec2 size, const std::string& text, const char* icon = nullptr) {
    const auto e = templates::uiButton(b.scene, name, hud, {1.0f, 1.0f}, pos, size, text);
    b.reg.get<UIImageComponent>(e).color = {0.1f, 0.12f, 0.2f, 0.55f};
    if (icon) {
        auto& label = b.reg.get<UIRectComponent>(b.scene.children(e).front());
        label.position = {0.0f, size.y * 0.25f};
        b.buttonText(e).fontSize = size.y * 0.22f;
        const auto i = templates::uiElement(b.scene, "Icon", e, {0.5f, 0.5f}, {0.0f, -size.y * 0.1f}, {size.y * 0.5f, size.y * 0.5f});
        auto& img = b.reg.emplace<UIImageComponent>(i);
        img.texture = icon;
        img.blocksPointer = false;
    }
    return e;
}

} // namespace

void buildActionRpg25D(Scene& scene) {
    Builder b(scene);
    auto& reg = b.reg;
    const Vec3 spawn{-kHalfW + 6.0f, 0.05f, -1.0f};
    const auto cam = b.camera3D({spawn.x, 11.0f, 13.0f}, {spawn.x, 1.0f, 0.0f}, 45.0f);
    b.script(cam, "assets://games/scripts/ombre_camera.lua");
    const auto sunLight = templates::sun(scene);
    {
        auto& env = reg.get<EnvironmentComponent>(sunLight);
        env.sky = SkyMode::Gradient;
        env.ambientIntensity = 0.85f;
        env.fog = true;
        env.fogStart = 30.0f;
        env.fogEnd = 70.0f;
        env.fogColor = {0.6f, 0.65f, 0.6f, 1.0f};
        reg.get<DirectionalLightComponent>(sunLight).color = {1.0f, 0.93f, 0.8f, 1.0f};
    }
    const auto world = b.entity("World");
    for (int k = 0; k < kRegionCount; ++k) buildRegion(b, world, k, regions()[static_cast<usize>(k)]);

    // Hero: a dynamic capsule (no tipping) carrying the animated sprite.
    const auto hero = b.entity("Hero", spawn);
    {
        auto& body = reg.emplace<RigidBodyComponent>(hero);
        body.freezeRotation = true;
        auto& col = reg.emplace<ColliderComponent>(hero);
        col.shape = ColliderShape3D::Capsule;
        col.radius = 0.35f;
        col.height = 1.4f;
        col.offset = {0.0f, 0.7f, 0.0f};
        col.friction = 0.0f;
    }
    groundShadow(b, hero, 1.2f);
    model3d(b, hero, "hero", 1.2f);
    {  // sword swing: a crescent of light in front of the hero
        const auto slash = b.entity("Slash", {0.9f, 0.75f, 0.0f}, hero);
        reg.get<TransformComponent>(slash).rotation = math::Quat::fromEuler({math::radians(kLean), 0.0f, math::radians(-90.0f)});
        auto& sr = reg.emplace<SpriteRendererComponent>(slash);
        sr.texture = "assets://games/slash.png";
        sr.size = {2.1f, 1.3f};
        sr.color = {1.0f, 1.0f, 1.0f, 0.0f};
        sr.sortingLayer = 2;
    }
    pointLight(b, b.entity("Aura", {0.0f, 1.2f, 0.0f}, hero), {1.0f, 0.9f, 0.75f, 1.0f}, 1.2f, 4.0f);  // keeps the hero readable in the mines
    b.script(hero, "assets://games/scripts/ombre_hero.lua");

    // Hidden prototypes cloned by the scripts: minions, projectiles.
    const auto prototypes = b.entity("Prototypes");
    b.hide(prototypes);
    enemy(b, "Minion Prototype", prototypes, {}, "minion");
    enemy(b, "Wolf Prototype", prototypes, {}, "wolf");
    auto shot = [&](const std::string& name, const char* file, float size, const std::string& props, Vec4 light) {
        const auto e = b.entity(name, {}, prototypes);
        reg.get<MeshRendererComponent>(b.scene.children(b.scene.children(model3d(b, e, file, size)).front()).front()).castShadows = false;
        if (light.w > 0.0f) pointLight(b, e, light, 2.5f, 3.5f);
        b.script(e, "assets://games/scripts/ombre_shot.lua", props);
    };
    shot("Bolt Prototype", "bolt", 1.0f, "{\"owner\": \"hero\", \"speed\": 16, \"damage\": 3}", {0.4f, 0.7f, 1.0f, 1.0f});
    shot("Arrow Prototype", "arrow", 1.2f, "{\"owner\": \"foe\", \"speed\": 10, \"damage\": 2}", {0, 0, 0, 0});
    shot("Orb Prototype", "orb", 1.0f, "{\"owner\": \"foe\", \"speed\": 7, \"damage\": 2}", {0.8f, 0.4f, 1.0f, 1.0f});

    const auto nav = b.entity("Navigation");
    auto& ns = reg.emplace<NavigationSettingsComponent>(nav);
    ns.cellSize = 0.35f;
    ns.agentRadius = 0.4f;

    const auto game = b.entity("Game");
    b.script(game, "assets://games/scripts/ombre_game.lua");
    templates::audioSource(scene, "Music Village", "assets://audio/ombre_village.wav", AudioBus::Music, 0.45f);
    reg.get<AudioSourceComponent>(templates::audioSource(scene, "Music Dungeon", "assets://audio/ambre_music.wav", AudioBus::Music, 0.4f)).playOnStart = false;

    // ---- HUD: gauges, level, gold, potions, region, quest tracker, boss bar, prompt.
    const auto hud = b.hud();
    const auto top = b.panel("Top Panel", hud, {0.0f, 0.0f}, {24.0f, 24.0f}, {640.0f, 200.0f}, {0.04f, 0.04f, 0.07f, 0.55f});
    gauge(b, "HpBar", top, {90.0f, 18.0f}, {520.0f, 40.0f}, {0.85f, 0.2f, 0.22f, 1.0f}, "assets://games/heart.png");
    gauge(b, "ManaBar", top, {90.0f, 70.0f}, {520.0f, 30.0f}, {0.25f, 0.5f, 1.0f, 1.0f}, "assets://games/ombre/icon_mana.png");
    gauge(b, "XpBar", top, {90.0f, 112.0f}, {520.0f, 18.0f}, {1.0f, 0.8f, 0.3f, 1.0f}, "assets://games/ombre/icon_xp.png");
    b.label("LevelText", top, {0.0f, 0.0f}, {20.0f, 142.0f}, {160.0f, 46.0f}, "", 34.0f, UIHAlign::Left, {1.0f, 0.85f, 0.4f, 1.0f});
    {
        const auto coin = templates::uiElement(scene, "GoldIcon", top, {0.0f, 0.0f}, {190.0f, 144.0f}, {44.0f, 44.0f});
        reg.emplace<UIImageComponent>(coin).texture = "assets://games/coin.png";
        b.label("GoldText", top, {0.0f, 0.0f}, {242.0f, 142.0f}, {150.0f, 46.0f}, "", 34.0f);
        const auto potion = templates::uiElement(scene, "PotionIcon", top, {0.0f, 0.0f}, {400.0f, 142.0f}, {48.0f, 48.0f});
        reg.emplace<UIImageComponent>(potion).texture = "assets://games/icon_potion.png";
        b.label("PotionText", top, {0.0f, 0.0f}, {454.0f, 142.0f}, {150.0f, 46.0f}, "", 34.0f);
    }
    b.label("RegionText", hud, {0.5f, 0.0f}, {40.0f, 26.0f}, {560.0f, 56.0f}, "", 40.0f, UIHAlign::Center, {1.0f, 0.95f, 0.85f, 1.0f});
    {
        const auto quest = b.panel("QuestPanel", hud, {1.0f, 0.0f}, {-24.0f, 24.0f}, {560.0f, 150.0f}, {0.04f, 0.04f, 0.07f, 0.5f});
        reg.get<UIImageComponent>(quest).blocksPointer = false;
        const auto icon = templates::uiElement(scene, "QuestIcon", quest, {0.0f, 0.0f}, {14.0f, 14.0f}, {44.0f, 44.0f});
        reg.emplace<UIImageComponent>(icon).texture = "assets://games/ombre/icon_quest.png";
        b.label("QuestTitle", quest, {0.0f, 0.0f}, {68.0f, 12.0f}, {480.0f, 46.0f}, "", 30.0f, UIHAlign::Left, {1.0f, 0.85f, 0.4f, 1.0f});
        b.label("QuestText", quest, {0.0f, 0.0f}, {20.0f, 62.0f}, {520.0f, 80.0f}, "", 26.0f);
    }
    b.label("Message", hud, {0.5f, 0.28f}, {0.0f, 0.0f}, {1500.0f, 120.0f}, "", 56.0f, UIHAlign::Center, {1.0f, 0.9f, 0.55f, 1.0f});
    {
        const auto prompt = b.panel("PromptPanel", hud, {0.5f, 1.0f}, {-170.0f, -40.0f}, {760.0f, 96.0f}, {0.04f, 0.04f, 0.07f, 0.75f});
        reg.get<UIImageComponent>(prompt).blocksPointer = false;
        b.label("Prompt", prompt, {0.5f, 0.5f}, {0.0f, 0.0f}, {730.0f, 86.0f}, "", 28.0f, UIHAlign::Center);
        b.hide(prompt);
    }
    {
        const auto bossBar = b.panel("BossBar", hud, {0.5f, 0.0f}, {40.0f, 96.0f}, {560.0f, 30.0f}, {0.2f, 0.05f, 0.05f, 0.9f});
        b.panel("BossFill", bossBar, {0.0f, 0.0f}, {0.0f, 0.0f}, {560.0f, 30.0f}, {0.9f, 0.3f, 0.2f, 1.0f});
        b.label("BossName", bossBar, {0.5f, 0.0f}, {0.0f, 32.0f}, {560.0f, 40.0f}, "Le Gardien d'Ombreval", 28.0f, UIHAlign::Center);
        b.hide(bossBar);
    }
    b.button("PauseButton", hud, {1.0f, 0.0f}, {-24.0f, 190.0f}, {150.0f, 100.0f}, "II", game, "togglePause");
    // Touch controls (the move_x / move_y stick reads the lower-left of the screen).
    touchButton(b, hud, "Attack", {-40.0f, -40.0f}, {230.0f, 210.0f}, "Épée", "assets://games/icon_sword.png");
    touchButton(b, hud, "Dash", {-290.0f, -40.0f}, {190.0f, 160.0f}, "Roulade", "assets://games/icon_bolt.png");
    touchButton(b, hud, "Magic", {-60.0f, -280.0f}, {190.0f, 160.0f}, "Magie", "assets://games/ombre/icon_mana.png");
    touchButton(b, hud, "PotionButton", {-290.0f, -230.0f}, {170.0f, 140.0f}, "Potion", "assets://games/icon_potion.png");
    touchButton(b, hud, "Action", {-500.0f, -40.0f}, {190.0f, 140.0f}, "Action");
    const auto stick = templates::uiElement(scene, "Stick", hud, {0.0f, 1.0f}, {90.0f, -90.0f}, {260.0f, 260.0f});
    {
        auto& img = reg.emplace<UIImageComponent>(stick);
        img.texture = "assets://games/ring.png";
        img.color = {0.9f, 0.95f, 1.0f, 0.45f};
        img.blocksPointer = false;
        const auto knob = templates::uiElement(scene, "StickKnob", stick, {0.5f, 0.5f}, {0.0f, 0.0f}, {120.0f, 120.0f});
        auto& kn = reg.emplace<UIImageComponent>(knob);
        kn.texture = "assets://games/disc.png";
        kn.color = {0.7f, 0.85f, 1.0f, 0.7f};
        kn.blocksPointer = false;
    }

    // ---- dialogue box (portrait, name, text, Next / Shop buttons)
    {
        const auto d = b.panel("Dialog", hud, {0.5f, 1.0f}, {0.0f, -30.0f}, {1500.0f, 330.0f}, {0.05f, 0.05f, 0.09f, 0.94f});
        const auto portrait = templates::uiElement(scene, "DialogPortrait", d, {0.0f, 0.5f}, {30.0f, 0.0f}, {250.0f, 250.0f});
        reg.emplace<UIImageComponent>(portrait).blocksPointer = false;
        b.label("DialogName", d, {0.0f, 0.0f}, {310.0f, 22.0f}, {900.0f, 56.0f}, "", 42.0f, UIHAlign::Left, {1.0f, 0.8f, 0.4f, 1.0f});
        b.label("DialogText", d, {0.0f, 0.0f}, {310.0f, 90.0f}, {1150.0f, 160.0f}, "", 34.0f);
        const auto next = b.button("DialogNext", d, {1.0f, 1.0f}, {-30.0f, -24.0f}, {300.0f, 80.0f}, "Suivant", game, "pressed");
        b.buttonText(next).fontSize = 32.0f;
        const auto shop = b.button("DialogShop", d, {1.0f, 1.0f}, {-350.0f, -24.0f}, {300.0f, 80.0f}, "Boutique", game, "pressed");
        b.buttonText(shop).fontSize = 32.0f;
        b.hide(d);
    }
    // ---- shop (forge or potions): four wares and Close; ombre_game.lua fills them.
    {
        const auto shop = b.panel("Shop", hud, {0.5f, 0.5f}, {0.0f, 0.0f}, {1240.0f, 860.0f}, {0.05f, 0.05f, 0.09f, 0.95f});
        b.label("ShopTitle", shop, {0.5f, 0.0f}, {0.0f, 30.0f}, {1100.0f, 90.0f}, "", 60.0f, UIHAlign::Center, {1.0f, 0.8f, 0.4f, 1.0f});
        b.label("ShopGold", shop, {0.5f, 0.0f}, {0.0f, 130.0f}, {1100.0f, 60.0f}, "", 40.0f, UIHAlign::Center, {1.0f, 0.85f, 0.35f, 1.0f});
        for (int i = 0; i < 4; ++i) {
            const float x = (i % 2 == 0 ? -300.0f : 300.0f), y = 230.0f + static_cast<float>(i / 2) * 200.0f;
            const auto e = b.button("Ware " + std::to_string(i + 1), shop, {0.5f, 0.0f}, {x, y}, {570.0f, 180.0f}, "", game, "pressed");
            reg.get<UIRectComponent>(e).pivot = {0.5f, 0.0f};
            b.buttonText(e).fontSize = 30.0f;
            reg.get<UIRectComponent>(scene.children(e).front()).position = {60.0f, 0.0f};
            const auto icon = templates::uiElement(scene, "Icon", e, {0.0f, 0.5f}, {20.0f, 0.0f}, {100.0f, 100.0f});
            reg.emplace<UIImageComponent>(icon).blocksPointer = false;
        }
        const auto close = b.button("ShopClose", shop, {0.5f, 0.0f}, {0.0f, 680.0f}, {560.0f, 100.0f}, "Fermer", game, "pressed");
        reg.get<UIRectComponent>(close).pivot = {0.5f, 0.0f};
        b.hide(shop);
    }
    // ---- menu: one panel; ombre_game.lua shows the buttons of the current page and places them.
    const auto menu = b.panel("Menu", hud, {0.5f, 0.5f}, {0.0f, 0.0f}, {1100.0f, 940.0f}, {0.05f, 0.05f, 0.09f, 0.94f});
    b.label("MenuTitle", menu, {0.5f, 0.0f}, {0.0f, 36.0f}, {1040.0f, 100.0f}, "Les Échos d'Ombreval", 70.0f, UIHAlign::Center, {1.0f, 0.8f, 0.4f, 1.0f});
    b.label("MenuText", menu, {0.5f, 0.0f}, {0.0f, 150.0f}, {1000.0f, 300.0f}, "", 30.0f, UIHAlign::Center);
    const char* buttons[] = {"ContinueButton", "NewGameButton", "OptionsButton", "ResumeButton", "JournalButton", "MenuButton", "BackButton",
                             "MusicButton",    "SfxButton",     "RetryButton",   "NextButton",    "ConfirmButton", "RestButton"};
    for (const char* name : buttons) {
        const auto e = b.button(name, menu, {0.5f, 0.0f}, {0.0f, 460.0f}, {640.0f, 86.0f}, "", game, "pressed");
        reg.get<UIRectComponent>(e).pivot = {0.5f, 0.0f};
        b.buttonText(e).fontSize = 34.0f;
    }
    for (int i = 0; i < kRegionCount; ++i) {
        const auto e = b.button("Travel " + std::to_string(i + 1), menu, {0.5f, 0.0f}, {0.0f, 300.0f}, {640.0f, 74.0f}, "", game, "pressed");
        reg.get<UIRectComponent>(e).pivot = {0.5f, 0.0f};
        b.buttonText(e).fontSize = 30.0f;
    }
}

} // namespace agr::editor::games
