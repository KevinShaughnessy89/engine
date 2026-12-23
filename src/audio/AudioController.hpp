#pragma once

#include "entt-main/src/entt/entt.hpp"
#include "fmod/api/core/inc/fmod.hpp"

namespace AudioController {

struct Sound {
    std::string name;
    FMOD::Sound* soundPtr = nullptr;
    bool is3D = false;
    bool isLooping = false;
    bool hasLoopPoints = false;
    float loopFrequency = 0.0f;  // 0 -> not periodic
    float timeSinceLastPlay = 0.0f;
    std::vector<FMOD::Channel*> activeChannels;
};

inline std::unordered_map<std::string, Sound> soundMap;
inline entt::dispatcher audioEvents;
inline FMOD::System* system;

void init();
void update(double deltaTime);
void loadSound(const std::string& name, const std::string& filename, bool is3D = false,
               bool isLooping = false);
// Makes a looping sound play its beginning once, then repeat only this part. In samples.
void setLoopPoints(const std::string& name, unsigned int start, unsigned int end);
void playSound(const std::string& name, float volume = 1.0f, float pitch = 1.0f,
               unsigned int startMs = 0);
void stopSound(const std::string& name);
// Keeps a looping sound going at this volume, with no audible seam; call every frame.
void setLoopVolume(const std::string& name, float volume);
void setPaused(bool paused);
void cleanup();
};  // namespace AudioController
