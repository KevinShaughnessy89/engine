#pragma once

#include "core/PrecompiledHeader.hpp"

class ShaderProgram;
class Renderer;

// Draws the grass around the camera, tile by tile. grass.vert builds every blade from its instance
// number, so there is no mesh or texture behind it.
namespace GrassRenderer {
inline constexpr float bladesPerSquareMeter = 192.0f;
// Past fullDensityDistance, density falls off as 1 / distance^densityFalloff.
inline constexpr float fullDensityDistance = 8.0f;
inline constexpr float densityFalloff = 1.35f;
inline constexpr float maxDistance = 160.0f;
inline constexpr float simpleBladeDistance = 20.0f;  // blades are a single triangle past this

// Small tiles nearby waste few blades; large ones far away keep the number of draws down.
inline constexpr float nearTileSize = 4.0f;
inline constexpr float farTileSize = 16.0f;
inline constexpr float handoverStart = 36.0f;
inline constexpr float handoverEnd = 52.0f;

void render(ShaderProgram* shader, Renderer& renderer);
}  // namespace GrassRenderer
