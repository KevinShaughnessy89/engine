#pragma once

#include "core/PrecompiledHeader.hpp"

// A cone of light. Its owner writes position/direction, or pins it to a bone with BoneAttachment.
struct SpotLightSource {
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;  // radiance at 1 m; falls off with the square of distance
    float range = 10.0f;     // light fades to nothing at this distance
    float innerAngle = glm::radians(15.0f);  // full brightness inside this half-angle
    float outerAngle = glm::radians(30.0f);  // nothing outside this half-angle
    float coneFalloff = 2.0f;  // edge sharpness: 1 is linear, higher gives a tighter hotspot
    bool castsShadow = false;  // costs a scene redraw per frame, so only the nearest few get one
    bool enabled = true;
};
