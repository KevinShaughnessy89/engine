#pragma once

namespace CameraConstants {
const glm::vec3 WORLD_UP_AXIS = glm::vec3(0.0f, 1.0f, 0.0f);
const glm::vec3 WORLD_FORWARD_AXIS = glm::vec3(0.0f, 0.0f, -1.0f);
const glm::vec3 WORLD_RIGHT_AXIS = glm::cross(WORLD_FORWARD_AXIS, WORLD_UP_AXIS);
inline float mouseSensitivity = 1.f;
inline float terminalVelocity = -56.f;  // m/s
inline float gravity = -9.81f;          // m/s^2
inline float jumpHeight = 1.0f;         // m, how high a standing jump lifts the feet
inline float maxYawRate = 10.f;
inline float eyeHeight = 1.7f;  // above the character's feet
inline float maxPitchRate = 10.f;
inline float thirdPersonDistance = 5.f;  // how far behind the body the camera trails
inline float thirdPersonHeight = 2.f;    // how far above the body the camera sits
};  // namespace CameraConstants