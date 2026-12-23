#include "CameraController.hpp"

#include "CameraConstants.hpp"
#include "CameraMode.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "vehicle/VehicleManager.hpp"

entt::entity CameraController::activeCamera = entt::null;

// Derives orientation/forward/right/up from yaw/pitch; runs before the character moves.
void CameraController::updateOrientation() {
    auto& view = Registry.get<ViewState>(activeCamera);

    glm::quat yawQuat = glm::angleAxis(view.yaw, CameraConstants::WORLD_UP_AXIS);

    glm::vec3 localRight = glm::rotate(yawQuat, CameraConstants::WORLD_RIGHT_AXIS);

    glm::quat pitchQuat = glm::angleAxis(view.pitch, localRight);

    view.orientation = glm::normalize(pitchQuat * yawQuat);

    view.forward =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_FORWARD_AXIS));

    view.right = glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_RIGHT_AXIS));

    view.up = glm::normalize(glm::cross(view.right, view.forward));
}

// FREE integrates ViewState.deltaPos with no collision; the other modes follow the target.
void CameraController::updatePosition() {
    auto& camState = Registry.get<CameraState>(activeCamera);
    auto& view = Registry.get<ViewState>(activeCamera);

    if (camState.cameraMode == CameraMode::FREE || camState.targetEntity == entt::null) {
        view.position += view.deltaPos;
    } else {
        const glm::vec3& feet = Registry.get<KinematicBody>(camState.targetEntity).position;
        if (camState.cameraMode == CameraMode::FIRST_PERSON) {
            view.position =
                Vehicles.isRiding()
                    ? Vehicles.getEye()
                    : feet + CameraConstants::WORLD_UP_AXIS * CameraConstants::eyeHeight;
        } else {
            view.position = feet - view.forward * CameraConstants::thirdPersonDistance +
                            CameraConstants::WORLD_UP_AXIS * CameraConstants::thirdPersonHeight;
        }
    }
    view.deltaPos = glm::vec3(0.0f);

    view.lookAt = view.position + view.forward;
}

void CameraController::init() {
    auto cameraEntity = Registry.create();
    Registry.emplace<CameraState>(cameraEntity);
    Registry.emplace<ViewState>(cameraEntity);
    activeCamera = cameraEntity;
    setMode(CameraMode::FIRST_PERSON);
}

void CameraController::setMode(CameraMode mode) {
    auto& state = Registry.get<CameraState>(activeCamera);
    state.cameraMode = mode;
    state.modeChangedFlag = true;

    // Up close a 1 m near plane cuts through whatever the character is standing against. The other
    // modes keep it because a nearer one makes distant surfaces flicker.
    DisplayState::nearPlane = state.cameraMode == CameraMode::FIRST_PERSON ? 0.2f : 1.0f;
    Display.updatePerspectiveMatrix();
    std::cout << "Camera mode: " << cameraModeToString(state.cameraMode) << std::endl;
}

void CameraController::togglePerspective() {
    const auto& state = Registry.get<CameraState>(activeCamera);
    if (state.cameraMode == CameraMode::FREE) return;
    setMode(state.cameraMode == CameraMode::FIRST_PERSON ? CameraMode::THIRD_PERSON
                                                         : CameraMode::FIRST_PERSON);
}

void CameraController::setFreeLook(bool enabled) {
    auto& state = Registry.get<CameraState>(activeCamera);
    if (enabled == (state.cameraMode == CameraMode::FREE)) return;
    if (enabled) state.modeBeforeFree = state.cameraMode;
    setMode(enabled ? CameraMode::FREE : state.modeBeforeFree);
}

bool CameraController::isFirstPerson() {
    return Registry.get<CameraState>(activeCamera).cameraMode == CameraMode::FIRST_PERSON;
}

entt::entity CameraController::hiddenEntity() {
    const auto& state = Registry.get<CameraState>(activeCamera);
    if (state.cameraMode == CameraMode::FIRST_PERSON) return state.targetEntity;
    return entt::null;
}
