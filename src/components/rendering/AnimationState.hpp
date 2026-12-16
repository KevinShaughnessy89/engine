#pragma once

#include <limits>

#include "AnimationClip.hpp"

struct AnimationState {
    int clipID = 0;         // which AnimationClip this entity is *requested* to play
    int activeClipID = -1;  // clip actually driving the pose; trails clipID by one blend
    int fromClipID = -1;    // clip being crossfaded out, -1 when not blending
    float fromTime = 0.0f;  // seconds into fromClipID, advanced alongside currentTime
    float blendElapsed = 0.0f;           // seconds into the in-flight blend
    float blendDuration = 0.0f;          // duration of the in-flight blend
    float blendDurationRequest = 0.15f;  // duration the next transition will use
    bool isBlending = false;
    int skinSlot =
        std::numeric_limits<int>::max();  // which slice of the shared bone SSBO this entity uses
    float currentTime = 0.0f;             // seconds into activeClipID — advanced every frame
    float playbackSpeed = 1.0f;           // multiplier on deltaTime, default 1.0
    bool looping = true;                  // whether to wrap or clamp at clip end
    int ssboBaseOffset = 0;               // this entity's slice of the shared bone SSBO
    std::vector<AnimationClip> clips;
    std::unordered_map<std::string, int> nameToID;
};