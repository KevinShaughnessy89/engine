// Reads the sun's shadow map.

const int MAX_CASCADES = 8;  // must match CascadeData::maxCascades in ShadowState.hpp

layout(std140, binding = 0) uniform CascadeData {
    mat4 lightSpaceMatrices[MAX_CASCADES];
    vec4 cascadeSplits[MAX_CASCADES / 4];  // each cascade's far edge, in view-space depth
    vec4 cascadeBiases[MAX_CASCADES / 4];  // per cascade, in that cascade's [0,1] depth units
    vec4 cascadeTexelSizes[MAX_CASCADES / 4];  // world width of one shadow texel, per cascade
    vec4 cascadeParams;  // x blend band share, y live cascade count, z normal offset in texels
    mat4 previousMatrices[MAX_CASCADES];  // the maps being faded from, as the sun moves on
    vec4 currentLayers[MAX_CASCADES / 4];
    vec4 previousLayers[MAX_CASCADES / 4];
    vec4 currentShares[MAX_CASCADES / 4];  // 0 shows only the previous map, 1 only the current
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

float currentShare(int cascade) { return currentShares[cascade / 4][cascade % 4]; }

// Random from 0 to 1 and fixed to the spot, so that a fade's grain doesn't crawl over the ground.
float shadowNoise(vec3 position) {
    vec3 cell = floor(position * 32.0);
    return fract(52.9829189 * fract(dot(cell, vec3(0.06711056, 0.03141593, 0.00583715))));
}

// Where a point lands in one map: xy texture coordinate, z layer, w biased compare depth.
vec4 cascadeCoords(int cascade, bool previous, vec3 position, vec3 normal, vec3 lightDir) {
    // Lifted off its surface by up to a texel, so PCF taps clear its own depth without a big bias.
    float cosTheta = clamp(dot(normal, lightDir), 0.0, 1.0);
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    float texelWorld = cascadeTexelSizes[cascade / 4][cascade % 4];
    vec3 lifted = position + normal * (cascadeParams.z * texelWorld * sinTheta);

    mat4 toClip = previous ? previousMatrices[cascade] : lightSpaceMatrices[cascade];
    float layer = previous ? previousLayers[cascade / 4][cascade % 4]
                           : currentLayers[cascade / 4][cascade % 4];
    vec3 coords = (toClip * vec4(lifted, 1.0)).xyz * 0.5 + 0.5;
    float bias = cascadeBiases[cascade / 4][cascade % 4];

    // Clamped so that points beyond the map's depth range count as lit, like its border does.
    return vec4(coords.xy, layer, clamp(coords.z, 0.0, 1.0) - bias);
}

// For a single tap: the cascade covering this depth, each spot changing maps at its own moment.
vec4 shadowCoords(vec3 position, vec3 normal, vec3 lightDir, float viewDepth) {
    int cascade = cascadeAt(viewDepth);
    bool previous = shadowNoise(position) >= currentShare(cascade);
    return cascadeCoords(cascade, previous, position, normal, lightDir);
}

float shadowTap(vec4 coords, vec2 offset) {
    float occluder = textureLod(shadowMapArray, vec3(coords.xy + offset, coords.z), 0.0).r;
    return coords.w > occluder ? SHADOW_BRIGHTNESS : 1.0;
}

// One cascade's 3x3 average around the point, its taps shared out between the maps it fades across.
float cascadeVisibility(int cascade, vec3 position, vec3 normal, vec3 lightDir) {
    float share = currentShare(cascade);
    vec4 current = cascadeCoords(cascade, false, position, normal, lightDir);
    vec4 previous = current;
    float noise = 0.0;
    if (share < 1.0) {
        previous = cascadeCoords(cascade, true, position, normal, lightDir);
        noise = shadowNoise(position);
    }
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMapArray, 0).xy);
    float total = 0.0;
    for (int tap = 0; tap < 9; ++tap) {
        vec2 offset = vec2(tap / 3 - 1, tap % 3 - 1) * texelSize;
        // Stepping by 4 scatters the taps that have changed over the 3x3.
        bool changed = (float((tap * 4) % 9) + noise) / 9.0 < share;
        total += shadowTap(changed ? current : previous, offset);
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
