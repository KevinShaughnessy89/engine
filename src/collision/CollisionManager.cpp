#include "CollisionManager.hpp"

#include "collision/CollisionResult.hpp"
#include "collision/ContactManifold.hpp"
#include "collision/MeshCollider.hpp"
#include "collision/TrunkGrid.hpp"
#include "collision/shapes/OBB.hpp"
#include "collision/shapes/Sphere.hpp"
#include "collision/shapes/Triangle.hpp"
#include "components/collision/ShapeData.hpp"
#include "components/physics/JustCreated.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "core/CommandBuffer.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/GridHelper.hpp"
#include "environment/TerrainConfig.hpp"
#include "environment/TriangleManager.hpp"
#include "vehicle/Vehicle.hpp"

CandidateSet CollisionManager::getCandidates(const glm::vec3& position) {
    CandidateSet candidates;

    CollisionShapeGrid* terrain = Chunks.getTerrainAt(position);
    if (!terrain) return candidates;  // chunk at this position hasn't streamed in yet

    candidates.triangleCandidates = terrain->getAdjacentTriangles(position);
    candidates.dynamicCandidates = terrain->getAdjacentObjects(position);

    return candidates;
}

std::vector<ContactManifold> CollisionManager::checkIntersectionsAtPoint(
    const glm::vec3& position, const ShapeData& incidentVolume) {
    CandidateSet candidates = getCandidates(position);
    return checkIntersectionsFromCandidates(candidates.dynamicCandidates,
                                            candidates.triangleCandidates, incidentVolume);
}

std::vector<ContactManifold> CollisionManager::checkIntersectionsFromCandidates(
    const std::vector<entt::entity>& dynamicCandidates,
    const std::vector<uint32_t>& triangleCandidates, const ShapeData& incidentVolume) {
    std::vector<ContactManifold> results;

    for (auto candidate : dynamicCandidates) {
        ShapeData& shapeData = Registry.get<ShapeData>(candidate);
        CollisionResult result = checkIntersection(shapeData, incidentVolume);
        if (result.collided) {
            results.push_back(populateManifold(incidentVolume, shapeData, result));
        }
    }

    for (auto triangleId : triangleCandidates) {
        const TriangleData& triangleData = Triangles.get(triangleId);
        CollisionResult result = checkIntersection(incidentVolume, triangleData);
        if (result.collided) {
            results.push_back(populateManifold(incidentVolume, triangleData, result));
        }
    }

    return results;
}

// Balls touch the ground at one point. Boxes touch it with whichever corners are below it, and
// those off-center pushes are what tip a box over onto a face.
static ContactManifold findTerrainContacts(entt::entity entity) {
    ContactManifold manifold(entt::null, entity);
    manifold.maxContacts = 8;
    auto addContact = [&manifold](const glm::vec3& point, float radius) {
        float height;
        if (!Chunks.sampleBakedHeight(point.x, point.z, height)) return;

        // Skips the costlier normal for anything clearly in the air.
        if (point.y - radius > height + 2.0f * radius + 0.1f) return;

        glm::vec3 normal = Chunks.sampleBakedNormal(point.x, point.z);
        float depth = radius - (point.y - height) * normal.y;
        if (depth > 0.0f) manifold.addContactPoint(point - normal * radius, normal, depth);
    };

    const ShapeData& shape = Registry.get<ShapeData>(entity);
    if (auto* sphere = std::get_if<SphereData>(&shape.data)) {
        addContact(sphere->currentCenter, sphere->radius);
    } else if (auto* box = std::get_if<OBBData>(&shape.data)) {
        for (const glm::vec3& corner : box->currentCorners) addContact(corner, 0.0f);
    }
    return manifold;
}

static float boundingRadius(const ShapeData& shape) {
    if (auto* box = std::get_if<OBBData>(&shape.data)) return glm::length(box->halfExtents);
    return std::visit(ExtentAlongDirectionVisitor{glm::vec3(0.0f, 1.0f, 0.0f)}, shape.data);
}

