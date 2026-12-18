#pragma once

#include "core/PrecompiledHeader.hpp"

// Lets something other than the clips aim a character's head, found once when the character loads.
struct HeadLook {
    int headBone = -1;
    glm::mat3 bindRotation{1.0f};  // the head bone's bind orientation in model space, scale included
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};  // turn from the bind pose in model space, set every frame
};
