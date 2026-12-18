#pragma once

#include "core/KeyObserver.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

// A spot light on the active character's forehead, switched by a key.
class Headlamp : public KeyObserver {
   public:
    static constexpr int toggleKey = GLFW_KEY_T;

    void init();
    void toggle();

    void onKeyEvent(int key, int scancode, int action, int mods) override;
    void onContinuousInput(double deltaTime, const KeyHandling& keyHandler) override {}

   private:
    // The light's characteristics.
    static inline const glm::vec3 color{1.0f, 0.95f, 0.85f};
    static inline const float intensity = 60.0f;  // radiance at 1 m
    static inline const float range = 120.0f;      // the light fades to nothing at this distance
    static inline const float innerAngle = glm::radians(45.0f);  // full brightness inside this
    static inline const float outerAngle = glm::radians(60.0f);  // no light outside this

    // How far the beam is tilted up from the head's forward, so it meets the screen-center crosshair.
    static inline const float pitchUp = glm::radians(20.0f);

    // Where on the head it sits, as fractions of the head bone's length (bone to top of head).
    static inline const float foreheadHeight = 0.6f;
    static inline const float foreheadDepth = 0.45f;

    entt::entity lamp = entt::null;
};
