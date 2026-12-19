#pragma once

#include "core/PrecompiledHeader.hpp"

// The flash and sparks thrown from the gun's muzzle by a shot.
namespace MuzzleFlash {
void burst(const glm::vec3& muzzle, const glm::vec3& forward);
// Takes the muzzle's current place, since the flash stays on it while the sparks fly free.
void update(float deltaTime, const glm::vec3& muzzle, const glm::vec3& forward);
void render();
}  // namespace MuzzleFlash
