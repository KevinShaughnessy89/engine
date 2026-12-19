#version 420 core

#include "spotLights.glsl"

layout(location = 0) in vec3 corner;
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 center;
layout(location = 3) in float size;
layout(location = 4) in vec3 albedo;
layout(location = 5) in vec2 opacitySoftness;
layout(location = 6) in float rotation;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform samplerCube irradianceMap;

out vec2 TexCoords;
flat out vec3 litColor;
flat out vec2 fade;

const float PI = 3.14159265;

void main() {
    vec4 viewCenter = view * vec4(center, 1.0);
    float c = cos(rotation);
    float s = sin(rotation);
    vec2 turned = mat2(c, s, -s, c) * corner.xy;
    gl_Position = projection * (viewCenter + vec4(turned * size, 0.0, 0.0));
    TexCoords = inTexCoords;

    // Lit once per puff, since overlapping puffs make per-pixel light costly. Mist has no facing,
    // so each light counts at the average a sphere would catch.
    vec3 light = 0.25 * lightColor / PI +
                 textureLod(irradianceMap, vec3(0.0, 1.0, 0.0), 0.0).rgb * ambientStrength;
    for (int i = 0; i < spotLightCount; i++) {
        vec3 lightDir;
        light += 0.25 * spotLightRadiance(spotLights[i], center, lightDir) / PI;
    }
    litColor = albedo * light;

    // Thins out right at the eye, where one puff would fill the screen.
    fade = vec2(opacitySoftness.x * smoothstep(0.3, 1.5, -viewCenter.z), opacitySoftness.y);
}
