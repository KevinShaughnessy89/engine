#pragma once

#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

// Pins a light to a bone of an animated entity. Offsets are in the bone's own space.
struct BoneAttachment {
    entt::entity owner = entt::null;
    int boneID = -1;
    glm::vec3 localPosition{0.0f};
    glm::vec3 localDirection{0.0f, 0.0f, 1.0f};
};
