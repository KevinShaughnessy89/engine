#pragma once

#include "core/PrecompiledHeader.hpp"

class ShaderProgram;

// Draws the sea as one flat sheet at DebugState::seaLevel; terrain above it hides it.
namespace WaterRenderer {
void render(ShaderProgram* shader);
}  // namespace WaterRenderer
