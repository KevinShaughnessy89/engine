// Reads the sun's shadow map.

const int MAX_CASCADES = 8;  // must match CascadeData::maxCascades in ShadowState.hpp

layout(std140, binding = 0) uniform CascadeData {
    mat4 lightSpaceMatrices[MAX_CASCADES];
    vec4 cascadeSplits[MAX_CASCADES / 4];  // each cascade's far edge, in view-space depth
    vec4 cascadeBiases[MAX_CASCADES / 4];  // per cascade, in that cascade's [0,1] depth units
    vec4 cascadeTexelSizes[MAX_CASCADES / 4];  // world width of one shadow texel, per cascade
    vec4 cascadeParams;  // x blend band share, y live cascade count, z normal offset in texels
};

uniform sampler2DArray shadowMapArray;

const float SHADOW_BRIGHTNESS = 0.2;  // share of the sunlight that still reaches a shadow

float cascadeSplit(int cascade) { return cascadeSplits[cascade / 4][cascade % 4]; }

int cascadeAt(float viewDepth) {
    int cascade = 0;
    for (int i = 0; i < MAX_CASCADES - 1; ++i) {
        if (viewDepth > cascadeSplit(i)) cascade = i + 1;
    }
    return cascade;
}

// Where a point lands in one cascade: xy texture coordinate, z cascade, w biased compare depth.
vec4 cascadeCoords(int cascade, vec3 position, vec3 normal, vec3 lightDir) {
    // Lifted off its surface by up to a texel, so PCF taps clear its own depth without a big bias.
    float cosTheta = clamp(dot(normal, lightDir), 0.0, 1.0);
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    float texelWorld = cascadeTexelSizes[cascade / 4][cascade % 4];
    vec3 lifted = position + normal * (cascadeParams.z * texelWorld * sinTheta);

    vec3 coords = (lightSpaceMatrices[cascade] * vec4(lifted, 1.0)).xyz * 0.5 + 0.5;
    float bias = cascadeBiases[cascade / 4][cascade % 4];

    // Clamped so that points beyond the map's depth range count as lit, like its border does.
    return vec4(coords.xy, float(cascade), clamp(coords.z, 0.0, 1.0) - bias);
}

// As cascadeCoords, in whichever cascade covers the point's view depth.
vec4 shadowCoords(vec3 position, vec3 normal, vec3 lightDir, float viewDepth) {
    return cascadeCoords(cascadeAt(viewDepth), position, normal, lightDir);
}

float shadowTap(vec4 coords, vec2 offset) {
    float occluder = textureLod(shadowMapArray, vec3(coords.xy + offset, coords.z), 0.0).r;
    return coords.w > occluder ? SHADOW_BRIGHTNESS : 1.0;
}

// One cascade's 3x3 average around the point, to soften the edge.
float cascadeVisibility(int cascade, vec3 position, vec3 normal, vec3 lightDir) {
    vec4 coords = cascadeCoords(cascade, position, normal, lightDir);
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMapArray, 0).xy);
    float total = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) total += shadowTap(coords, vec2(x, y) * texelSize);
    }
    return total / 9.0;
}

// Sunlight reaching a point, fading into the next cascade near this one's far edge to hide seams.
float sunVisibility(vec3 position, vec3 normal, vec3 lightDir, float viewDepth) {
    int cascade = cascadeAt(viewDepth);
    float visibility = cascadeVisibility(cascade, position, normal, lightDir);

    if (cascadeParams.x <= 0.0 || cascade + 1 >= int(cascadeParams.y)) return visibility;
    float sliceFar = cascadeSplit(cascade);
    float sliceNear = cascade == 0 ? 0.0 : cascadeSplit(cascade - 1);
    float blendStart = sliceFar - cascadeParams.x * (sliceFar - sliceNear);
    float t = clamp((viewDepth - blendStart) / (sliceFar - blendStart), 0.0, 1.0);
    if (t <= 0.0) return visibility;
    return mix(visibility, cascadeVisibility(cascade + 1, position, normal, lightDir), t);
}
