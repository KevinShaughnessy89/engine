#pragma once

#include "core/PrecompiledHeader.hpp"

// Draws falling rain, its splashes and snow, and shares the weather with every shader that shows it.
namespace RainRenderer {
inline constexpr GLuint weatherBindingPoint = 3;  // must match the Weather block in weather.glsl

void init();
void uploadWeather();
void render();
}  // namespace RainRenderer
