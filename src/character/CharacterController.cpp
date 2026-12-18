#include "CharacterController.hpp"

#include "components/physics/KinematicBody.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/HeadLook.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/ViewState.hpp"
#include "rendering/CameraConstants.hpp"
#include "core/Core.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/ModelLoader.hpp"

entt::entity CharacterController::activeCharacter = entt::null;

void CharacterController::setActiveCharacter(entt::entity character) {
    activeCharacter = character;
}
// body.speed is tuned as a units/second value for KinematicResolver's collision step clamping
// (see KinematicResolver.cpp), not as an animation multiplier -- baseWalkSpeed converts it into a
// playbackSpeed ratio so 1.0 corresponds to the Walk clip's natural (default) speed.
constexpr float baseWalkSpeed = 4000.0f;

namespace {
bool isJumpClip(const AnimationState& animationState, int clipID) {
    return clipID >= 0 && clipID < (int)animationState.clips.size() &&
           animationState.clips[clipID].name.starts_with("Jump-");
}
}  // namespace

void CharacterController::update(float deltaTime) {
    auto [body, animationState] = Registry.get<KinematicBody, AnimationState>(activeCharacter);

    const int idleID = animationState.nameToID["Idle"];
    int nextClipID = idleID;

    // Leaves the ground carrying whatever sideways speed the body had; the clip depends on whether
    // it was moving, and on the run/walk toggle.
    int takeoffClipID = -1;
    if (body.jumpRequested && body.isGrounded) {
        body.verticalVelocity =
            std::sqrt(2.0f * -CameraConstants::gravity * CameraConstants::jumpHeight);
        body.airVelocity = glm::vec3(body.velocity.x, 0.0f, body.velocity.z);
        body.isGrounded = false;
        body.wasGrounded = false;
        const char* jumpClip = body.movementDirection == MovementDirection::NONE ? "Jump-Idle"
                               : body.movementState == MovementState::RUN        ? "Jump-Run"
                                                                                  : "Jump-Walk";
        takeoffClipID = animationState.nameToID[jumpClip];
    }
    body.jumpRequested = false;

    if (!body.isGrounded) {
        // Keeps the clip it took off with; a fall with no jump gets the standing one.
        nextClipID = takeoffClipID != -1                                ? takeoffClipID
                     : isJumpClip(animationState, animationState.clipID) ? animationState.clipID
                                                                         : animationState.nameToID["Jump-Idle"];
        animationState.playbackSpeed = 1.0f;
    } else if (body.movementDirection != MovementDirection::NONE) {
        std::string clipName;
        switch (body.movementDirection) {
            case MovementDirection::LEFT:
                clipName = "Strafe-Left";
                break;
            case MovementDirection::RIGHT:
                clipName = "Strafe-Right";
                break;
            case MovementDirection::BACKWARD:
                clipName = body.movementState == MovementState::RUN ? "Run-Backwards" : "Walk-Backwards";
                break;
            default:
                clipName = body.movementState == MovementState::RUN ? "Run-Forwards" : "Walk-Forwards";
                break;
        }
        nextClipID = animationState.nameToID[clipName];
        animationState.playbackSpeed = body.speed / baseWalkSpeed;
    } else {
        animationState.playbackSpeed = 1.0f;
    }

    // Locomotion swaps share a stride and phase-match, so they need far less crossfade than
    // easing in or out of Idle, where the whole body pose changes.
    animationState.blendDurationRequest =
        (isJumpClip(animationState, animationState.clipID) || isJumpClip(animationState, nextClipID))
            ? 0.12f
            : (animationState.clipID == idleID || nextClipID == idleID) ? 0.2f : 0.08f;
    animationState.clipID = nextClipID;
    animationState.looping = true;
    body.movementDirection = MovementDirection::NONE;

    if (auto* headLook = Registry.try_get<HeadLook>(activeCharacter)) {
        // The turn of the camera relative to the body, re-expressed in the mesh's own axes.
        glm::quat meshOffset(1.0f, 0.0f, 0.0f, 0.0f);
        if (auto* renderable = Registry.try_get<Renderable>(activeCharacter)) {
            meshOffset = glm::angleAxis(glm::radians(renderable->forwardOffsetDegrees),
                                        CameraConstants::WORLD_UP_AXIS);
        }
        const glm::quat& camera = Registry.get<ViewState>(CameraController::activeCamera).orientation;
        headLook->rotation = glm::inverse(meshOffset) * glm::inverse(body.orientation) * camera *
                             meshOffset;
    }
}

void CharacterController::createNewCharacter(const std::string& name) {
    auto character = ModelRegistry.getEntity(name);  // model only
    Registry.emplace<KinematicBody>(character);
    if (activeCharacter == entt::null) {
        activeCharacter = character;
        Registry.get<CameraState>(CameraController::activeCamera).targetEntity = character;
    }
}

void CharacterController::init() {
    createNewCharacter("Character");
    auto& kinematicBody = Registry.get<KinematicBody>(activeCharacter);
    kinematicBody.position = glm::vec3(0.0f, 10.0f, 0.0f);
}