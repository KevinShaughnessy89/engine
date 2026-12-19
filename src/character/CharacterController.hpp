#pragma once

#include "entt-main/src/entt/entt.hpp"

// Map of animation states per model
// Determine current animation based on keyboard feedback - clipID, looping
// Determine character orientation

struct CharacterController {
   public:
    static entt::entity activeCharacter;
    static inline float footstepVolume = 0.5f;

    void setActiveCharacter(entt::entity character);
    void createNewCharacter(const std::string& name);
    void init();
    void update(float deltaTime);
    void updateVitals(float deltaTime);
    void checkFootStep();  // plays a sound for each foot that lands, matching the ground there
};