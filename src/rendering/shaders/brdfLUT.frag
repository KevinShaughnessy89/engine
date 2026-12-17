#version 460

#include "importanceSampling.glsl"

out vec2 FragColor;
in vec2 TexCoords;

const uint SAMPLE_COUNT = 256u;

// The surface half of the split sum: reflection = F0 * red + green. x is N.V, y is roughness.
void main() {
    float NdotV = max(TexCoords.x, 1e-3);
    float roughness = TexCoords.y;
    vec3 V = vec3(sqrt(1.0 - NdotV * NdotV), 0.0, NdotV);
    float k = roughness * roughness / 2.0;

    vec2 total = vec2(0.0);
    for (uint i = 0u; i < SAMPLE_COUNT; ++i) {
        vec3 H = sampleGGX(hammersley(i, SAMPLE_COUNT), roughness);
        float VdotH = max(dot(V, H), 0.0);
        float NdotL = 2.0 * VdotH * H.z - V.z;
        if (NdotL <= 0.0) continue;

        float G = NdotV / (NdotV * (1.0 - k) + k) * NdotL / (NdotL * (1.0 - k) + k);
        float visible = G * VdotH / (max(H.z, 1e-4) * NdotV);
        float fresnel = pow(1.0 - VdotH, 5.0);
        total += vec2(1.0 - fresnel, fresnel) * visible;
    }
    FragColor = total / float(SAMPLE_COUNT);
}
