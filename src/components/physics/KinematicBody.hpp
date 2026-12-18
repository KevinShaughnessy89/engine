#pragma once

#include "components/collision/ShapeData.hpp"

enum class MovementState { RUN, WALK };
enum class MovementDirection { NONE, FORWARD, BACKWARD, LEFT, RIGHT };

// Movement/collision state for anything driven directly by input rather than force integration
// (the player character's body) -- position, grounding, and the collider used to resolve against
// the world via KinematicResolver.
struct KinematicBody {
    glm::vec3 position{0.0f};
    glm::vec3 previousPosition{0.0f};
    glm::vec3 targetPosition{0.0f};  // desired position this step, before collision resolution
    glm::vec3 velocity{0.0f};
    glm::vec3 acceleration{0.0f};
    glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;  // facing, independent of ViewState.yaw -- a body only turns, it doesn't
                       // pitch; written by MovementController::setYaw, except in FREE mode
    glm::vec3 deltaPos{0.0f};  // per-frame requested movement; written by MovementController,
                               // consumed and reset by KinematicController::update
    MovementDirection movementDirection =
        MovementDirection::NONE;  // set by MovementController's
                                  // move* functions, selects Walk/Run clip direction; consumed
                                  // and reset by CharacterController::update
    MovementState movementState = MovementState::RUN;

    float speed = 16000.0f / 3.0f;
    float verticalVelocity = 0.0f;  // m/s, up is positive
    // The sideways velocity carried through a jump or a fall; there's no steering in the air.
    glm::vec3 airVelocity{0.0f};
    // Sideways speed kept at landing, faded out while the landing clip's root motion fades in.
    static constexpr float landingCarrySeconds = 0.12f;  // the jump clips' crossfade length
    glm::vec3 landingVelocity{0.0f};
    float landingCarryRemaining = 0.0f;
    bool jumpRequested = false;  // set by MovementController, consumed by CharacterController
    bool isGrounded = false;
    bool wasGrounded = false;
    bool leftFootContact = false;
    bool rightFootContact = false;
    bool leftFootContactPrevious = false;
    bool rightFootContactPrevious = false;
    float groundClearance = 0.0f;  // minimum clearance needed to clear steep slopes without
                                   // losing grounding

    // An upright capsule standing on position. The radius is narrower than the arms reach.
    float colliderRadius = 0.35f;
    float colliderHeight = 1.8f;

    CapsuleData capsule() const {
        CapsuleData capsule;
        capsule.radius = colliderRadius;
        capsule.height = colliderHeight;
        capsule.currentCenter = position + glm::vec3(0.0f, 0.5f * colliderHeight, 0.0f);
        return capsule;
    }
};
