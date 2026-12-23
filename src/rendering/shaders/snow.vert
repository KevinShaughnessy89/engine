#version 420 core

// Builds each snowflake from its number: a small soft disc that drifts and sways as it falls.
#include "fallingBox.glsl"
#include "lodge.glsl"
#include "spotLights.glsl"
#include "weather.glsl"

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform float screenHeight;
uniform samplerCube skyMap;
uniform vec3 lightColor;

out vec2 disc;  // -1 to 1 across the flake
flat out vec3 litColor;
flat out float opacity;

void main() {
    disc = vec2(0.0);
    litColor = vec3(0.0);
    opacity = 0.0;
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);

    bool isFar = gl_InstanceID % 2 == 1;
    float speed;
    vec3 center = fallingCenter(gl_InstanceID, isFar, speed);
    vec3 random = random3(uint(gl_InstanceID) + 500000u);
    vec2 phase = random.xy * 6.2831853 + weatherTime * mix(vec2(0.8), vec2(1.8), random.yz);
    center += 0.3 * vec3(sin(phase.x), 0.3 * sin(phase.x * 2.0), cos(phase.y));

    float fade = fallingFade(center, isFar);
    vec3 viewCenter = mat3(view) * center;
    if (fade <= 0.0 || viewCenter.z > 0.0 || underLodge((viewPos + center).xz)) return;

    // Never smaller than a pixel, fading instead, so distant flakes don't flicker.
    float size = mix(0.6, 1.4, random.z) * (isFar ? 0.035 : 0.015);
    float pixelSize = 2.0 * length(center) / (projection[1][1] * screenHeight);
    float drawnSize = max(size, 1.5 * pixelSize);

    disc = vec2(gl_VertexID % 2, gl_VertexID / 2) * 2.0 - 1.0;
    opacity = 0.9 * fade * size / drawnSize;

    // A flake scatters light every way, so only how much arrives matters.
    litColor = 0.8 * textureLod(skyMap, vec3(0.0, 1.0, 0.0), 5.0).rgb + 0.15 * lightColor;
    for (int i = 0; i < spotLightCount; i++) {
        vec3 toLight;
        litColor += 0.2 * spotLightRadiance(spotLights[i], viewPos + center, toLight);
    }
    gl_Position = projection * vec4(viewCenter + vec3(disc * 0.5 * drawnSize, 0.0), 1.0);
}
