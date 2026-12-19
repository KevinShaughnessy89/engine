#pragma once

#include "core/PrecompiledHeader.hpp"

// Light thrown evenly in every direction. It casts no shadows.
struct PointLightSource {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;     // radiance at 1 m; falls off with the square of distance
    float range = 10.0f;        // light fades to nothing at this distance
    float sourceRadius = 0.1f;  // m, size of the glowing thing; nothing gets brighter inside it
    bool enabled = true;
};
