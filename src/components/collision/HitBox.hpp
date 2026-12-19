#pragma once

#include "core/PrecompiledHeader.hpp"

// A box in the entity's model space that shots are tested against.
struct HitBox {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    float pendingDamage = 0.0f;  // added by Weapon, taken by whoever owns the entity's health
};
