#pragma once
#include "core/PrecompiledHeader.hpp"

// A burning campfire, as a component. ItemManager lights it and Flames draws its fire.
struct Campfire {
    static constexpr float lightHeight = 0.8f;  // m above the ground, clear of the logs

    // Tuned live from the debug panel's Campfire tab.
    static inline glm::vec3 lightColor{1.0f, 0.5f, 0.18f};
    static inline float lightIntensity = 14.0f;  // radiance at 1 m
    static inline float lightRange = 30.0f;      // m
    static inline float flicker = 0.25f;         // share of the light that comes and goes

    float age = 0.0f;              // s
    float unspawnedFlames = 0.0f;  // fraction of a particle carried to the next frame
};
