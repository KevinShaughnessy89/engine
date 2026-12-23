#pragma once

#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

class ShaderProgram;
class Renderer;

// Draws the grass around the camera: grassBlades.comp works out each blade, grass.vert builds it.
namespace GrassRenderer {
// Both are set live from the debug panel's Foliage tab.
inline float bladesPerSquareMeter = 150.0f;
inline float maxDistance = 200.0f;
// Past fullDensityDistance, density falls off as 1 / distance^densityFalloff.
inline constexpr float fullDensityDistance = 8.0f;
inline constexpr float densityFalloff = 1.35f;
inline constexpr float simpleBladeDistance = 20.0f;  // blades are a single triangle past this

// Small tiles nearby waste few blades; large ones far away keep the number of draws down.
inline constexpr float nearTileSize = 4.0f;
inline constexpr float farTileSize = 16.0f;
inline constexpr float handoverStart = 36.0f;
inline constexpr float handoverEnd = 52.0f;

// The terrain entity supplies the camera, sun and shadow uniforms the compute pass shares.
void render(ShaderProgram* shader, Renderer& renderer, entt::entity terrain);
}  // namespace GrassRenderer
