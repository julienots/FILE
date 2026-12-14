#include "agr/physics3d/Ragdoll3D.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>

#include "agr/core/Log.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Mat4;
using math::Quat;
using math::Vec3;

namespace {

constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool has(const std::string& n, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (n.find(k) != std::string::npos) return true;
    return false;
}
bool endsWith(const std::string& s, const char* suffix) {
    const std::string x(suffix);
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
/// -1 left, +1 right, 0 unknown.
int sideOf(const std::string& n) {
    if (has(n, {"left", "gauche"}) || endsWith(n, "_l") || endsWith(n, ".l") || endsWith(n, "-l") || endsWith(n, " l") || n.rfind("l_", 0) == 0 ||
        n.rfind("l.", 0) == 0)
        return -1;
    if (has(n, {"right", "droit"}) || endsWith(n, "_r") || endsWith(n, ".r") || endsWith(n, "-r") || endsWith(n, " r") || n.rfind("r_", 0) == 0 ||
        n.rfind("r.", 0) == 0)
        return 1;
    return 0;
}
bool helper(const std::string& n) {
    return has(n, {"twist", "roll", "_end", "end_", "top_end", "ik", "pole", "target", "ctrl", "mch-", "def-x", "socket", "weapon", "prop", "attach"});
}

Vec3 positionOf(const Scene& scene, ecs::Entity e) { return scene.worldMatrix(e).translation(); }

Quat fromTo(Vec3 a, Vec3 b) {
    a = math::normalize(a);
    b = math::normalize(b);
    const float d = math::dot(a, b);
    if (d > 0.99999f) return Quat::identity();
    if (d < -0.99999f) {
        Vec3 axis = math::cross({1.0f, 0.0f, 0.0f}, a);
        if (math::length(axis) < 1e-3f) axis = math::cross({0.0f, 0.0f, 1.0f}, a);
        return Quat::fromAxisAngle(axis, math::kPi);
    }
    const Vec3 c = math::cross(a, b);
    return math::normalize(Quat{c.x, c.y, c.z, 1.0f + d});
}

Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

Mat4 noScale(const Mat4& m) {
    Vec3 t, s;
    Quat r;
    math::decompose(m, t, r, s);
    return Mat4::trs(t, r, Vec3{1.0f});
}

Mat4 blendPose(const Mat4& a, const Mat4& b, float t) {
    Vec3 ta, sa, tb, sb;
    Quat ra, rb;
    math::decompose(a, ta, ra, sa);
    math::decompose(b, tb, rb, sb);
    return Mat4::trs(math::lerp(ta, tb, t), math::slerp(ra, rb, t), math::lerp(sa, sb, t));
}

struct Bones {
    ecs::Entity pelvis, spine, chest, neck, head, upperArm[2], forearm[2], hand[2], thigh[2], shin[2], foot[2];
};

ecs::Entity firstChild(const Scene& scene, ecs::Entity e) {
    ecs::Entity out;
    if (!scene.valid(e)) return out;
    scene.forEachChild(e, [&](ecs::Entity c) {
        if (out.isNull()) out = c;
    });
    return out;
}

Bones findBones(Scene& scene, ecs::Entity root) {
    struct Cand {
        ecs::Entity e;
        std::string name;
        i32 depth;
    };
    std::vector<Cand> all;
    std::vector<std::pair<ecs::Entity, i32>> stack{{root, 0}};
    while (!stack.empty()) {
        auto [cur, depth] = stack.back();
        stack.pop_back();
        if (cur != root) {
            const auto* nc = scene.registry().tryGet<NameComponent>(cur);
            std::string n = nc ? lower(nc->name) : std::string{};
            if (const auto colon = n.find(':'); colon != std::string::npos) n = n.substr(colon + 1);
            if (!helper(n) && !scene.registry().tryGet<RagdollPartComponent3D>(cur)) all.push_back({cur, n, depth});
        }
        scene.forEachChild(cur, [&](ecs::Entity c) { stack.push_back({c, depth + 1}); });
    }
    auto best = [&](auto pred, bool deepest = false) {
        const Cand* b = nullptr;
        for (const Cand& c : all) {
            if (!pred(c.name)) continue;
            if (!b) b = &c;
            else if (deepest ? c.depth > b->depth : (c.depth < b->depth || (c.depth == b->depth && c.name.size() < b->name.size()))) b = &c;
        }
        return b ? b->e : ecs::Entity{};
    };
    Bones b;
    b.pelvis = best([](const std::string& n) { return n == "hips" || n == "hip" || n == "root_pelvis" || has(n, {"pelvis", "bassin", "hips"}); });
    b.head = best([](const std::string& n) { return (n == "head" || has(n, {"head", "tete", "tête"})) && !has(n, {"headtop", "head_end", "headend"}); });
    b.neck = best([](const std::string& n) { return has(n, {"neck", "cou"}); });
    b.spine = best([](const std::string& n) { return has(n, {"spine", "colonne", "abdomen", "torse"}) && !has(n, {"chest"}); });
    auto upper = [](const std::string& n) {
        return (has(n, {"upperarm", "upper_arm", "bras"}) || ((endsWith(n, "arm") || has(n, {"arm_", "arm.", "arm-"})) && !has(n, {"fore", "lower", "avant"}))) &&
               !has(n, {"forearm", "lowerarm", "lower_arm", "avant"});
    };
    auto fore = [](const std::string& n) { return has(n, {"forearm", "fore_arm", "lowerarm", "lower_arm", "avant-bras", "avantbras", "avant_bras", "elbow", "coude"}); };
    auto handN = [](const std::string& n) { return has(n, {"hand", "main", "wrist", "poignet"}) && !has(n, {"thumb", "index", "middle", "ring", "pinky", "finger", "doigt"}); };
    auto thighN = [](const std::string& n) { return has(n, {"upleg", "upperleg", "upper_leg", "thigh", "cuisse", "femur"}); };
    for (int s = 0; s < 2; ++s) {
        const int want = s == 0 ? -1 : 1;
        b.upperArm[s] = best([&](const std::string& n) { return upper(n) && sideOf(n) == want; });
        b.forearm[s] = best([&](const std::string& n) { return fore(n) && sideOf(n) == want; });
        b.hand[s] = best([&](const std::string& n) { return handN(n) && sideOf(n) == want; });
        b.thigh[s] = best([&](const std::string& n) { return thighN(n) && sideOf(n) == want; });
        b.shin[s] = firstChild(scene, b.thigh[s]);
        b.foot[s] = firstChild(scene, b.shin[s]);
        if (b.forearm[s].isNull()) b.forearm[s] = firstChild(scene, b.upperArm[s]);
        if (b.hand[s].isNull()) b.hand[s] = firstChild(scene, b.forearm[s]);
    }
    // Chest: the spine bone the neck (or the arms) hang from.
    ecs::Entity top = !b.neck.isNull() ? scene.parent(b.neck) : (!b.head.isNull() ? scene.parent(b.head) : ecs::Entity{});
    if (!top.isNull() && top != b.spine && top != b.pelvis) b.chest = top;
    if (b.spine.isNull() && !b.chest.isNull()) b.spine = scene.parent(b.chest);
    if (b.spine == b.pelvis || b.spine == b.chest) b.spine = {};
    return b;
}

struct PartSpec {
    std::string role;
    ecs::Entity bone;
    Vec3 a, b;           // segment
    Vec3 pivot;          // joint with the parent
    float radius;
    float mass;
    i32 parent;
    i32 joint;           // 0 none, 1 swing-twist, 2 hinge
    float swing = 0.5f, twistLo = -0.4f, twistHi = 0.4f;
    Vec3 hingeAxis{1.0f, 0.0f, 0.0f};
    float hingeLo = 0.0f, hingeHi = 2.3f;
};

} // namespace

void clearRagdoll3D(Scene& scene, Ragdoll3DComponent& rd) {
    for (const auto& p : rd.state.parts)
        if (scene.valid(p.part)) {
            const ecs::Entity group = scene.parent(p.part);
            scene.destroyEntity(p.part);
            if (scene.valid(group)) {
                bool empty = true;
                scene.forEachChild(group, [&](ecs::Entity) { empty = false; });
                if (empty) scene.destroyEntity(group);
            }
        }
    rd.state = RagdollState3D{};
    rd.partCount = 0;
}

bool buildRagdoll3D(Scene& scene, ecs::Entity root, Ragdoll3DComponent& rd, std::string* report) {
    clearRagdoll3D(scene, rd);
    rd.state.built = true;
    std::string r;
    auto& reg = scene.registry();
    const Bones b = findBones(scene, root);
    auto nameOf = [&](ecs::Entity e) { return scene.valid(e) ? scene.nameOf(e) : std::string("(absent)"); };
    r += "Bassin : " + nameOf(b.pelvis) + "\n";
    r += "Colonne / poitrine / tête : " + nameOf(b.spine) + " / " + nameOf(b.chest) + " / " + nameOf(b.head) + "\n";
    r += "Bras G : " + nameOf(b.upperArm[0]) + " > " + nameOf(b.forearm[0]) + " > " + nameOf(b.hand[0]) + "\n";
    r += "Bras D : " + nameOf(b.upperArm[1]) + " > " + nameOf(b.forearm[1]) + " > " + nameOf(b.hand[1]) + "\n";
    r += "Jambe G : " + nameOf(b.thigh[0]) + " > " + nameOf(b.shin[0]) + " > " + nameOf(b.foot[0]) + "\n";
    r += "Jambe D : " + nameOf(b.thigh[1]) + " > " + nameOf(b.shin[1]) + " > " + nameOf(b.foot[1]) + "\n";
    const bool legs = scene.valid(b.thigh[0]) && scene.valid(b.thigh[1]) && scene.valid(b.shin[0]) && scene.valid(b.shin[1]) && scene.valid(b.foot[0]) &&
                      scene.valid(b.foot[1]);
    if (!scene.valid(b.pelvis) || !legs) {
        r += "Squelette incomplet : il faut au moins le bassin et les deux jambes (cuisse, genou, cheville).\n";
        if (report) *report = r;
        AGR_LOG_WARN("Physics3D", "'{}': Ragdoll3D: skeleton not recognized", scene.nameOf(root));
        return false;
    }

    // Body frame from the skeleton: right = left thigh -> right thigh, forward = up x right.
    const Vec3 thighL = positionOf(scene, b.thigh[0]), thighR = positionOf(scene, b.thigh[1]);
    Vec3 right = thighR - thighL;
    right.y = 0.0f;
    right = math::length(right) > 1e-4f ? math::normalize(right) : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 fwd = math::normalize(math::cross(kUp, right));
    const float feetY = std::min(positionOf(scene, b.foot[0]).y, positionOf(scene, b.foot[1]).y);
    const ecs::Entity headish = scene.valid(b.head) ? b.head : (scene.valid(b.neck) ? b.neck : b.pelvis);
    float H = positionOf(scene, headish).y - feetY;
    H = scene.valid(b.head) ? H / 0.87f : 1.8f;  // the head joint sits at ~87% of the height
    if (H < 0.2f || H > 50.0f) H = 1.8f;
    const float lim = std::max(rd.jointLimitScale, 0.05f);

    std::vector<PartSpec> specs;
    auto add = [&](PartSpec s) {
        specs.push_back(std::move(s));
        return static_cast<i32>(specs.size()) - 1;
    };
    const Vec3 pelvisPos = positionOf(scene, b.pelvis);
    const float pelvisR = 0.075f * H;
    const i32 pelvis = add({"pelvis", b.pelvis, thighL + (thighL - thighR) * 0.15f, thighR + (thighR - thighL) * 0.15f, pelvisPos, pelvisR, 0.15f, -1, 0});
    specs[pelvis].a.y = specs[pelvis].b.y = (pelvisPos.y + thighL.y) * 0.5f;
    i32 torso = pelvis;
    const ecs::Entity topOfTorso = scene.valid(b.neck) ? b.neck : (scene.valid(b.head) ? b.head : ecs::Entity{});
    if (scene.valid(b.spine)) {
        const Vec3 a = positionOf(scene, b.spine);
        const Vec3 e = scene.valid(b.chest) ? positionOf(scene, b.chest) : (scene.valid(topOfTorso) ? positionOf(scene, topOfTorso) : a + kUp * 0.2f * H);
        PartSpec s{"spine", b.spine, a, e, a, 0.08f * H, 0.13f, torso, 1};
        s.swing = 0.35f * lim, s.twistLo = -0.3f * lim, s.twistHi = 0.3f * lim;
        torso = add(s);
    }
    if (scene.valid(b.chest)) {
        const Vec3 a = positionOf(scene, b.chest);
        const Vec3 e = scene.valid(topOfTorso) ? positionOf(scene, topOfTorso) : a + kUp * 0.15f * H;
        PartSpec s{"chest", b.chest, a, e, a, 0.09f * H, 0.17f, torso, 1};
        s.swing = 0.3f * lim, s.twistLo = -0.3f * lim, s.twistHi = 0.3f * lim;
        torso = add(s);
    }
    if (scene.valid(b.head)) {
        const Vec3 a = positionOf(scene, b.head);
        const Vec3 pivot = scene.valid(b.neck) ? positionOf(scene, b.neck) : a;
        PartSpec s{"head", b.head, a + kUp * (0.03f * H), a + kUp * (0.1f * H), pivot, 0.065f * H, 0.08f, torso, 1};
        s.swing = 0.65f * lim, s.twistLo = -0.8f * lim, s.twistHi = 0.8f * lim;
        add(s);
    }
    for (int side = 0; side < 2; ++side) {
        if (scene.valid(b.upperArm[side]) && scene.valid(b.forearm[side])) {
            const Vec3 sh = positionOf(scene, b.upperArm[side]), el = positionOf(scene, b.forearm[side]);
            PartSpec ua{side ? "upperArm.R" : "upperArm.L", b.upperArm[side], sh, el, sh, 0.03f * H, 0.028f, torso, 1};
            ua.swing = 1.35f * lim, ua.twistLo = -1.0f * lim, ua.twistHi = 1.0f * lim;
            const i32 u = add(ua);
            const Vec3 wr = scene.valid(b.hand[side]) ? positionOf(scene, b.hand[side]) : el + (el - sh);
            const Vec3 dir = math::normalize(wr - el);
            PartSpec fa{side ? "forearm.R" : "forearm.L", b.forearm[side], el, wr + dir * (0.06f * H), el, 0.026f * H, 0.022f, u, 2};
            // Elbow: the forearm folds toward the front of the body.
            Vec3 axis = math::cross(dir, fwd);
            if (math::length(axis) < 0.2f) axis = right * (side ? 1.0f : -1.0f);
            fa.hingeAxis = math::normalize(axis);
            fa.hingeLo = -0.05f, fa.hingeHi = 2.5f * std::min(lim, 1.0f);
            add(fa);
        }
        const Vec3 hip = positionOf(scene, b.thigh[side]), knee = positionOf(scene, b.shin[side]), ankle = positionOf(scene, b.foot[side]);
        PartSpec th{side ? "thigh.R" : "thigh.L", b.thigh[side], hip, knee, hip, 0.05f * H, 0.1f, pelvis, 1};
        th.swing = 1.2f * lim, th.twistLo = -0.5f * lim, th.twistHi = 0.5f * lim;
        const i32 t = add(th);
        const Vec3 dir = math::normalize(ankle - knee);
        PartSpec sh{side ? "shin.R" : "shin.L", b.shin[side], knee, ankle + dir * (0.03f * H), knee, 0.036f * H, 0.055f, t, 2};
        // Knee: the shin folds toward the back.
        Vec3 axis = math::cross(dir, -fwd);
        if (math::length(axis) < 0.2f) axis = right;
        sh.hingeAxis = math::normalize(axis);
        sh.hingeLo = -0.05f, sh.hingeHi = 2.4f * std::min(lim, 1.0f);
        add(sh);
    }
    float massSum = 0.0f;
    for (const auto& s : specs) massSum += s.mass;

    // Parts live under one group at the scene root (the physics moves them in world space).
    const ecs::Entity group = scene.createEntity(scene.nameOf(root) + " Ragdoll");
    const bool dynamic = static_cast<RagdollMode3D>(rd.mode) != RagdollMode3D::Animated;
    for (const PartSpec& s : specs) {
        const ecs::Entity p = scene.createEntity(scene.nameOf(root) + ".Ragdoll." + s.role, group);
        const Vec3 seg = s.b - s.a;
        const float len = std::max(math::length(seg), 1e-3f);
        const Quat rot = fromTo(kUp, seg / len);
        const Vec3 mid = (s.a + s.b) * 0.5f;
        const Mat4 partWorld = Mat4::trs(mid, rot, Vec3{1.0f});
        auto& t = reg.get<TransformComponent>(p);
        t.position = mid;
        t.rotation = rot;
        auto& col = reg.emplace<ColliderComponent>(p);
        col.shape = ColliderShape3D::Capsule;
        col.radius = s.radius;
        col.height = len + s.radius * 1.2f;
        col.friction = rd.friction;
        col.layer = std::clamp(rd.layer, 0, 31);
        col.collidesWith = ~(1u << static_cast<u32>(col.layer));
        auto& rb = reg.emplace<RigidBodyComponent>(p);
        rb.type = dynamic ? BodyType3D::Dynamic : BodyType3D::Kinematic;
        rb.mass = std::max(rd.totalMass, 1.0f) * s.mass / massSum;
        rb.linearDamping = rd.damping;
        rb.angularDamping = rd.damping * 2.0f;
        auto& tag = reg.emplace<RagdollPartComponent3D>(p);
        tag.owner = root;
        tag.bone = scene.nameOf(s.bone);
        const Mat4 partInv = math::inverse(partWorld);
        if (s.parent >= 0 && s.joint != 0) {
            auto& j = reg.emplace<Joint3DComponent>(p);
            j.connectedBody = rd.state.parts[static_cast<size_t>(s.parent)].part;
            j.anchor = partInv.transformPoint(s.pivot);
            j.autoConnectedAnchor = true;
            j.collideConnected = false;
            j.enableLimits = true;
            if (s.joint == 1) {
                j.type = JointType3D::SwingTwist;
                j.axis = {0.0f, 1.0f, 0.0f};
                j.swingLimit = s.swing;
                j.lowerAngle = s.twistLo;
                j.upperAngle = s.twistHi;
            } else {
                j.type = JointType3D::Hinge;
                j.axis = math::normalize(partInv.transformVector(s.hingeAxis));
                j.lowerAngle = s.hingeLo;
                j.upperAngle = s.hingeHi;
            }
        }
        RagdollPart3D part;
        part.bone = s.bone;
        part.part = p;
        part.parent = s.parent;
        part.role = s.role;
        const Mat4 boneWorld = scene.worldMatrix(s.bone);
        part.boneInPart = partInv * noScale(boneWorld);
        part.boneScale = reg.get<TransformComponent>(s.bone).scale;
        part.animated = boneWorld;
        part.captured = boneWorld;
        part.hasAnimated = true;
        part.lastPosition = mid;
        rd.state.parts.push_back(part);
    }
    rd.state.backInPelvis = math::inverse(scene.worldMatrix(rd.state.parts[0].part)).transformVector(-fwd);
    rd.partCount = static_cast<i32>(rd.state.parts.size());
    rd.state.applied = static_cast<RagdollMode3D>(rd.mode);
    rd.state.blend = rd.state.applied == RagdollMode3D::Animated ? 1.0f : 0.0f;
    r += std::to_string(rd.partCount) + " pièces, " + std::to_string(static_cast<int>(rd.totalMass)) + " kg, taille estimée " +
         std::to_string(static_cast<int>(std::lround(H * 100.0f))) + " cm.\n";
    if (report) *report = r;
    return true;
}

namespace {

void setPartsType(Scene& scene, Ragdoll3DComponent& rd, BodyType3D type) {
    for (const auto& p : rd.state.parts)
        if (auto* rb = scene.valid(p.part) ? scene.registry().tryGet<RigidBodyComponent>(p.part) : nullptr) rb->type = type;
}

/// Character capsule on the root: off while limp (the body falls away from it), back when getting up.
void characterCapsule(Scene& scene, Physics3DWorld& world, ecs::Entity root, Ragdoll3DComponent& rd, bool on) {
    auto* cc = scene.registry().tryGet<CharacterController3DComponent>(root);
    if (!cc) return;
    if (!on) {
        if (!rd.state.maskSaved) {
            rd.state.savedMask = cc->collidesWith;
            rd.state.maskSaved = true;
        }
        cc->collidesWith = 0;
        world.setVelocity(root, Vec3{0.0f});
        world.setCharacterGravityScale(root, 0.0f);
    } else if (rd.state.maskSaved) {
        cc->collidesWith = rd.state.savedMask;
        rd.state.maskSaved = false;
        world.setCharacterGravityScale(root, std::nullopt);
    }
}

} // namespace

void stepRagdolls3D(Scene& scene, Physics3DWorld& world, float dt) {
    if (dt <= 0.0f) return;
    auto& reg = scene.registry();
    std::vector<ecs::Entity> roots;
    reg.view<Ragdoll3DComponent>().each([&](ecs::Entity e, Ragdoll3DComponent&) { roots.push_back(e); });
    for (ecs::Entity root : roots) {
        if (!scene.isActiveInHierarchy(root)) continue;
        if (!reg.get<Ragdoll3DComponent>(root).state.built) {
            Ragdoll3DComponent copy = reg.get<Ragdoll3DComponent>(root);  // building grows the pools
            buildRagdoll3D(scene, root, copy);
            reg.get<Ragdoll3DComponent>(root) = std::move(copy);
            // The character's capsule never touches the parts.
            if (auto* cc = reg.tryGet<CharacterController3DComponent>(root)) cc->collidesWith &= ~(1u << static_cast<u32>(std::clamp(reg.get<Ragdoll3DComponent>(root).layer, 0, 31)));
        }
        Ragdoll3DComponent& rd = reg.get<Ragdoll3DComponent>(root);
        auto& st = rd.state;
        if (st.parts.empty()) continue;
        const RagdollMode3D mode = static_cast<RagdollMode3D>(std::clamp(rd.mode, 0, 2));

        // Hits: the closest part takes the impulse; an animated character staggers.
        const bool hit = math::length(rd.hitImpulse) > 1e-5f;
        if (hit && mode == RagdollMode3D::Animated) {
            rd.mode = static_cast<i32>(RagdollMode3D::Powered);
            st.stagger = -rd.hitRecover;  // negative: return to Animated when it ends
        }
        const RagdollMode3D want = static_cast<RagdollMode3D>(std::clamp(rd.mode, 0, 2));
        if (want != st.applied) {
            if (st.applied == RagdollMode3D::Animated) {
                // Leaving the animation: the parts keep the speed they were moving at.
                setPartsType(scene, rd, BodyType3D::Dynamic);
                st.pendingVelocity.clear();
                const Vec3 rootVel = world.velocity(root).value_or(Vec3{0.0f});
                for (size_t i = 0; i < st.parts.size(); ++i) {
                    const Vec3 pos = positionOf(scene, st.parts[i].part);
                    st.pendingVelocity.emplace_back(static_cast<i32>(i), (pos - st.parts[i].lastPosition) / dt + rootVel * 0.0f);
                }
            }
            if (want == RagdollMode3D::Animated) {
                setPartsType(scene, rd, BodyType3D::Kinematic);
                for (auto& p : st.parts) p.captured = scene.worldMatrix(p.bone);
                st.blend = 0.0f;
                if (st.applied == RagdollMode3D::Ragdoll) {
                    // Stand back up where the body lies.
                    const Vec3 pelvis = positionOf(scene, st.parts[0].part);
                    float groundY = pelvis.y - 1.0f;
                    if (const auto g = world.raycast(pelvis + kUp * 0.2f, -kUp, 3.0f, ~(1u << static_cast<u32>(std::clamp(rd.layer, 0, 31))))) groundY = g->point.y;
                    Vec3 rp, rs;
                    Quat rr;
                    math::decompose(scene.worldMatrix(root), rp, rr, rs);
                    scene.setWorldMatrix(root, Mat4::trs({pelvis.x, groundY, pelvis.z}, rr, rs));
                    characterCapsule(scene, world, root, rd, true);
                }
            }
            if (want == RagdollMode3D::Ragdoll) characterCapsule(scene, world, root, rd, false);
            if (want == RagdollMode3D::Powered && st.applied == RagdollMode3D::Ragdoll) characterCapsule(scene, world, root, rd, true);
            st.applied = want;
            st.changedThisStep = true;
            st.still = 0.0f;
            rd.settled = false;
        }
        if (hit) {
            size_t best = 0;
            float bestD = 1e30f;
            for (size_t i = 0; i < st.parts.size(); ++i) {
                const float d = math::length(positionOf(scene, st.parts[i].part) - rd.hitPoint);
                if (d < bestD) bestD = d, best = i;
            }
            if (want == RagdollMode3D::Powered) st.stagger = st.stagger < 0.0f ? -rd.hitRecover : rd.hitRecover;
            // Dynamic bodies only exist from the next step after a type change: queue as a velocity.
            const auto* rb = reg.tryGet<RigidBodyComponent>(st.parts[best].part);
            const float m = rb ? std::max(rb->mass, 0.1f) : 1.0f;
            if (world.hasBody(st.parts[best].part) && want != RagdollMode3D::Animated && st.pendingVelocity.empty() && !st.changedThisStep)
                world.applyImpulse(st.parts[best].part, rd.hitImpulse);
            else
                st.pendingVelocity.emplace_back(static_cast<i32>(best), rd.hitImpulse / m);
            rd.hitImpulse = Vec3{0.0f};
        }

        // Queued velocities once the dynamic bodies exist.
        if (!st.pendingVelocity.empty()) {
            bool ready = true;
            for (const auto& p : st.parts) ready = ready && world.hasBody(p.part);
            // A type change rebuilds the bodies in the coming step: wait for it.
            if (ready && !st.changedThisStep && st.applied != RagdollMode3D::Animated) {
                std::vector<Vec3> add(st.parts.size(), Vec3{0.0f});
                for (const auto& [i, v] : st.pendingVelocity) add[static_cast<size_t>(i)] += v;
                for (size_t i = 0; i < st.parts.size(); ++i)
                    world.setVelocity(st.parts[i].part, world.velocity(st.parts[i].part).value_or(Vec3{0.0f}) + add[i]);
                st.pendingVelocity.clear();
            }
        }

        switch (st.applied) {
        case RagdollMode3D::Animated: {
            st.blend = std::min(1.0f, st.blend + dt / std::max(rd.blendTime, 1e-3f));
            for (auto& p : st.parts) {
                if (!p.hasAnimated) continue;
                const Mat4 target = noScale(p.animated) * math::inverse(p.boneInPart);
                scene.setWorldMatrix(p.part, target);
            }
            break;
        }
        case RagdollMode3D::Ragdoll: {
            float fastest = 0.0f;
            for (const auto& p : st.parts) fastest = std::max(fastest, math::length(world.velocity(p.part).value_or(Vec3{0.0f})));
            st.still = fastest < 0.25f ? st.still + dt : 0.0f;
            rd.settled = st.still > 0.5f;
            // Lying on the back: the back of the pelvis looks down.
            rd.faceUp = scene.worldMatrix(st.parts[0].part).transformVector(st.backInPelvis).y < 0.0f;
            if (rd.autoGetUp && st.still > rd.getUpDelay) rd.mode = static_cast<i32>(RagdollMode3D::Animated);
            break;
        }
        case RagdollMode3D::Powered: {
            float s = std::clamp(rd.strength, 0.0f, 1.0f);
            if (st.stagger != 0.0f) {
                const float left = std::fabs(st.stagger);
                const float k = 1.0f - left / std::max(rd.hitRecover, 1e-3f);
                s = math::lerp(std::clamp(rd.hitStrength, 0.0f, 1.0f), s, std::clamp(k, 0.0f, 1.0f));
                const float next = std::max(left - dt, 0.0f);
                if (next <= 0.0f && st.stagger < 0.0f) rd.mode = static_cast<i32>(RagdollMode3D::Animated);
                st.stagger = next <= 0.0f ? 0.0f : (st.stagger < 0.0f ? -next : next);
            }
            // Implicit, critically damped spring toward the animated pose: stable at any
            // strength, gravity compensated (a living body holds itself up). strength 1 = exact.
            const float f = 0.3f + 6.2f * s * s;  // Hz
            const float w = 2.0f * math::kPi * f, kp = w * w, kd = 2.0f * w;
            const float denom = 1.0f + dt * kd + dt * dt * kp;
            const Vec3 g = world.gravity();
            for (auto& p : st.parts) {
                if (!p.hasAnimated || !world.hasBody(p.part)) continue;
                Vec3 tp, ts, cp, cs;
                Quat tr, cr;
                math::decompose(noScale(p.animated) * math::inverse(p.boneInPart), tp, tr, ts);
                math::decompose(scene.worldMatrix(p.part), cp, cr, cs);
                const Vec3 targetVel = p.hasTarget ? (tp - p.lastTarget) / dt : Vec3{0.0f};
                p.lastTarget = tp;
                p.hasTarget = true;
                Quat dq = tr * conjugate(cr);
                if (dq.w < 0.0f) dq = {-dq.x, -dq.y, -dq.z, -dq.w};
                const float angle = 2.0f * std::acos(std::clamp(dq.w, -1.0f, 1.0f));
                const float sn = std::sqrt(std::max(1.0f - dq.w * dq.w, 0.0f));
                const Vec3 rotErr = sn > 1e-5f ? Vec3{dq.x, dq.y, dq.z} / sn * angle : Vec3{0.0f};
                if (s >= 0.999f) {
                    world.setVelocity(p.part, (tp - cp) / dt);
                    world.setAngularVelocity(p.part, rotErr / dt);
                    continue;
                }
                const Vec3 v = world.velocity(p.part).value_or(Vec3{0.0f}) - g * dt;
                world.setVelocity(p.part, (v + (tp - cp) * (dt * kp) + targetVel * (dt * kd)) / denom);
                const Vec3 av = world.angularVelocity(p.part).value_or(Vec3{0.0f});
                world.setAngularVelocity(p.part, (av + rotErr * (dt * kp)) / denom);
            }
            break;
        }
        }
        for (auto& p : st.parts) p.lastPosition = positionOf(scene, p.part);
        st.changedThisStep = false;
    }
}

void poseRagdollBones3D(Scene& scene, float dt) {
    (void)dt;
    auto& reg = scene.registry();
    reg.view<Ragdoll3DComponent>().each([&](ecs::Entity root, Ragdoll3DComponent& rd) {
        auto& st = rd.state;
        if (st.parts.empty() || !scene.isActiveInHierarchy(root)) return;
        // 1. The pose the animation gave this frame (before any part writes a parent).
        for (auto& p : st.parts)
            if (scene.valid(p.bone)) {
                p.animated = scene.worldMatrix(p.bone);
                p.hasAnimated = true;
            }
        if (st.applied == RagdollMode3D::Animated && st.blend >= 1.0f) return;
        // 2. Parent-first writes.
        for (auto& p : st.parts) {
            if (!scene.valid(p.bone) || !scene.valid(p.part)) continue;
            Mat4 pose;
            if (st.applied == RagdollMode3D::Animated) {
                pose = blendPose(p.captured, p.animated, st.blend);
            } else {
                Vec3 t, s;
                Quat r;
                math::decompose(scene.worldMatrix(p.part) * p.boneInPart, t, r, s);
                Vec3 at, as;
                Quat ar;
                math::decompose(p.animated, at, ar, as);
                pose = Mat4::trs(t, r, as);
            }
            scene.setWorldMatrix(p.bone, pose);
        }
    });
}

void registerRagdoll3DComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<Ragdoll3DComponent>()) return;
    using R = Ragdoll3DComponent;
    reg.add<R>("Ragdoll3D")
        .category("Physics 3D")
        .description("Physics ragdoll generated from the humanoid skeleton under the entity: limp (death), active (follows the animation, staggers when hit), gets back up.")
        .field("mode", &R::mode, {.tooltip = "Animated: hit boxes. Ragdoll: limp. Powered: follows the animation, pushed by hits",
                                  .enumEntries = {{"Animated", 0}, {"Ragdoll", 1}, {"Powered", 2}}})
        .field("totalMass", &R::totalMass, {.rangeMin = 1.0f, .rangeMax = 1000.0f, .speed = 0.5f})
        .field("strength", &R::strength, {.tooltip = "Powered: how hard the body follows the animation", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("hitStrength", &R::hitStrength, {.tooltip = "Powered: strength right after a hit", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("hitRecover", &R::hitRecover, {.tooltip = "s back to full strength after a hit", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("jointLimitScale", &R::jointLimitScale, {.tooltip = "Stiffer < 1 < looser", .rangeMin = 0.1f, .rangeMax = 2.0f, .speed = 0.01f})
        .field("damping", &R::damping, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("friction", &R::friction, {.rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.01f})
        .field("autoGetUp", &R::autoGetUp)
        .field("getUpDelay", &R::getUpDelay, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("blendTime", &R::blendTime, {.tooltip = "s from the ragdoll pose back to the animation", .rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("layer", &R::layer, {.tooltip = "Collision layer of the parts (the character's capsule ignores it)", .rangeMin = 0.0f, .rangeMax = 31.0f})
        .field("hitImpulse", &R::hitImpulse, {.tooltip = "Scripts: N·s applied once at hitPoint", .flags = FieldFlag_Transient})
        .field("hitPoint", &R::hitPoint, {.flags = FieldFlag_Transient})
        .field("settled", &R::settled, {.flags = FieldFlag_Transient | FieldFlag_ReadOnly})
        .field("faceUp", &R::faceUp, {.flags = FieldFlag_Transient | FieldFlag_ReadOnly})
        .field("partCount", &R::partCount, {.flags = FieldFlag_Transient | FieldFlag_ReadOnly});
    reg.add<RagdollPartComponent3D>("RagdollPart3D").category("Physics 3D").description("Part of a Ragdoll3D (generated).");
}

} // namespace agr
