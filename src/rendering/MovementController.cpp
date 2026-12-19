#include "MovementController.hpp"

#include <cmath>

#include "CameraController.hpp"
#include "character/CharacterController.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Config.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "core/KeyHandling.hpp"
#include "core/PrecompiledHeader.hpp"
#include "imgui.h"

MovementController::MovementController() {
    setMovementKeyBindings();
    setKeyEventBindings();
}

MovementController::~MovementController() {
}

void MovementController::insertCallbackFunction(int key,
                                                void (MovementController::*function)(double)) {
    movementKeyBindings.emplace(
        key, [this, function](double deltaTime) { (this->*function)(deltaTime); });
}

void MovementController::insertKeyEventCallbackFunction(int key,
                                                        void (MovementController::*function)()) {
    keyEventBindings.emplace(key, [this, function]() { (this->*function)(); });
}

void MovementController::setMovementKeyBindings() {
    insertCallbackFunction(GLFW_KEY_W, &MovementController::moveForward);
    insertCallbackFunction(GLFW_KEY_A, &MovementController::moveLeft);
    insertCallbackFunction(GLFW_KEY_S, &MovementController::moveBackward);
    insertCallbackFunction(GLFW_KEY_D, &MovementController::moveRight);
}

void MovementController::setKeyEventBindings() {
    insertKeyEventCallbackFunction(GLFW_KEY_F, &MovementController::toggleCameraPerspective);
    insertKeyEventCallbackFunction(GLFW_KEY_LEFT_SHIFT, &MovementController::toggleMovementState);
    insertKeyEventCallbackFunction(GLFW_KEY_SPACE, &MovementController::jump);
}

void MovementController::onKeyEvent(int key, int scancode, int action, int mods) {
    if (action != GLFW_PRESS) return;
    auto it = keyEventBindings.find(key);
    if (it != keyEventBindings.end()) {
        it->second();
    }
}

void MovementController::toggleCameraPerspective() {
    CameraController::togglePerspective();
}

void MovementController::onContinuousInput(double deltaTime, const KeyHandling& keyHandler) {
    Registry.get<KinematicBody>(CharacterController::activeCharacter).moveInput = glm::ivec2(0);
    for (const auto& [key, func] : movementKeyBindings) {
        if (keyHandler.isKeyPressed(key)) {
            func(deltaTime);
        }
    }
}

double movementLastX = Config::SCREEN_HEIGHT / 2.0;
double movementLastY = Config::SCREEN_WIDTH / 2.0;
void MovementController::mouseCursorEvent(double xposIn, double yposIn) {
    float xpos = static_cast<float>(xposIn);
    float ypos = static_cast<float>(yposIn);

    if (firstMouse) {
        movementLastX = xpos;
        movementLastY = ypos;
        firstMouse = false;
    }

    float xOffset = xpos - movementLastX;
    float yOffset = movementLastY - ypos;  // reversed for typical "screen up is positive pitch"

    movementLastX = xpos;
    movementLastY = ypos;

    if (ImGui::GetIO().WantCaptureMouse || Game::showInventory) return;

    setYaw(glm::radians(xOffset));
    setPitch(glm::radians(yOffset));
}

float movementWrapAngle(float angle) {
    const float TWO_PI = glm::two_pi<float>();
    angle = fmod(angle, TWO_PI);
    if (angle < 0.0f) angle += TWO_PI;
    return angle;
}

void MovementController::setPitch(float radians) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    float delta = radians * CameraConstants::mouseSensitivity;
    delta = glm::clamp(delta, -glm::radians(CameraConstants::maxPitchRate),
                       glm::radians(CameraConstants::maxPitchRate));
    view.pitch += delta;
    view.pitch = glm::clamp(view.pitch, glm::radians(-89.0f), glm::radians(89.0f));
}

// Always turns the camera. Only turns the character's body when it's actually the thing being
// controlled -- otherwise looking around in FREE would spin the character in place while
// it's sitting there unattended.
void MovementController::setYaw(float radians) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    float delta = -radians * CameraConstants::mouseSensitivity;
    delta = glm::clamp(delta, -CameraConstants::maxYawRate, CameraConstants::maxYawRate);
    view.yaw += delta;
    view.yaw = movementWrapAngle(view.yaw);
}

// WASD drives exactly one thing depending on mode: the free camera in FREE, or the character's
// body otherwise -- never both, so the unattended one doesn't drift off on its own. The body's
// position comes entirely from the animation clip's root motion (see
// KinematicController::updateBody), so WASD only signals movement intent for clip selection.
void MovementController::applyMovement(const glm::vec3& freeVector, double deltaTime) {
    auto& camState = Registry.get<CameraState>(CameraController::activeCamera);
    if (camState.cameraMode == CameraMode::FREE) {
        auto& view = Registry.get<ViewState>(CameraController::activeCamera);
        view.deltaPos += freeVector * view.speed * (float)deltaTime;
    }
}

void MovementController::applyDirection(const glm::ivec2& direction) {
    auto& camState = Registry.get<CameraState>(CameraController::activeCamera);
    if (camState.cameraMode != CameraMode::FREE) {
        auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
        body.moveInput += direction;
    }
}

void MovementController::moveForward(double deltaTime) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::vec3 forward =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_FORWARD_AXIS));
    applyMovement(forward, deltaTime);
    applyDirection(glm::ivec2(0, 1));
}

void MovementController::moveBackward(double deltaTime) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::vec3 forward =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_FORWARD_AXIS));
    applyMovement(-forward, deltaTime);
    applyDirection(glm::ivec2(0, -1));
}

void MovementController::moveRight(double deltaTime) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::vec3 forward =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_FORWARD_AXIS));
    glm::vec3 right =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_RIGHT_AXIS));
    glm::vec3 up = glm::normalize(glm::cross(right, forward));
    glm::vec3 freeVector = glm::cross(forward, up);
    applyMovement(freeVector, deltaTime);
    applyDirection(glm::ivec2(1, 0));
}

void MovementController::toggleMovementState() {
    auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    body.movementState =
        body.movementState == MovementState::RUN ? MovementState::WALK : MovementState::RUN;
}

// The free camera has no body to lift, and CharacterController decides whether it can leave the
// ground.
void MovementController::jump() {
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    auto& camState = Registry.get<CameraState>(CameraController::activeCamera);
    if (camState.cameraMode == CameraMode::FREE) return;
    Registry.get<KinematicBody>(CharacterController::activeCharacter).jumpRequested = true;
}

void MovementController::moveLeft(double deltaTime) {
    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::vec3 forward =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_FORWARD_AXIS));
    glm::vec3 right =
        glm::normalize(glm::rotate(view.orientation, CameraConstants::WORLD_RIGHT_AXIS));
    glm::vec3 up = glm::normalize(glm::cross(right, forward));
    glm::vec3 freeVector = glm::cross(forward, up);
    applyMovement(-freeVector, deltaTime);
    applyDirection(glm::ivec2(-1, 0));
}