static glm::vec3 centerOf(const ShapeData& shape) {
    return std::visit([](const auto& data) { return data.currentCenter; }, shape.data);
}

// Adds a manifold if the capsule touches the entity. owner is null for trees.
static void findCapsuleContacts(const CapsuleData& capsule, entt::entity owner, entt::entity entity,
                                std::vector<ContactManifold>& manifolds) {
    const ShapeData& shape = Registry.get<ShapeData>(entity);
    ContactManifold manifold(owner, entity);
    if (auto* sphere = std::get_if<SphereData>(&shape.data)) {
        CollisionResult result = Capsule::intersectWithSphere(capsule, *sphere);
        if (!result.collided) return;
        Capsule::populateContactManifoldWithSphere(capsule, *sphere, manifold, result);
    } else if (auto* box = std::get_if<OBBData>(&shape.data)) {
        CollisionResult result = Capsule::intersectWithOBB(capsule, *box);
        if (!result.collided) return;
        Capsule::populateContactManifoldWithOBB(capsule, *box, manifold, result);
    }
    if (!manifold.contacts.empty()) manifolds.push_back(std::move(manifold));
}

static constexpr float wakeSpeed = 0.2f;

static void findCharacterContacts(const std::vector<entt::entity>& dynamicObjects,
                                  std::vector<ContactManifold>& manifolds) {
    for (auto [character, body] : Registry.view<KinematicBody>().each()) {
        CapsuleData capsule = body.capsule();
        bool isMoving = glm::length(body.velocity) > wakeSpeed;
        for (auto entity : dynamicObjects) {
            // KinematicController keeps characters out of these, and one may be riding it.
            if (Registry.all_of<Vehicle>(entity)) continue;
            const ShapeData& shape = Registry.get<ShapeData>(entity);
            float reach = 0.5f * capsule.height + boundingRadius(shape);
            if (glm::distance2(capsule.currentCenter, centerOf(shape)) > reach * reach) continue;

            auto& sleep = Registry.get<Sleep>(entity);
            if (isMoving) sleep.wake();
            if (sleep.isAwake) findCapsuleContacts(capsule, character, entity, manifolds);
        }
    }
}

// Finds every touching pair that includes a body that's awake.
std::vector<ContactManifold> CollisionManager::checkDynamicIntersections(
    const std::vector<entt::entity>& dynamicObjects) {
    std::vector<ContactManifold> results;
    for (size_t i = 0; i < dynamicObjects.size(); i++) {
        for (size_t j = i + 1; j < dynamicObjects.size(); j++) {
            entt::entity a = dynamicObjects[i], b = dynamicObjects[j];
            auto& sleepA = Registry.get<Sleep>(a);
            auto& sleepB = Registry.get<Sleep>(b);
            if (!sleepA.isAwake && !sleepB.isAwake) continue;

            const ShapeData& shapeA = Registry.get<ShapeData>(a);
            const ShapeData& shapeB = Registry.get<ShapeData>(b);
            float reach = boundingRadius(shapeA) + boundingRadius(shapeB);
            if (glm::distance2(centerOf(shapeA), centerOf(shapeB)) > reach * reach) continue;

            // Anything moving this close wakes its neighbour, touching or not: it may be the
            // support the neighbour was resting on. One that's still supported dozes off again.
            if (glm::length(Registry.get<Velocity>(a).linear) > wakeSpeed ||
                glm::length(Registry.get<Velocity>(b).linear) > wakeSpeed) {
                sleepA.wake();
                sleepB.wake();
            }

            CollisionResult result = checkIntersection(shapeA, shapeB);
            if (!result.collided) continue;

            ContactManifold manifold(a, b);
            std::visit(ManifoldVisitor{manifold, result}, shapeA.data, shapeB.data);
            if (manifold.contacts.empty()) continue;

            sleepA.isSupported = sleepB.isSupported = true;
            results.push_back(std::move(manifold));
        }
    }
    return results;
}

