#pragma once

#include "core/MouseObserver.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

// The gun held in first person, fired with the left mouse button.
class Weapon : public MouseObserver {
   public:
    void init();
    void update(float deltaTime);
    void fire();

    void mouseButtonEvent(int button, int action, int mods) override;

    // Tuned live from the debug panel's Weapon tab.
    static inline glm::vec3 offset{0.20f, -0.26f, -0.52f};  // right, up, back from the eye, in m
    static inline float length = 1.425f;                    // m, the model's longest side
    static inline float fireInterval = 0.05f;               // s, shortest time between shots
    static inline float damage = 20.0f;                     // health one shot takes away
    static inline float range = 500.0f;                     // m, how far a shot reaches
    static inline float recoilDistance = 0.04f;             // m, how far a shot pushes it back
    static inline float recoilPitchDegrees = 4.0f;          // how far a shot lifts the muzzle
    static inline float recoilSpeed = 25.0f;                // 1/s, higher kicks and settles faster

    static inline float recoil = 0.0f;  // 0 at rest, 1 at the peak of a shot

   private:
    entt::entity gun = entt::null;
    float modelLength = 1.0f;
    glm::vec3 muzzle{0.0f};  // in the model's space
    float cooldown = 0.0f;
    float recoilVelocity = 0.0f;
};
