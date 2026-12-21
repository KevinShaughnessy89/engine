#version 420 core

#include "leafThinning.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 instancePosition;
layout(location = 3) in float size;
layout(location = 6) in float rotation;
layout(location = 8) in vec3 cardCenter;  // only on leaves that thin out

uniform mat4 lightSpaceMatrix;

out vec2 TexCoords;

mat3 rotationY(float angle) {
    float c = cos(angle);
    float s = sin(angle);

    return mat3(c, 0, s, 0, 1, 0, -s, 0, c);
}

void main() {
    mat3 rot = rotationY(rotation);
    vec3 corner = thinnedLeaf(position, cardCenter, instancePosition);
    vec3 worldPosition = rot * (corner * size) + instancePosition;

    TexCoords = inTexCoords;
    gl_Position = lightSpaceMatrix * vec4(worldPosition, 1.0);
}
