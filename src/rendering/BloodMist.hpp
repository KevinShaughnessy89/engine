#pragma once

#include "core/PrecompiledHeader.hpp"

// The red cloud and droplets left where an enemy died.
namespace BloodMist {
// Fills a model-space box, placed by modelMatrix, with mist that bursts outward.
void burst(const glm::vec3& boxMin, const glm::vec3& boxMax, const glm::mat4& modelMatrix);
void update(float deltaTime);
void render();
}  // namespace BloodMist