void CollisionManager::processCollisions() {
    auto view = Registry.view<Velocity, ShapeData, Sleep>(entt::exclude<JustCreated>);
    std::vector<entt::entity> dynamicObjects(view.begin(), view.end());
    for (auto entity : dynamicObjects) {
        auto& sleep = Registry.get<Sleep>(entity);
        if (sleep.isAwake) sleep.isSupported = false;
    }

    std::vector<ContactManifold> manifolds = checkDynamicIntersections(dynamicObjects);
    findCharacterContacts(dynamicObjects, manifolds);

    // A sleeper still needs the ground and trees to hold it while something awake leans on it.
    std::unordered_set<entt::entity> leanedOn;
    for (const ContactManifold& manifold : manifolds) {
        leanedOn.insert(manifold.a);
        leanedOn.insert(manifold.b);
    }
    std::shared_ptr<const TrunkGrid> trunks = TrunkGrid::current();
    for (auto entity : dynamicObjects) {
        auto& sleep = Registry.get<Sleep>(entity);
        if (!sleep.isAwake && !leanedOn.contains(entity)) continue;

        const ShapeData& shape = Registry.get<ShapeData>(entity);
        if (trunks) {
            for (const Trunk& trunk : trunks->findNear(centerOf(shape), boundingRadius(shape))) {
                findCapsuleContacts(trunk.capsule(), entt::null, entity, manifolds);
            }
        }

        if (const auto* vehicle = Registry.try_get<Vehicle>(entity)) {
            if (vehicle->groundedWheels > 0) sleep.isSupported = true;

            // Buildings are bare triangles, which balls filling the box are enough to feel.
            const auto& box = std::get<OBBData>(shape.data);
            const float radius = std::min(box.halfExtents.x, box.halfExtents.y);
            const glm::vec3 inner = box.halfExtents - radius;
            ContactManifold walls(entt::null, entity);
            walls.maxContacts = 6;
            std::shared_lock lock(MeshCollider::mutex);
            for (float x : {-1.0f, 1.0f}) {
                for (float z : {-1.0f, 0.0f, 1.0f}) {
                    const glm::vec3 center = box.currentCenter +
                                             box.currentAxes[0] * (x * inner.x) +
                                             box.currentAxes[2] * (z * inner.z);
                    glm::vec3 point;
                    if (!MeshCollider::findDeepest(center, radius, point)) continue;
                    const float distance = glm::distance(center, point);
                    if (distance < 1e-4f) continue;
                    walls.addContactPoint(point, (center - point) / distance, radius - distance);
                }
            }
            if (!walls.contacts.empty()) manifolds.push_back(std::move(walls));
        }

        ContactManifold manifold = findTerrainContacts(entity);
        if (manifold.contacts.empty()) continue;
        sleep.isSupported = true;
        manifolds.push_back(std::move(manifold));
    }

    contactResolver.resolveContacts(manifolds);
}

CollisionResult CollisionManager::checkIntersection(const ShapeData& objectA,
                                                    const ShapeData& objectB) {
    return std::visit(CollisionVisitor{}, objectA.data, objectB.data);
}

CollisionResult CollisionManager::checkIntersection(const ShapeData& objectA,
                                                    const TriangleData& triangleB) {
    return std::visit(CollisionVisitor{}, objectA.data,
                      std::variant<TriangleData, SphereData, OBBData>(triangleB));
}

ContactManifold CollisionManager::populateManifold(const ShapeData& objectA,
                                                   const ShapeData& objectB,
                                                   CollisionResult result) {
    ContactManifold manifold(objectA.owner, objectB.owner);

    std::visit(ManifoldVisitor{manifold, result}, objectA.data, objectB.data);

    return manifold;
}

// Triangles have no owning entity - only objectA contributes an owner to the manifold.
ContactManifold CollisionManager::populateManifold(const ShapeData& objectA,
                                                   const TriangleData& triangleB,
                                                   CollisionResult result) {
    ContactManifold manifold(objectA.owner, entt::null);

    std::visit(ManifoldVisitor{manifold, result}, objectA.data,
               std::variant<TriangleData, SphereData, OBBData>(triangleB));

    return manifold;
}