#pragma once

#include "core/Config.hpp"

// Populated by DisplayManager (on construction and on window resize via setAspectValues), read by
// anything that needs the camera's perspective parameters without including the whole
// DisplayManager -- same role ShadowState plays for the shadow map data.
namespace DisplayState {
inline static GLFWwindow* window = nullptr;
inline float nearPlane = 1.0f;
inline float farPlane = 100000.0f;
inline float perspectiveFOV = 75.0f;
// Not static: that would give every source file its own copy, which resizing doesn't reach.
inline float screenWidth = static_cast<float>(Config::SCREEN_WIDTH);
inline float screenHeight = static_cast<float>(Config::SCREEN_HEIGHT);
// Share of the window's width and height the 3D scene is drawn at, before stretching to fit.
inline float renderScale = 0.75f;
inline int sceneWidth() { return std::max(1, static_cast<int>(screenWidth * renderScale)); }
inline int sceneHeight() { return std::max(1, static_cast<int>(screenHeight * renderScale)); }
inline float aspect = 0.0f;
inline glm::mat4 perspectiveMatrix = glm::mat4(1.0f);
}  // namespace DisplayState
