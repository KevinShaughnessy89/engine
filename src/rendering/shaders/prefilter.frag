#version 460

#include "importanceSampling.glsl"

out vec4 FragColor;
in vec3 worldPosition;

uniform samplerCube environmentMap;
uniform float roughness;

const uint SAMPLE_COUNT = 64u;

// The sky as a surface of this roughness reflects it, assuming it's viewed head-on.
void main() {
    vec3 N = normalize(worldPosition);
    if (roughness == 0.0) {
        FragColor = vec4(textureLod(environmentMap, N, 0.0).rgb, 1.0);
        return;
    }

    mat3 basis = basisAround(N);
    float faceSize = float(textureSize(environmentMap, 0).x);
    float texelAngle = 4.0 * PI / (6.0 * faceSize * faceSize);
    float a2 = roughness * roughness * roughness * roughness;

    vec3 total = vec3(0.0);
    float totalWeight = 0.0;
    for (uint i = 0u; i < SAMPLE_COUNT; ++i) {
        vec3 H = sampleGGX(hammersley(i, SAMPLE_COUNT), roughness);
        float NdotL = 2.0 * H.z * H.z - 1.0;
        if (NdotL <= 0.0) continue;
        vec3 L = basis * vec3(2.0 * H.z * H.xy, NdotL);

        // Sparse samples read a blurrier mip, sized to the area each one stands for.
        float denom = H.z * H.z * (a2 - 1.0) + 1.0;
        float probability = a2 / (PI * denom * denom) / 4.0;
        float sampleAngle = 1.0 / (float(SAMPLE_COUNT) * probability);
        float mip = max(0.5 * log2(sampleAngle / texelAngle) + 1.0, 0.0);

        total += textureLod(environmentMap, L, mip).rgb * NdotL;
        totalWeight += NdotL;
    }
    FragColor = vec4(total / totalWeight, 1.0);
}
