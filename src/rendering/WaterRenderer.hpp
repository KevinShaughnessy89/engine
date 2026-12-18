#pragma once

#include "core/PrecompiledHeader.hpp"

class ShaderProgram;
class Renderer;

// Draws the sea at DebugState::seaLevel over a copy of the scene, which it refracts and reflects.
namespace WaterRenderer {
void render(ShaderProgram* shader, const Renderer& renderer);
}  // namespace WaterRenderer
