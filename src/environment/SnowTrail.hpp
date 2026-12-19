#pragma once

#include "core/PrecompiledHeader.hpp"

// Remembers where feet have pressed into the snow around the player, for the ground shaders to
// carve and for the player to be slowed by whatever is still untrodden.
namespace SnowTrail {
inline constexpr int textureUnit = 28;      // must match snowTrail's binding in snowCover.glsl
inline constexpr float windowSize = 96.0f;  // metres across; must match TRAIL_SIZE there
inline constexpr float range = 0.51f;       // deepest mark in metres; must match TRAIL_RANGE there

inline glm::vec2 center{0.0f};     // of the window, which follows the player
inline float wadingSpeed = 1.0f;   // share of normal speed the player can manage right now
inline float snowDrag = 0.55f;     // share of speed lost in the deepest snow

// Untouched depth at a point in metres; must agree with snowOnGround in snowCover.glsl.
float fallenDepth(float x, float z, float groundHeight);
void update(float deltaTime);  // main thread only: it uploads a texture
}  // namespace SnowTrail
