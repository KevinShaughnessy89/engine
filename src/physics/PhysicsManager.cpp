#include "PhysicsManager.hpp"

#include "ProjectileForceGenerator.hpp"
#include "collision/CollisionType.hpp"
#include "collision/shapes/OBB.hpp"
#include "collision/shapes/Sphere.hpp"
#include "components/collision/ShapeData.hpp"
#include "components/physics/JustCreated.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "core/Core.hpp"
#include "entt-main/src/entt/entity/fwd.hpp"
#include "entt-main/src/entt/entt.hpp"

void PhysicsManager::init() {
}

void PhysicsManager::applyProjectileForce(glm::vec3 position, glm::vec3 direction,
                                          float forceMagnitude, entt::entity e) {
    ProjectileForceGenerator pf(position, direction, forceMagnitude);

    pf.updateForce(Registry, e, 0.0f);
}

void PhysicsManager::applyForceOnObject(entt::entity e, const glm::vec3& force) {
    auto& f = Registry.get<Force>(e);
    f.accumulated += force;
}

void PhysicsManager::integrateVelocities(float duration) {
    objectForceRegistry.updateForces(Registry, duration);

    auto view = Registry.view<Velocity, Acceleration, Force, InverseMass, Torque, Inertia, Sleep,
                              Damping>(entt::exclude<JustCreated>);
    for (auto e : view) {
        auto& force = view.get<Force>(e);
        auto& torque = view.get<Torque>(e);

        if (view.get<Sleep>(e).isAwake) {
            auto& velocity = view.get<Velocity>(e);
            auto& acceleration = view.get<Acceleration>(e);
            auto& damping = view.get<Damping>(e);

            glm::vec3 gravity(0.0f, Config::GRAVITY, 0.0f);
            velocity.linear += (gravity + acceleration.linear +
                                force.accumulated * view.get<InverseMass>(e).value) *
                               duration;
            velocity.angular += (acceleration.angular +
                                 view.get<Inertia>(e).inverseInertiaTensorWorld *
                                     torque.worldTorqueAccumulated) *
                                duration;

            velocity.linear *= std::pow(damping.linear, duration);
            velocity.angular *= std::pow(damping.angular, duration);
        }

        force.accumulated = glm::vec3(0.0f);
        torque.worldTorqueAccumulated = glm::vec3(0.0f);
    }
}

void PhysicsManager::integratePositions(float duration) {
    auto view = Registry.view<Position, Velocity, Inertia, Orientation, Sleep>(
        entt::exclude<JustCreated>);
    for (auto e : view) {
        updateSleep(e, duration);
        if (!view.get<Sleep>(e).isAwake) continue;

        auto& velocity = view.get<Velocity>(e);
        auto& orientation = view.get<Orientation>(e);
        translate(view.get<Position>(e), orientation, velocity.linear * duration);
        rotate(orientation, velocity.angular * duration);
        updateIitw(orientation, view.get<Inertia>(e));
    }
}

Inertia PhysicsManager::boxInertia(const glm::vec3& halfExtents, float mass) {
    glm::vec3 squared = halfExtents * halfExtents;
    glm::vec3 moments =
        mass / 3.0f *
        glm::vec3(squared.y + squared.z, squared.x + squared.z, squared.x + squared.y);

    Inertia inertia;
    for (int i = 0; i < 3; i++) {
        inertia.inertiaTensorLocal[i][i] = moments[i];
        inertia.inverseInertiaTensorLocal[i][i] = 1.0f / moments[i];
    }
    inertia.inverseInertiaTensorWorld = inertia.inverseInertiaTensorLocal;
    return inertia;
}

Inertia PhysicsManager::sphereInertia(float radius, float mass) {
    float moment = 0.4f * mass * radius * radius;
    Inertia inertia;
    inertia.inertiaTensorLocal = glm::mat3(moment);
    inertia.inverseInertiaTensorLocal = glm::mat3(1.0f / moment);
    inertia.inverseInertiaTensorWorld = inertia.inverseInertiaTensorLocal;
    return inertia;
}

// ResolvedConstraint PhysicsManager::resolveKinematicMove(
//     glm::vec3& newPosition,
//     glm::vec3& newVelocity,
//     CollisionShape boundingVolume)
// {
//     std::vector<ContactManifoldPtr> results =
//         Collision.checkIntersectionsAtPoint(newPosition, boundingVolume);

//     return kinematicResolver.resolveCollisionConstraint(
//         newPosition, newVelocity, results);
// }

static constexpr float SLEEP_SPEED = 0.1f;          // m/s
static constexpr float SLEEP_ANGULAR_SPEED = 0.2f;  // rad/s
static constexpr float SLEEP_DELAY = 0.5f;          // seconds

void PhysicsManager::updateIitw(Orientation& rot, Inertia& i) {
    i.inverseInertiaTensorWorld =
        rot.rotationMatrix * i.inverseInertiaTensorLocal * glm::transpose(rot.rotationMatrix);
}

