#version 420 core

#include "leafThinning.glsl"

layout(location = 0) in vec3 position;
layout(location = 7) in vec3 normal;
layout(location = 8) in vec3 tangent;
layout(location = 9) in vec3 bitangent;
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 instancePosition;
layout(location = 3) in float size;
layout(location = 4) in vec4 color;
layout(location = 5) in vec2 skew;
layout(location = 6) in float rotation;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 crownCenter;  // the box around a tree's leaf cards, in its own space
uniform vec3 crownRadii;

const float LEAF_TILT = 0.45;  // how far each card's normal strays from its neighbours'

// Drawn once for depth and again for color, which must land on exactly the same depths.
invariant gl_Position;

out vec2 TexCoords;
out vec3 Normal;
out vec3 Tangent;
out vec3 Bitangent;
out vec3 FragPos;
flat out vec3 LeafTint;
flat out float CrownLight;  // share of the open sky that reaches this leaf through the crown

mat3 rotationY(float angle) {
    float c = cos(angle);
    float s = sin(angle);

    return mat3(c, 0, s, 0, 1, 0, -s, 0, c);
}

vec3 cardRandom(float card) {
    vec3 p = fract(vec3(card) * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.xxy + p.yzz) * p.zyx);
}

void main() {
    mat3 rot = rotationY(rotation);
    vec3 corner = thinnedLeaf(position, tangent, instancePosition);
    vec3 worldPosition = rot * (corner * size) + instancePosition;

    Tangent = normalize(rot * tangent);
    Bitangent = normalize(rot * bitangent);
    vec3 localNormal = normal;
    LeafTint = vec3(1.0);
    CrownLight = 1.0;
    if (leafCards > 0) {
        float card = float(gl_VertexID / 4);
        localNormal = normalize(normal) + LEAF_TILT * (2.0 * cardRandom(card) - 1.0);

        vec3 random = cardRandom(card + 7919.0);
        float warmth = 2.0 * random.y - 1.0;
        LeafTint = color.rgb * mix(0.8, 1.2, random.x) *
                   vec3(1.0 + 0.12 * warmth, 1.0, 1.0 - 0.12 * warmth);

        // The tangent holds the card's center.
        vec3 inCrown = (tangent - crownCenter) / crownRadii;
        CrownLight = mix(0.35, 1.0, smoothstep(0.3, 0.9, length(inCrown))) *
                     mix(0.55, 1.0, smoothstep(-1.0, 0.5, inCrown.y));
    }
    Normal = normalize(rot * localNormal);

    TexCoords = inTexCoords;
    FragPos = worldPosition;
    gl_Position = projection * view * vec4(worldPosition, 1.0);
}
