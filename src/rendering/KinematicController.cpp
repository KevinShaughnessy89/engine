#include "KinematicController.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "collision/CollisionManager.hpp"
#include "collision/KinematicResolver.hpp"
#include "collision/MeshCollider.hpp"
#include "collision/ResolvedConstraint.hpp"
#include "collision/TrunkGrid.hpp"
#include "components/collision/ShapeData.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/CameraMode.hpp"
#include "vehicle/VehicleManager.hpp"
// Gravity, grounding, collision resolution, and the velocity/collider bookkeeping derived from
// the resolved position, for every KinematicBody in the registry. Facing (yaw) is written
// directly by MovementController, not synced from anywhere here.
void KinematicController::update(double deltaTime) {
    for (auto entity : Registry.view<KinematicBody>()) {
        if (!Vehicles.isRider(entity)) updateBody(entity, deltaTime);
    }
}

void KinematicController::updateBody(entt::entity entity, double deltaTime) {
    auto& body = Registry.get<KinematicBody>(entity);
    auto& skeleton = Registry.get<SkeletonComponent>(entity);

    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    auto& cameraState = Registry.get<CameraState>(CameraController::activeCamera);

    // Fold this frame's root motion (local-space, accumulated by AnimationRenderer) into deltaPos
    // as a world-space offset, same contract MovementController uses for input-driven movement.
    glm::mat4 R = glm::mat4_cast(body.orientation);
    if (auto* renderable = Registry.try_get<Renderable>(entity)) {
        R = R * glm::rotate(glm::mat4(1.0f), glm::radians(renderable->forwardOffsetDegrees),
                            CameraConstants::WORLD_UP_AXIS);
    }
    body.deltaPos += glm::vec3(R * glm::vec4(skeleton.pendingRootMotion, 0.0f));
    skeleton.pendingRootMotion = glm::vec3(0.0f);

    const bool wasStanding = body.isGrounded;

    if (!body.isGrounded) {
        body.landingCarryRemaining = 0.0f;
        body.wasGrounded = false;
        body.verticalVelocity += CameraConstants::gravity * deltaTime;
        body.verticalVelocity = std::max(body.verticalVelocity, CameraConstants::terminalVelocity);
        body.targetPosition = body.position + glm::vec3(body.airVelocity.x,
                                                         body.verticalVelocity,
                                                         body.airVelocity.z) * float(deltaTime);
    }

    if (body.isGrounded && body.wasGrounded) {
        body.targetPosition = body.position + body.deltaPos;
    }

    if (body.isGrounded && !body.wasGrounded) {
        body.verticalVelocity = 0.0f;
        body.landingVelocity = body.airVelocity;
        body.landingCarryRemaining = KinematicBody::landingCarrySeconds;
        body.airVelocity = glm::vec3(0.0f);
        body.targetPosition = body.position;
        body.wasGrounded = true;
    }

    // Keeps the jump's momentum through the landing, so the run clip's root motion fading in
    // doesn't leave a gap where the body barely moves.
    if (body.isGrounded && body.landingCarryRemaining > 0.0f) {
        float fade = body.landingCarryRemaining / KinematicBody::landingCarrySeconds;
        body.targetPosition += body.landingVelocity * fade * float(deltaTime);
        body.landingCarryRemaining = std::max(0.0f, body.landingCarryRemaining - float(deltaTime));
    }

    // Moving only sideways, and only as far as the overlap, makes the character slide around a
    // trunk instead of stopping dead.
    if (auto trunks = TrunkGrid::current()) {
        for (const Trunk& trunk : trunks->findNear(body.targetPosition, body.colliderRadius)) {
            bool isAbove = body.targetPosition.y > trunk.base.y + trunk.height;
            bool isBelow = body.targetPosition.y + body.colliderHeight < trunk.base.y;
            if (isAbove || isBelow) continue;

            glm::vec2 offset(body.targetPosition.x - trunk.base.x,
                             body.targetPosition.z - trunk.base.z);
            float distance = glm::length(offset);
            glm::vec2 away = distance > 1e-4f ? offset / distance : glm::vec2(1.0f, 0.0f);
            float overlap = body.colliderRadius + trunk.radius - distance;
            if (overlap <= 0.0f) continue;
            body.targetPosition.x += away.x * overlap;
            body.targetPosition.z += away.y * overlap;
        }
    }

    Vehicles.pushOut(body.targetPosition, body.colliderRadius, body.colliderHeight);

    const MeshCollider::Move move =
        MeshCollider::slide(body.position, body.targetPosition, body.colliderRadius,
                            body.colliderHeight, body.isGrounded);
    body.targetPosition = move.position;
    if (move.hitCeiling) body.verticalVelocity = std::min(body.verticalVelocity, 0.0f);

    CandidateSet candidates = Collision.getCandidates(body.targetPosition);

    std::vector<uint32_t> combinedCandidates;
    for (auto entity : candidates.dynamicCandidates) {
        combinedCandidates.push_back(static_cast<uint32_t>(entity));
    }
    combinedCandidates.insert(combinedCandidates.end(), candidates.triangleCandidates.begin(),
                              candidates.triangleCandidates.end());

    ResolvedConstraint resolvedConstraint = KinematicResolver::resolveCollisionConstraint(
        body.targetPosition, combinedCandidates, body, deltaTime);
    // On a floor, only ground that comes up through it counts, or the body would snap down to it.
    if (move.isStanding && resolvedConstraint.position.y <= move.position.y) {
        resolvedConstraint = ResolvedConstraint{move.position, true};
    } else if (resolvedConstraint.position.y < move.position.y &&
               MeshCollider::slide(move.position, resolvedConstraint.position, body.colliderRadius,
                                   body.colliderHeight, false)
                   .isStanding) {
        // The ground is out of reach under a floor, so fall to that instead.
        resolvedConstraint = ResolvedConstraint{move.position, false};
    }

    body.isGrounded = resolvedConstraint.isGrounded;
    body.position = resolvedConstraint.position;

    body.velocity = (body.position - body.previousPosition) / float(deltaTime);
    // Walking off an edge keeps the walking speed through the fall.
    if (wasStanding && !body.isGrounded) {
        body.airVelocity = glm::vec3(body.velocity.x, 0.0f, body.velocity.z);
    }
    if (cameraState.cameraMode != CameraMode::FREE) {
        constexpr float turnSpeed = 15.0f;  // 1/s, higher turns into a diagonal faster
        body.travelYaw += (body.travelYawTarget - body.travelYaw) *
                          (1.0f - std::exp(-turnSpeed * float(deltaTime)));
        body.orientation =
            glm::angleAxis(body.travelYaw, CameraConstants::WORLD_UP_AXIS) *
            glm::quatLookAt(glm::normalize(glm::vec3(view.forward.x, 0.0f, view.forward.z)),
                            CameraConstants::WORLD_UP_AXIS);
    }
    if (body.previousPosition != body.position) body.previousPosition = body.position;
    body.deltaPos = glm::vec3(0.0f);
}

KinematicController::~KinematicController() {
}

KinematicController::KinematicController() {
}