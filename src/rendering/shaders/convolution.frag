#version 460

#include "importanceSampling.glsl"

out vec4 FragColor;
in vec3 worldPosition;

uniform samplerCube environmentMap;

const uint SAMPLE_COUNT = 64u;
// Reading a blurred mip lets few samples cover the whole hemisphere without noise.
const float SAMPLE_MIP = 3.0;

// Diffuse sky light. Sample directions are already cosine-weighted, so a plain average is enough.
void main() {
    mat3 basis = basisAround(normalize(worldPosition));
    vec3 total = vec3(0.0);
    for (uint i = 0u; i < SAMPLE_COUNT; ++i) {
        vec2 u = hammersley(i, SAMPLE_COUNT);
        vec3 direction = basis * directionFrom(sqrt(1.0 - u.y), 2.0 * PI * u.x);
        total += textureLod(environmentMap, direction, SAMPLE_MIP).rgb;
    }
    FragColor = vec4(total / float(SAMPLE_COUNT), 1.0);
}
