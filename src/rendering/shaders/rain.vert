#version 420 core

// Builds each streak from its number: a ribbon along the drop's path, as a shutter would blur it.
#include "fallingBox.glsl"
#include "lodge.glsl"
#include "rainLight.glsl"

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform vec3 velocity;
uniform float screenHeight;

out vec2 streak;  // x -1 to 1 across, y 0 to 1 along
flat out vec3 litColor;
flat out float opacity;

const float EXPOSURE = 0.035;  // seconds of falling that one streak shows

void main() {
    streak = vec2(0.0);
    litColor = vec3(0.0);
    opacity = 0.0;
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);

    // Alternate, so lighter rain thins both layers alike.
    bool isFar = gl_InstanceID % 2 == 1;
    float speed;
    vec3 center = fallingCenter(gl_InstanceID, isFar, speed);
    float fade = fallingFade(center, isFar);
    float viewDistance = max(length(center), 1e-3);
    vec3 viewCenter = mat3(view) * center;
    if (fade <= 0.0 || viewCenter.z > 0.0 || underLodge((viewPos + center).xz)) return;

    vec3 viewRay = center / viewDistance;
    vec3 along = normalize(velocity);
    vec3 side = cross(along, viewRay);
    side /= max(length(side), 1e-3);

    // Never thinner than a pixel, fading instead, so distant streaks don't flicker.
    float width = isFar ? 0.009 : 0.004;
    float pixelSize = 2.0 * viewDistance / (projection[1][1] * screenHeight);
    float drawnWidth = max(width, 1.2 * pixelSize);
    float streakLength = length(velocity) * speed * EXPOSURE * (isFar ? 2.0 : 1.0);

    streak = vec2(float(gl_VertexID % 2) * 2.0 - 1.0, float(gl_VertexID / 2));
    vec3 position = center + side * streak.x * 0.5 * drawnWidth +
                    along * (streak.y - 0.5) * streakLength;

    opacity = 0.55 * fade * sqrt(width / drawnWidth);
    litColor = rainLight(viewPos + center, viewRay);
    gl_Position = projection * vec4(mat3(view) * position, 1.0);
}
