#include "CharacterController.hpp"

#include "components/physics/KinematicBody.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/SkeletonComponent.hpp"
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

void CharacterController::update(float deltaTime) {
    auto [body, animationState] = Registry.get<KinematicBody, AnimationState>(activeCharacter);

    const int idleID = animationState.nameToID["Idle"];
    int nextClipID = idleID;

    if (body.isGrounded && body.movementDirection != MovementDirection::NONE) {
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
        (animationState.clipID == idleID || nextClipID == idleID) ? 0.2f : 0.08f;
    animationState.clipID = nextClipID;
    animationState.looping = true;
    body.movementDirection = MovementDirection::NONE;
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