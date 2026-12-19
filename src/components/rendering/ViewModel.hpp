#pragma once

#include "core/PrecompiledHeader.hpp"

// Holds a model in front of the first-person camera; lengths are meters in camera space (-Z ahead).
struct ViewModel {
    glm::vec3 offset{0.0f};
    glm::vec3 pivot{0.0f};  // the model-space point placed at offset
    float scale = 1.0f;
    float recoilBack = 0.0f;
    float recoilPitch = 0.0f;  // radians, muzzle up
};
