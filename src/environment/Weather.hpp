#pragma once

#include "core/PrecompiledHeader.hpp"

// The current weather, eased between types so clouds gather before rain and the ground dries after.
namespace Weather {
enum class Type { Sunny, Rain, Snow };

inline Type type = Type::Sunny;
inline bool changesOnItsOwn = true;
inline float timeUntilChange = 180.0f;  // seconds

// How far along each effect is, 0 to 1. Everything drawn reads these, never the type.
inline float overcast = 0.0f;
inline float rain = 0.0f;  // falling now
inline float snow = 0.0f;  // falling now
inline float wetness = 0.0f;
inline float snowDepth = 0.0f;  // metres lying on the ground
inline float snowCover = 0.0f;  // how much of the ground that hides, worked out from the depth
inline float snowShare = 0.0f;  // how much of what falls is snow rather than rain
inline float time = 0.0f;  // seconds of weather simulated, so it all stops when the world is paused

inline float transitionTime = 25.0f;  // seconds from clear to overcast
inline float wettingTime = 30.0f;
inline float dryingTime = 120.0f;
inline float rainStrength = 0.8f;       // how heavy rain gets, 0 to 1
inline float snowStrength = 0.8f;
inline float snowfallRate = 0.12f;      // metres a minute in the heaviest snow
inline float meltRate = 0.12f;          // metres a minute, faster in rain
inline float deepestSnow = 0.5f;        // metres; SnowTrail can't store marks deeper than this
inline float windSpeed = 2.5f;          // m/s
inline float rainVisibility = 2500.0f;  // metres you can see through the heaviest rain
inline float snowVisibility = 900.0f;
inline float rainVolume = 0.6f;
inline float snowVolume = 0.6f;

// Rain and snow are boxes of drops repeating around the camera, every 24 m near it and 72 m beyond.
inline constexpr float fallBoxSize = 72.0f;   // must match FAR_BOX in fallingBox.glsl
inline constexpr int fallSpeedFractions = 8;  // must match SPEED_FRACTIONS in fallingBox.glsl
inline glm::vec3 rainVelocity{0.0f, -9.0f, 0.0f};  // m/s
inline glm::vec3 rainFallen{0.0f};  // how far it has fallen, wrapped where every drop repeats
inline glm::vec3 snowFallen{0.0f};

void setType(Type newType);
void update(float deltaTime);
}  // namespace Weather
