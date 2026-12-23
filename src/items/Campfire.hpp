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

    static constexpr float maxFuel = 1200.0f;  // s of burning it can hold
    static constexpr float kindling = 120.0f;  // s of wood it takes to light one
    static inline float dryingRadius = 5.0f;   // m
    static inline float radiantPower = 60000.0f;  // W; about six real campfires, or wind beats it
    static inline float widestMelt = 1.7f;     // m of bare ground around one that's burned a while

    bool isHearth = false;         // the lodge's fire: never burns out and only warms its room
    float flameScale = 1.0f;       // size of the flames next to an open campfire's
    float fuel = 0.0f;             // s left to burn
    float meltRadius = 0.8f;       // m; already clear of the logs when it's lit
    float age = 0.0f;              // s
    float unspawnedFlames = 0.0f;  // fraction of a particle carried to the next frame

    // 1 while it burns well, sinking to embers over its last 90 s, and 0 once it's out.
    float strength() const {
        return fuel <= 0.0f ? 0.0f : glm::mix(0.35f, 1.0f, std::min(fuel / 90.0f, 1.0f));
    }
};
