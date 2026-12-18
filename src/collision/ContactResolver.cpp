#include "ContactResolver.hpp"

#include "collision/ContactManifold.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"

namespace {

constexpr int iterations = 10;
constexpr float minBounceSpeed = 1.0f;  // slower impacts don't bounce, so bodies can settle
constexpr float allowedPenetration = 0.01f;
constexpr float correctionShare = 0.3f;  // of the remaining overlap, per tick

// The default is the ground or a tree: nothing can move it.
struct Body {
    Position* position = nullptr;
    Velocity* velocity = nullptr;
    float inverseMass = 0.0f;
    glm::mat3 inverseInertia{0.0f};
    glm::vec3 drivenVelocity{0.0f};  // for characters, which push but can't be pushed

    glm::vec3 armTo(const glm::vec3& point) const {
        return position ? point - position->current : glm::vec3(0.0f);
    }
    glm::vec3 velocityAt(const glm::vec3& r) const {
        return velocity ? velocity->linear + glm::cross(velocity->angular, r) : drivenVelocity;
    }
    void applyImpulse(const glm::vec3& r, const glm::vec3& impulse) {
        if (!velocity) return;
        velocity->linear += inverseMass * impulse;
        velocity->angular += inverseInertia * glm::cross(r, impulse);
    }
    void applyAngularImpulse(const glm::vec3& impulse) {
        if (velocity) velocity->angular += inverseInertia * impulse;
    }
    // How easily the body gives way when pushed at r along direction.
    float response(const glm::vec3& r, const glm::vec3& direction) const {
        glm::vec3 arm = glm::cross(r, direction);
        return inverseMass + glm::dot(arm, inverseInertia * arm);
    }
};

struct Constraint {
    glm::vec3 rA, rB;  // from each center of mass to the contact
    glm::vec3 normal;
    glm::vec3 tangents[2];
    float normalMass;
    float tangentMasses[2];
    float targetNormalVelocity = 0.0f;
    float normalImpulse = 0.0f;
    glm::vec2 frictionImpulse{0.0f};
};

struct Pair {
    Body a, b;
    ContactMaterial material;
    std::vector<Constraint> constraints;
    glm::mat3 angularMass{0.0f};
    glm::vec3 rollingImpulse{0.0f};
};

Body makeBody(entt::entity entity) {
    if (entity == entt::null) return {};
    if (const auto* character = Registry.try_get<KinematicBody>(entity)) {
        // Capped, so a character that teleports doesn't launch whatever it lands on.
        constexpr float maxPushSpeed = 10.0f;
        Body body;
        body.drivenVelocity = character->velocity;
        float speed = glm::length(body.drivenVelocity);
        if (speed > maxPushSpeed) body.drivenVelocity *= maxPushSpeed / speed;
        return body;
    }
    return {&Registry.get<Position>(entity), &Registry.get<Velocity>(entity),
            Registry.get<InverseMass>(entity).value,
            Registry.get<Inertia>(entity).inverseInertiaTensorWorld};
}

ContactMaterial combineMaterials(entt::entity a, entt::entity b) {
    const auto& materialB = Registry.get<ContactMaterial>(b);
    const auto* materialA = a == entt::null ? nullptr : Registry.try_get<ContactMaterial>(a);
    if (!materialA) return materialB;
    return {std::max(materialA->restitution, materialB.restitution),
            std::sqrt(materialA->friction * materialB.friction),
            std::max(materialA->rollingResistance, materialB.rollingResistance)};
}

Pair makePair(const ContactManifold& manifold) {
    Pair pair{makeBody(manifold.a), makeBody(manifold.b),
              combineMaterials(manifold.a, manifold.b)};
    pair.angularMass = glm::inverse(pair.a.inverseInertia + pair.b.inverseInertia);

    for (const ContactPoint& contact : manifold.contacts) {
        Constraint& c = pair.constraints.emplace_back();
        c.rA = pair.a.armTo(contact.position);
        c.rB = pair.b.armTo(contact.position);
        c.normal = contact.normal;
        glm::vec3 side = std::abs(c.normal.x) < 0.7f ? glm::vec3(1.0f, 0.0f, 0.0f)
                                                     : glm::vec3(0.0f, 0.0f, 1.0f);
        c.tangents[0] = glm::normalize(glm::cross(c.normal, side));
        c.tangents[1] = glm::cross(c.normal, c.tangents[0]);

        auto effectiveMass = [&](const glm::vec3& direction) {
            return 1.0f / (pair.a.response(c.rA, direction) + pair.b.response(c.rB, direction));
        };
        c.normalMass = effectiveMass(c.normal);
        for (int i = 0; i < 2; i++) c.tangentMasses[i] = effectiveMass(c.tangents[i]);

        float approachSpeed =
            -glm::dot(pair.b.velocityAt(c.rB) - pair.a.velocityAt(c.rA), c.normal);
        if (approachSpeed > minBounceSpeed) {
            c.targetNormalVelocity = pair.material.restitution * approachSpeed;
        }
    }
    return pair;
}

void solvePair(Pair& pair) {
    Body& a = pair.a;
    Body& b = pair.b;
    float totalNormalImpulse = 0.0f;

    for (Constraint& c : pair.constraints) {
        auto applyImpulse = [&](const glm::vec3& impulse) {
            a.applyImpulse(c.rA, -impulse);
            b.applyImpulse(c.rB, impulse);
        };

        float normalVelocity = glm::dot(b.velocityAt(c.rB) - a.velocityAt(c.rA), c.normal);
        float missing = c.targetNormalVelocity - normalVelocity;
        float total = std::max(c.normalImpulse + missing * c.normalMass, 0.0f);
        applyImpulse((total - c.normalImpulse) * c.normal);
        c.normalImpulse = total;
        totalNormalImpulse += total;

        // Friction stops the contact sliding, up to its share of the force pressing it together.
        glm::vec3 slip = b.velocityAt(c.rB) - a.velocityAt(c.rA);
        glm::vec2 friction = c.frictionImpulse;
        for (int i = 0; i < 2; i++) {
            friction[i] -= glm::dot(slip, c.tangents[i]) * c.tangentMasses[i];
        }
        float limit = pair.material.friction * c.normalImpulse;
        float length = glm::length(friction);
        if (length > limit) friction *= limit / length;
        glm::vec2 change = friction - c.frictionImpulse;
        c.frictionImpulse = friction;
        applyImpulse(change.x * c.tangents[0] + change.y * c.tangents[1]);
    }

    if (pair.material.rollingResistance > 0.0f) {
        glm::vec3 spin = b.velocity->angular - (a.velocity ? a.velocity->angular : glm::vec3(0.0f));
        glm::vec3 total = pair.rollingImpulse - pair.angularMass * spin;
        float limit = pair.material.rollingResistance * totalNormalImpulse;
        float length = glm::length(total);
        if (length > limit) total *= limit / length;
        a.applyAngularImpulse(pair.rollingImpulse - total);
        b.applyAngularImpulse(total - pair.rollingImpulse);
        pair.rollingImpulse = total;
    }
}

// Moves the bodies apart directly. Doing it through velocity instead would add energy.
void correctPositions(Pair& pair, const ContactManifold& manifold) {
    const ContactPoint& deepest = *std::max_element(
        manifold.contacts.begin(), manifold.contacts.end(),
        [](const ContactPoint& a, const ContactPoint& b) {
            return a.penetrationDepth < b.penetrationDepth;
        });
    float excess = std::max(deepest.penetrationDepth - allowedPenetration, 0.0f);
    glm::vec3 push = correctionShare * excess / (pair.a.inverseMass + pair.b.inverseMass) *
                     deepest.normal;
    if (pair.a.position) pair.a.position->current -= pair.a.inverseMass * push;
    pair.b.position->current += pair.b.inverseMass * push;
}

}  // namespace

// Sequential impulses: fix one contact at a time and repeat, so that all of them end up satisfied
// together, including a whole stack of boxes. Each contact's running total is what gets clamped,
// which lets a later pass take back part of an earlier push.
void ContactResolver::resolveContacts(const std::vector<ContactManifold>& manifolds) {
    std::vector<Pair> pairs;
    pairs.reserve(manifolds.size());
    for (const ContactManifold& manifold : manifolds) pairs.push_back(makePair(manifold));

    for (int iteration = 0; iteration < iterations; iteration++) {
        for (Pair& pair : pairs) solvePair(pair);
    }
    for (size_t i = 0; i < pairs.size(); i++) correctPositions(pairs[i], manifolds[i]);
}
