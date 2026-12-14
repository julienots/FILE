#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"
#include "agr/physics3d/Traversal3D.hpp"

#include "agr/scene/Reflection.hpp"

namespace agr {

void registerPhysics3DComponents() {
    // Gameplay physics: listed in the editor with the rest of the 3D physics.
    registerTraversal3DComponent();
    registerDestruction3DComponents();
    registerRagdoll3DComponents();
    registerCombat3DComponents();
    auto& reg = ComponentRegistry::instance();
    if (reg.find<RigidBodyComponent>()) return;
    reg.add<RigidBodyComponent>("RigidBody")
        .category("Physics 3D")
        .description("3D physics body (Jolt): moved by gravity, forces and collisions.")
        .field("type", &RigidBodyComponent::type, {.enumEntries = {{"Static", 0}, {"Kinematic", 1}, {"Dynamic", 2}}})
        .field("mass", &RigidBodyComponent::mass, {.tooltip = "kg; 0 = from the colliders' density", .rangeMin = 0.0f, .rangeMax = 1e6f, .speed = 0.1f})
        .field("linearDamping", &RigidBodyComponent::linearDamping, {.rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.01f})
        .field("angularDamping", &RigidBodyComponent::angularDamping, {.rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.01f})
        .field("gravityScale", &RigidBodyComponent::gravityScale, {.rangeMin = -10.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("freezeRotation", &RigidBodyComponent::freezeRotation, {.tooltip = "Translation only (characters)"})
        .field("bullet", &RigidBodyComponent::bullet, {.tooltip = "Continuous collision for fast bodies"})
        .field("initialVelocity", &RigidBodyComponent::initialVelocity, {.speed = 0.05f})
        .field("centerOfMassOffset", &RigidBodyComponent::centerOfMassOffset, {.tooltip = "Moves the center of mass (down = steadier)", .speed = 0.01f});
    reg.add<ColliderComponent>("Collider")
        .category("Physics 3D")
        .description("3D collision shape (box, sphere, capsule, model mesh, convex hull). Static if no RigidBody on the entity or its parents.")
        .field("shape", &ColliderComponent::shape,
               {.tooltip = "Mesh: exact triangles of a model (static / kinematic). Convex: hull of the model (any body)",
                .enumEntries = {{"Box", 0}, {"Sphere", 1}, {"Capsule", 2}, {"Mesh", 3}, {"Convex", 4}}})
        .field("size", &ColliderComponent::size, {.tooltip = "Box size (before scale)", .speed = 0.01f})
        .field("radius", &ColliderComponent::radius, {.rangeMin = 0.001f, .rangeMax = 1000.0f, .speed = 0.01f})
        .field("height", &ColliderComponent::height, {.tooltip = "Capsule total height", .rangeMin = 0.001f, .rangeMax = 1000.0f, .speed = 0.01f})
        .field("offset", &ColliderComponent::offset, {.speed = 0.01f})
        .field("density", &ColliderComponent::density, {.rangeMin = 0.001f, .rangeMax = 100000.0f, .speed = 1.0f})
        .field("friction", &ColliderComponent::friction, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("restitution", &ColliderComponent::restitution, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("isTrigger", &ColliderComponent::isTrigger, {.tooltip = "Detects overlaps without colliding"})
        .field("layer", &ColliderComponent::layer, {.tooltip = "Collision layer (0..31)", .flags = FieldFlag_Layer, .rangeMin = 0.0f, .rangeMax = 31.0f})
        .field("collidesWith", &ColliderComponent::collidesWith, {.tooltip = "Layers this collides with", .flags = FieldFlag_LayerMask})
        .field("model", &ColliderComponent::model,
               {.tooltip = "Mesh / Convex: model file; empty = the MeshRenderer's model", .flags = FieldFlag_AssetPath})
        .field("meshIndex", &ColliderComponent::meshIndex, {.tooltip = "Mesh / Convex: mesh of the model (-1 = the MeshRenderer's)", .rangeMin = -1.0f, .rangeMax = 100000.0f});
    reg.add<Joint3DComponent>("Joint3D")
        .category("Physics 3D")
        .description("Joint between this body and another one (or the world): fixed, hinge, distance / spring, slider, ball.")
        .field("type", &Joint3DComponent::type, {.enumEntries = {{"Fixed", 0}, {"Hinge", 1}, {"Distance", 2}, {"Slider", 3}, {"Ball", 4}, {"Pulley", 5}, {"SwingTwist", 6}}})
        .field("connectedBody", &Joint3DComponent::connectedBody, {.tooltip = "Other body (none = a fixed point of the world)"})
        .field("anchor", &Joint3DComponent::anchor, {.tooltip = "Joint point, local to this entity", .speed = 0.01f})
        .field("autoConnectedAnchor", &Joint3DComponent::autoConnectedAnchor, {.tooltip = "The connected anchor is the same world point as the anchor when the joint is created"})
        .field("connectedAnchor", &Joint3DComponent::connectedAnchor, {.tooltip = "Local to the connected body (world point without one)", .speed = 0.01f})
        .field("axis", &Joint3DComponent::axis, {.tooltip = "Hinge / slider axis, local to this entity", .speed = 0.01f})
        .field("length", &Joint3DComponent::length, {.tooltip = "Distance: rest length (0 = distance when created)", .rangeMin = 0.0f, .rangeMax = 10000.0f, .speed = 0.01f})
        .field("springFrequency", &Joint3DComponent::springFrequency, {.tooltip = "Hz, 0 = rigid", .rangeMin = 0.0f, .rangeMax = 120.0f, .speed = 0.05f})
        .field("springDamping", &Joint3DComponent::springDamping, {.tooltip = "Damping ratio (1 = no bounce)", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("enableLimits", &Joint3DComponent::enableLimits)
        .field("lowerAngle", &Joint3DComponent::lowerAngle, {.tooltip = "Hinge", .flags = FieldFlag_Angle, .rangeMin = -6.2831853f, .rangeMax = 6.2831853f, .speed = 0.01f})
        .field("upperAngle", &Joint3DComponent::upperAngle, {.tooltip = "Hinge", .flags = FieldFlag_Angle, .rangeMin = -6.2831853f, .rangeMax = 6.2831853f, .speed = 0.01f})
        .field("lowerLimit", &Joint3DComponent::lowerLimit, {.tooltip = "Slider translation / Distance min length (m)", .speed = 0.01f})
        .field("upperLimit", &Joint3DComponent::upperLimit, {.tooltip = "Slider translation / Distance max length (m)", .speed = 0.01f})
        .field("enableMotor", &Joint3DComponent::enableMotor)
        .field("motorSpeed", &Joint3DComponent::motorSpeed, {.tooltip = "Hinge rad/s, slider m/s", .speed = 0.01f})
        .field("maxMotorForce", &Joint3DComponent::maxMotorForce, {.tooltip = "N (N·m for a hinge)", .rangeMin = 0.0f, .rangeMax = 1e9f, .speed = 1.0f})
        .field("breakForce", &Joint3DComponent::breakForce, {.tooltip = "N; 0 = unbreakable", .rangeMin = 0.0f, .rangeMax = 1e9f, .speed = 1.0f})
        .field("collideConnected", &Joint3DComponent::collideConnected, {.tooltip = "The two bodies still collide with each other"})
        .field("broken", &Joint3DComponent::broken, {.tooltip = "The joint broke (untick to rebuild it)", .flags = FieldFlag_Transient})
        .field("pulleyPoint", &Joint3DComponent::pulleyPoint, {.tooltip = "Pulley: fixed world point above this body", .speed = 0.01f})
        .field("connectedPulleyPoint", &Joint3DComponent::connectedPulleyPoint, {.tooltip = "Pulley: fixed world point above the connected body", .speed = 0.01f})
        .field("ratio", &Joint3DComponent::ratio, {.tooltip = "Pulley ratio", .rangeMin = 0.01f, .rangeMax = 100.0f, .speed = 0.01f})
        .field("swingLimit", &Joint3DComponent::swingLimit, {.tooltip = "SwingTwist: cone half angle", .flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 3.1415926f, .speed = 0.01f});
    reg.add<SoftBody3DComponent>("SoftBody3D")
        .category("Physics 3D")
        .description("Deformable body (cloth, jelly, balloon) simulated by Jolt, drawn with the entity's MeshRenderer material.")
        .field("shape", &SoftBody3DComponent::shape, {.enumEntries = {{"Cloth", 0}, {"Box", 1}, {"Sphere", 2}}})
        .field("size", &SoftBody3DComponent::size, {.tooltip = "Cloth: x by z; box: xyz; sphere: x = diameter", .speed = 0.01f})
        .field("resolution", &SoftBody3DComponent::resolution, {.tooltip = "Vertices per side (rings for a sphere)", .rangeMin = 2.0f, .rangeMax = 64.0f, .speed = 0.2f})
        .field("mass", &SoftBody3DComponent::mass, {.rangeMin = 0.001f, .rangeMax = 10000.0f, .speed = 0.01f})
        .field("stiffness", &SoftBody3DComponent::stiffness, {.tooltip = "Stretch resistance", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("bendStiffness", &SoftBody3DComponent::bendStiffness, {.tooltip = "Fold resistance", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("pressure", &SoftBody3DComponent::pressure, {.tooltip = "Closed shapes: > 0 inflates (balloon)", .rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 10.0f})
        .field("pin", &SoftBody3DComponent::pin, {.tooltip = "Cloth: vertices held by the entity", .enumEntries = {{"None", 0}, {"Edge", 1}, {"Corners", 2}}})
        .field("iterations", &SoftBody3DComponent::iterations, {.rangeMin = 1.0f, .rangeMax = 30.0f, .speed = 0.2f})
        .field("damping", &SoftBody3DComponent::damping, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("gravityScale", &SoftBody3DComponent::gravityScale, {.rangeMin = -10.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("enabled", &SoftBody3DComponent::enabled);
    reg.add<CharacterController3DComponent>("CharacterController3D")
        .category("Physics 3D")
        .description("Character capsule moved by its velocity: slides along walls, climbs steps and slopes, pushes bodies. Feet at the entity origin.")
        .field("radius", &CharacterController3DComponent::radius, {.rangeMin = 0.05f, .rangeMax = 50.0f, .speed = 0.01f})
        .field("height", &CharacterController3DComponent::height, {.tooltip = "Feet to head", .rangeMin = 0.1f, .rangeMax = 100.0f, .speed = 0.01f})
        .field("maxSlope", &CharacterController3DComponent::maxSlope, {.tooltip = "Steepest walkable slope", .flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 1.5533430f, .speed = 0.01f})
        .field("stepHeight", &CharacterController3DComponent::stepHeight, {.tooltip = "Steps climbed without jumping", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("gravityScale", &CharacterController3DComponent::gravityScale, {.rangeMin = -10.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("mass", &CharacterController3DComponent::mass, {.tooltip = "kg, for pushing bodies", .rangeMin = 0.1f, .rangeMax = 100000.0f, .speed = 0.5f})
        .field("pushForce", &CharacterController3DComponent::pushForce, {.tooltip = "Strongest push on dynamic bodies (N)", .rangeMin = 0.0f, .rangeMax = 1e7f, .speed = 1.0f})
        .field("layer", &CharacterController3DComponent::layer, {.tooltip = "Collision layer (0..31)", .flags = FieldFlag_Layer, .rangeMin = 0.0f, .rangeMax = 31.0f})
        .field("collidesWith", &CharacterController3DComponent::collidesWith, {.tooltip = "Layers this collides with", .flags = FieldFlag_LayerMask});

    reg.add<WaterVolume3DComponent>("WaterVolume3D")
        .category("Physics 3D")
        .description("Water in a box (top face = surface): dynamic bodies float, are slowed and carried by the current.")
        .field("size", &WaterVolume3DComponent::size, {.speed = 0.05f})
        .field("buoyancy", &WaterVolume3DComponent::buoyancy, {.tooltip = "1 = neutral, > 1 floats", .rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("linearDrag", &WaterVolume3DComponent::linearDrag, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("angularDrag", &WaterVolume3DComponent::angularDrag, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("flow", &WaterVolume3DComponent::flow, {.tooltip = "Current (m/s, world)", .speed = 0.01f})
        .field("enabled", &WaterVolume3DComponent::enabled);
    reg.add<Vehicle3DComponent>("Vehicle3D")
        .category("Physics 3D")
        .description("Wheeled vehicle on the dynamic RigidBody: suspension, engine, steering, brakes. Children WheelFL/FR/RL/RR (car; middle axles WheelML1/MR1...), WheelF/R (motorcycle), WheelL0../WheelR0.. (tracked) follow the wheels.")
        .field("kind", &Vehicle3DComponent::kind, {.tooltip = "Car, Motorcycle (leans) or Tracked (tank)", .enumEntries = {{"Car", 0}, {"Motorcycle", 1}, {"Tracked", 2}}})
        .field("axles", &Vehicle3DComponent::axles, {.tooltip = "Car: axles (2..4); Tracked: road wheels per side", .rangeMin = 2.0f, .rangeMax = 8.0f})
        .field("throttle", &Vehicle3DComponent::throttle, {.tooltip = "-1 reverse .. 1 full gas (scripts)", .flags = FieldFlag_Transient, .rangeMin = -1.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("steering", &Vehicle3DComponent::steering, {.tooltip = "-1 left .. 1 right (scripts)", .flags = FieldFlag_Transient, .rangeMin = -1.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("brake", &Vehicle3DComponent::brake, {.flags = FieldFlag_Transient, .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("handBrake", &Vehicle3DComponent::handBrake, {.flags = FieldFlag_Transient})
        .field("wheelBase", &Vehicle3DComponent::wheelBase, {.tooltip = "Distance between the axles", .rangeMin = 0.2f, .rangeMax = 50.0f, .speed = 0.01f})
        .field("trackWidth", &Vehicle3DComponent::trackWidth, {.tooltip = "Distance between left and right wheels", .rangeMin = 0.2f, .rangeMax = 50.0f, .speed = 0.01f})
        .field("wheelHeight", &Vehicle3DComponent::wheelHeight, {.tooltip = "Local height of the suspension attachment", .rangeMin = -10.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("wheelRadius", &Vehicle3DComponent::wheelRadius, {.rangeMin = 0.05f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("wheelWidth", &Vehicle3DComponent::wheelWidth, {.rangeMin = 0.02f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("suspensionMin", &Vehicle3DComponent::suspensionMin, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("suspensionMax", &Vehicle3DComponent::suspensionMax, {.rangeMin = 0.01f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("suspensionFrequency", &Vehicle3DComponent::suspensionFrequency, {.tooltip = "Spring stiffness (Hz)", .rangeMin = 0.1f, .rangeMax = 20.0f, .speed = 0.01f})
        .field("suspensionDamping", &Vehicle3DComponent::suspensionDamping, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("maxSteerAngle", &Vehicle3DComponent::maxSteerAngle, {.flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 1.4f, .speed = 0.01f})
        .field("engineTorque", &Vehicle3DComponent::engineTorque, {.tooltip = "N·m", .rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 1.0f})
        .field("maxRpm", &Vehicle3DComponent::maxRpm, {.rangeMin = 500.0f, .rangeMax = 30000.0f, .speed = 10.0f})
        .field("brakeTorque", &Vehicle3DComponent::brakeTorque, {.rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 1.0f})
        .field("handBrakeTorque", &Vehicle3DComponent::handBrakeTorque, {.rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 1.0f})
        .field("frontDrive", &Vehicle3DComponent::frontDrive)
        .field("rearDrive", &Vehicle3DComponent::rearDrive)
        .field("tireFriction", &Vehicle3DComponent::tireFriction, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("speed", &Vehicle3DComponent::speed, {.tooltip = "m/s forward (simulation)", .flags = FieldFlag_ReadOnly | FieldFlag_Transient})
        .field("rpm", &Vehicle3DComponent::rpm, {.flags = FieldFlag_ReadOnly | FieldFlag_Transient})
        .field("gear", &Vehicle3DComponent::gear, {.flags = FieldFlag_ReadOnly | FieldFlag_Transient});
}

} // namespace agr
