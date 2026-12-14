#pragma once

#include <string>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/ecs/Entity.hpp"
#include "agr/math/Math.hpp"

namespace agr {

class Scene;
class Physics3DWorld;
class AnimationSystem;

/// What happens when a Health3D reaches 0.
enum class DeathMode3D : i32 { None = 0, Deactivate = 1, Ragdoll = 2, Destroy = 3 };

/// Hit points of a character, a creature or a prop. Damage comes from Combat3D swings, Hitbox3D
/// volumes (traps, projectiles) and scripts (agr.combat.damage). Armor removes a flat amount, the
/// invulnerability window after a hit stops multi-hits, poise decides when a hit staggers. A
/// Traversal3D dash (invulnerable) dodges everything.
struct Health3DComponent {
    float maxHealth = 100.0f;
    i32 team = 0;                   ///< Same non-zero team = no friendly fire.
    float armor = 0.0f;             ///< Flat damage removed from every hit.
    float damageScale = 1.0f;       ///< Weak spots > 1, bosses < 1.
    float invulnerableAfterHit = 0.25f;
    float poise = 0.0f;             ///< A hit of at least this much staggers (0 = every hit).
    float staggerTime = 0.35f;      ///< s of lost control when staggered.
    float knockbackScale = 1.0f;    ///< 0 = immovable.
    float regenPerSecond = 0.0f;
    float regenDelay = 3.0f;        ///< s without damage before regeneration.
    DeathMode3D onDeath = DeathMode3D::Ragdoll;  ///< Ragdoll falls back to Deactivate without a Ragdoll3D.
    // Runtime.
    float health = 0.0f;            ///< Set to maxHealth on the first step.
    bool ready = false;
    bool dead = false;
    float invulnerable = 0.0f;      ///< s left.
    float stagger = 0.0f;           ///< s left.
    float sinceDamage = 1e6f;
    float lastDamage = 0.0f;
    ecs::Entity lastAttacker;
};

enum class AttackPhase3D : i32 { Idle = 0, Windup = 1, Active = 2, Recovery = 3 };

/// One step of a combo, parsed from Combat3DComponent::combo ("jab 8, cross 10, uppercut 22").
struct ComboStep3D {
    std::string name;
    float damage = 10.0f;
};

struct CombatState3D {
    std::string parsedFrom;
    std::vector<ComboStep3D> steps;
    float phaseTime = 0.0f;
    float buffer = 0.0f;            ///< s an early press stays queued.
    float sinceRecovery = 1e6f;     ///< s since the last swing ended (combo window).
    std::vector<u32> hitThisSwing;
    bool pressLatched = false;
};

/// Melee combo on an entity: each press of `action` (or `attack = true` from a script) starts the
/// next step of `combo` if it comes inside the combo window, else restarts it; presses during a
/// swing are buffered. A swing is windup → active (a sphere `reach` m in front hits every target
/// once) → recovery. Characters lunge forward and keep still while swinging. Each step fires the
/// Animator trigger `animTrigger` with the float `stepParameter` = step (1-based), and plays the
/// state named like the step when the state machine has one. The last step of the combo is a
/// finisher (stronger knockback, `launch` upward).
struct Combat3DComponent {
    std::string combo = "jab 8, cross 10, hook 14, uppercut 22";
    std::string action = "attack";
    bool autoInput = true;          ///< Reads `action` (the player); off for AI, which sets `attack`.
    float windup = 0.08f;
    float active = 0.10f;
    float recovery = 0.22f;
    float comboWindow = 0.35f;
    float inputBuffer = 0.25f;
    float reach = 1.0f;
    float radius = 0.6f;
    float height = 1.0f;            ///< Height of the hit sphere above the entity origin.
    float knockback = 3.0f;         ///< m/s pushed away.
    float launch = 4.0f;            ///< m/s upward on the finisher.
    float finisherScale = 1.8f;     ///< Damage and knockback multiplier of the last step.
    float lunge = 2.5f;             ///< m/s forward during windup and active.
    bool lockMovement = true;
    float hitstop = 0.06f;          ///< s of slow motion on a hit (doubled by the finisher).
    u32 layerMask = 0xFFFFFFFFu;
    std::string animTrigger = "attack";
    std::string stepParameter = "comboStep";
    bool attack = false;            ///< Scripts: press attack once.
    // Runtime (read-only in the inspector).
    i32 step = 0;                   ///< 1-based step being swung, 0 = idle.
    AttackPhase3D phase = AttackPhase3D::Idle;
    i32 hitsLanded = 0;
    CombatState3D state;
};

/// Damage volume: a trap, a lava pool, a sword child or a projectile. While `active`, every
/// Health3D/Destructible3D whose colliders overlap the sphere takes `damage`, again every `rehit`
/// seconds (0 = once). `destroyOnHit` makes it a projectile.
struct Hitbox3DComponent {
    bool active = true;
    float radius = 0.5f;
    math::Vec3 offset{0.0f};
    float damage = 10.0f;
    float knockback = 3.0f;
    float launch = 0.0f;
    i32 team = 0;
    float rehit = 0.5f;
    bool destroyOnHit = false;
    ecs::Entity owner;              ///< Credited attacker (and never hit).
    u32 layerMask = 0xFFFFFFFFu;
    std::vector<std::pair<u32, float>> cooldowns;  ///< Runtime: entity id → s before it can be hit again.
};

/// Published on the engine's event bus for every hit that landed or was blocked.
struct Damage3DEvent {
    ecs::Entity attacker, target;
    float amount = 0.0f;            ///< Health actually removed.
    math::Vec3 point{0.0f};
    math::Vec3 direction{0.0f};
    bool killed = false;
    bool blocked = false;           ///< Invulnerable (i-frames, dash) or friendly fire.
    bool staggered = false;
};

struct DamageInfo3D {
    ecs::Entity attacker;
    ecs::Entity target;             ///< Any entity: its ragdoll owner / Health3D ancestor is used.
    float amount = 10.0f;
    math::Vec3 point{0.0f};
    math::Vec3 direction{0.0f};     ///< Push direction (zero = no knockback).
    float knockback = 0.0f;
    float launch = 0.0f;
    i32 team = 0;
    bool ignoreInvulnerability = false;
};

/// The entity that owns the health of `e`: its ragdoll owner, itself or its nearest ancestor with a
/// Health3D or Destructible3D. Invalid when none.
ecs::Entity damageReceiver3D(const Scene& scene, ecs::Entity e);

/// Applies one hit: health, i-frames, stagger, knockback, ragdoll reaction, death, destructibles.
Damage3DEvent applyDamage3D(Scene& scene, Physics3DWorld* world, const DamageInfo3D& info);

/// Parses "jab 8, cross 10" (name then damage; a missing damage keeps 10).
std::vector<ComboStep3D> parseCombo3D(std::string_view text);

class Combat3DSystem {
public:
    /// One fixed step: health timers, combos and hitboxes. `animation` may be null.
    void step(Scene& scene, Physics3DWorld& world, AnimationSystem* animation, float dt);
    std::vector<Damage3DEvent> takeEvents() { return std::move(m_events); }
    /// Largest hitstop asked this step (s), then reset.
    float takeHitstop();

private:
    std::vector<Damage3DEvent> m_events;
    float m_hitstop = 0.0f;
};

void registerCombat3DComponents();

} // namespace agr
