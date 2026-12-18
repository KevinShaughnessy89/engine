#pragma once

#include "entt-main/src/entt/entt.hpp"
#include "rendering/CameraConstants.hpp"

class CameraController {
   public:
    static entt::entity activeCamera;

    static void updateOrientation();
    static void updatePosition();
    static void init();
    // Third person, then first person, then free.
    static void cycleMode();
    // The character whose eyes the camera is looking through, or null outside first person.
    static entt::entity hiddenEntity();

    void setMaxYawRate(float value) { CameraConstants::maxYawRate = glm::radians(value); }
    void setMaxPitchRate(float value) { CameraConstants::maxPitchRate = glm::radians(value); }
};