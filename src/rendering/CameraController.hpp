#pragma once

#include "entt-main/src/entt/entt.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraMode.hpp"

class CameraController {
   public:
    static entt::entity activeCamera;

    static void updateOrientation();
    static void updatePosition();
    static void init();
    static void setMode(CameraMode mode);
    // Swaps first and third person; does nothing in free look, which only the debug panel controls.
    static void togglePerspective();
    static void setFreeLook(bool enabled);
    // The character whose eyes the camera is looking through, or null outside first person.
    static entt::entity hiddenEntity();
    static bool isFirstPerson();

    void setMaxYawRate(float value) { CameraConstants::maxYawRate = glm::radians(value); }
    void setMaxPitchRate(float value) { CameraConstants::maxPitchRate = glm::radians(value); }
};