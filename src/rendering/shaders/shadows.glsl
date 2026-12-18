// Reads the sun's shadow map.

layout(std140, binding = 0) uniform CascadeData {
    mat4 lightSpaceMatrices[8];  // must match CascadeData in ShadowState.hpp
    vec4 cascadeSplits[2];       // each cascade's far edge, in view-space depth
    vec4 cascadeBiases[2];  // ~2 shadow texels per cascade, in that cascade's [0,1] depth units
};

uniform sampler2DArray shadowMapArray;

const float SHADOW_BRIGHTNESS = 0.2;  // share of the sunlight that still reaches a shadow

// Finds where a point lands in the shadow map: xy is the texture coordinate, z the cascade, and w
// the depth to compare with, bias already taken off.
vec4 shadowCoords(vec3 position, vec3 normal, vec3 lightDir, float viewDepth) {
    int cascade = 0;
    for (int i = 0; i < 7; ++i) {
        if (viewDepth > cascadeSplits[i / 4][i % 4]) cascade = i + 1;
    }
    vec3 coords = (lightSpaceMatrices[cascade] * vec4(position, 1.0)).xyz * 0.5 + 0.5;

    // A shadow texel spans more depth the more the surface tilts away from the light (tan of the
    // angle), so the bias grows with it.
    float cosTheta = clamp(dot(normal, lightDir), 0.05, 1.0);
    float tanTheta = sqrt(1.0 - cosTheta * cosTheta) / cosTheta;
    float bias = cascadeBiases[cascade / 4][cascade % 4] * (1.0 + min(tanTheta, 4.0));

    // Clamped so that points beyond the map's depth range count as lit, like its border does.
    return vec4(coords.xy, float(cascade), clamp(coords.z, 0.0, 1.0) - bias);
}

float shadowTap(vec4 coords, vec2 offset) {
    float occluder = textureLod(shadowMapArray, vec3(coords.xy + offset, coords.z), 0.0).r;
    return coords.w > occluder ? SHADOW_BRIGHTNESS : 1.0;
}

// How much sunlight reaches a point, averaged over 3x3 texels to soften the edge.
float sunVisibility(vec3 position, vec3 normal, vec3 lightDir, float viewDepth) {
    vec4 coords = shadowCoords(position, normal, lightDir, viewDepth);
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMapArray, 0).xy);
    float total = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) total += shadowTap(coords, vec2(x, y) * texelSize);
    }
    return total / 9.0;
}