glm::vec3 PhysicsManager::localToWorldPoint(const Position& pos, const Orientation& rot,
                                            glm::vec3 localPoint) {
    return pos.current + rot.rotationMatrix * localPoint;
}

glm::vec3 PhysicsManager::localToWorldVector(const Orientation& rot, glm::vec3 localVector) {
    return rot.rotationMatrix * localVector;
}

glm::vec3 PhysicsManager::worldToLocalPoint(const Position& pos, const Orientation& rot,
                                            glm::vec3 worldPoint) {
    return glm::transpose(rot.rotationMatrix) * (worldPoint - pos.current);
}

glm::vec3 PhysicsManager::worldToLocalVector(const Orientation& rot, glm::vec3 worldVector) {
    return glm::transpose(rot.rotationMatrix) * worldVector;
}

glm::vec3 PhysicsManager::getVelocityAtPoint(const Velocity& vel, const glm::vec3& angularVelocity,
                                             const Position& pos, const glm::vec3& point) {
    return vel.linear + glm::cross(vel.angular, point - pos.current);
}

void PhysicsManager::addForce(entt::entity e, const glm::vec3& force) {
    auto& f = Registry.get<Force>(e);
    f.accumulated += force;
    Registry.get<Sleep>(e).isAwake = true;
}

void PhysicsManager::addForceAtPoint(entt::entity e, glm::vec3 worldPoint, glm::vec3 worldForce) {
    auto& pos = Registry.get<Position>(e);
    auto& force = Registry.get<Force>(e);
    auto& torque = Registry.get<Torque>(e);
    auto& sleep = Registry.get<Sleep>(e);

    auto& shape = Registry.get<ShapeData>(e);

    glm::vec3 contactNormal = glm::vec3(0.f);
    if (shape.type == CollisionType::OBB) {
        OBBData& data = std::get<OBBData>(shape.data);
        contactNormal = OBB::calculateContactNormal(data, worldPoint);

    } else if (shape.type == CollisionType::Sphere) {
        SphereData& data = std::get<SphereData>(shape.data);
        contactNormal = Sphere::calculateContactNormal(data, worldPoint);
    } else {
        // Throw error
    }

    float normalForceMagnitude =
        glm::dot(glm::normalize(worldForce), contactNormal) * glm::length(worldForce);

    glm::vec3 normalForce = normalForceMagnitude * contactNormal;
    glm::vec3 tangentialForce = (worldForce - normalForce) * 0.10f;

    force.accumulated += normalForce + tangentialForce;

    glm::vec3 momentArm = worldPoint - pos.current;
    glm::vec3 worldTorque = glm::cross(momentArm, worldForce);

    torque.worldTorqueAccumulated += worldTorque;

    sleep.isAwake = true;
}

// A body that has been still on top of something for a while is frozen until something moves it.
void PhysicsManager::updateSleep(entt::entity e, float duration) {
    auto& velocity = Registry.get<Velocity>(e);
    auto& sleep = Registry.get<Sleep>(e);

    bool isStill = glm::length(velocity.linear) < SLEEP_SPEED &&
                   glm::length(velocity.angular) < SLEEP_ANGULAR_SPEED;
    if (!isStill) {
        sleep.isAwake = true;
        sleep.sleepTimer = 0.0f;
        return;
    }
    if (sleep.isAwake) {
        sleep.sleepTimer = sleep.isSupported ? sleep.sleepTimer + duration : 0.0f;
        if (sleep.sleepTimer < SLEEP_DELAY) return;
        sleep.isAwake = false;
    }
    velocity.linear = glm::vec3(0.0f);
    velocity.angular = glm::vec3(0.0f);
}

void PhysicsManager::translate(Position& position, Orientation& orientation,
                               const glm::vec3& translation) {
    position.previous = position.current;
    position.current += translation;
    orientation.translationMatrix = glm::translate(glm::mat4(1.0f), position.current);
}

void PhysicsManager::rotate(Orientation& orientation, const glm::vec3& rotationAngle) {
    float angle = glm::length(rotationAngle);
    if (angle < 1e-7f) return;
    glm::vec3 axis = rotationAngle / angle;

    glm::mat3 deltaRotation = glm::mat3(glm::rotate(glm::mat4(1.0f), angle, axis));

    // Angular velocity is in world space, so its rotation goes on the left.
    orientation.rotationMatrix = deltaRotation * orientation.rotationMatrix;

    // Re-orthonormalize
    orientation.rotationMatrix[0] = glm::normalize(glm::vec3(orientation.rotationMatrix[0]));
    orientation.rotationMatrix[2] =
        glm::normalize(glm::cross(orientation.rotationMatrix[0], orientation.rotationMatrix[1]));
    orientation.rotationMatrix[1] =
        glm::cross(orientation.rotationMatrix[2], orientation.rotationMatrix[0]);
}
