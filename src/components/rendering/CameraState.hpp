#pragma once

#include "entt-main/src/entt/entt.hpp"
#include "rendering/CameraMode.hpp"

// Camera-controller bookkeeping only. Position/movement/orientation state lives in ViewState,
// attached alongside this on the camera entity.
struct CameraState {
    CameraMode cameraMode = CameraMode::FIRST_PERSON;
    CameraMode modeBeforeFree = CameraMode::FIRST_PERSON;  // restored when free look ends
    bool modeChangedFlag = false;
    // Followed in first and third person, e.g. CharacterController::activeCharacter.
    entt::entity targetEntity = entt::null;
};
