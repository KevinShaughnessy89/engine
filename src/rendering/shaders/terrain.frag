#version 420 core

#include "pbr.glsl"
#include "groundCover.glsl"
#include "groundDetail.glsl"
#include "shadows.glsl"
#include "terrainSurface.glsl"

layout(location = 0) out vec4 FragColor;

// Order must match the textures loaded in ChunkModel::initialize.
const int GRASS = 0;
const int DIRT = 1;
const int SCREE = 2;
const int ROCK = 3;
const int LAYER_COUNT = 4;

// Multiplies each texture's color. The two stone textures are nearly white untinted.
const vec3 layerTint[LAYER_COUNT] = vec3[](GRASS_TINT, vec3(1.05, 1.0, 0.95),
                                           vec3(0.60, 0.55, 0.50), vec3(0.65, 0.62, 0.58));
const float layerRoughness[LAYER_COUNT] = float[](0.95, 0.95, 0.85, 0.8);

const float SCREE_START = 1.0 - cos(radians(35.0));
const float SCREE_FULL = 1.0 - cos(radians(41.0));
const float ROCK_START = 1.0 - cos(radians(39.0));
const float ROCK_FULL = 1.0 - cos(radians(46.0));

const float FULL_DETAIL_DISTANCE = 20.0;  // textures keep their base size up to here
const float MAX_OCTAVE = 8.0;

in vec3 teWorldPos;
in vec3 teSmoothPos;
in float teViewSpaceDepth;

uniform sampler2DArray textureNormalArray;
uniform sampler2DArray textureDiffuseArray;

uniform sampler2D ssaoBlurTexture;
uniform float globalMinHeight;
uniform float globalMaxHeight;
uniform vec3 sunPosition;
uniform float screenWidth;
uniform float screenHeight;
uniform vec3 lightColor;
uniform float ambientStrength;

vec3 lightDir = normalize(sunPosition);

float tileScale = 128.0;
// Continuous (non-atlas) world-space tiling coordinate for the repeating detail textures --
// deliberately NOT chunk-relative like teAtlasUV, so the tiling pattern doesn't reset/seam at
// chunk borders. Matches the uniform terrain.tese and compute.comp use for chunk sizing.
uniform float chunkWorldSize;  // TerrainConfig::gridSize, set from C++ each frame

// ALBEDO

// Rotates the fractional (per-tile) part of uv by a random angle chosen per integer tile ID,
// so adjacent repeats of the tiling texture no longer line up identically.
vec3 sampleRotatedTile(sampler2D tex, vec2 uv) {
    vec2 tileId = floor(uv);
    float angle = hash21(tileId) * 6.2831853;
    float s = sin(angle);
    float c = cos(angle);
    vec2 centered = fract(uv) - 0.5;
    vec2 rotated = vec2(centered.x * c - centered.y * s, centered.x * s + centered.y * c) + 0.5;
    return texture(tex, rotated).rgb;
}

// How much of each layer covers this point; the weights sum to 1.
float[LAYER_COUNT] layerWeights(vec3 geometryNormal) {
    float noise = coverNoise(teWorldPos.xz);
    float slope = noisySlope(geometryNormal, noise);

    float rock = smoothstep(ROCK_START, ROCK_FULL, slope);
    float scree = smoothstep(SCREE_START, SCREE_FULL, slope) * (1.0 - rock);
    float ground = 1.0 - rock - scree;
    float grass = grassAmount(slope, noise);

    return float[](ground * grass, ground * (1.0 - grass), scree, rock);
}

// Samples a layer with its tiles enlarged `octave` times over, doubling each time.
vec3 sampleAtOctave(sampler2DArray maps, int layer, vec2 uv, vec2 dx, vec2 dy, float octave) {
    float scale = exp2(-octave);
    // The offset keeps the octaves' tile corners from lining up.
    vec2 scaledUV = uv * scale + octave * vec2(0.37, 0.61);
    return textureGrad(maps, vec3(scaledUV, layer), dx * scale, dy * scale).rgb;
}

// Blends the layers' color and normal map, and sets roughness to match.
vec3 getAlbedoColor(vec2 worldUV, vec3 geometryNormal, out vec3 mapNormal,
                    out float roughness) {
    vec2 uv = worldUV * tileScale;
    // Explicit gradients, since automatic ones are undefined inside the branch below.
    vec2 dx = dFdx(uv);
    vec2 dy = dFdy(uv);

    // Tiles double in size each time the distance does, so a tile always covers about the same
    // amount of screen and far hillsides never show a grid of small repeats.
    float octave =
        clamp(log2(distance(viewPos, teWorldPos) / FULL_DETAIL_DISTANCE), 0.0, MAX_OCTAVE);
    float octaveFloor = floor(octave);
    float octaveBlend = smoothstep(0.0, 1.0, octave - octaveFloor);

    float weights[LAYER_COUNT] = layerWeights(geometryNormal);
    vec3 albedo = vec3(0.0);
    mapNormal = vec3(0.0);
    roughness = 0.0;
    for (int layer = 0; layer < LAYER_COUNT; ++layer) {
        float weight = weights[layer];
        if (weight < 0.01) continue;  // most points need only one or two layers

        vec3 fine = sampleAtOctave(textureDiffuseArray, layer, uv, dx, dy, octaveFloor);
        vec3 coarse = sampleAtOctave(textureDiffuseArray, layer, uv, dx, dy, octaveFloor + 1.0);
        albedo += weight * layerTint[layer] * mix(fine, coarse, octaveBlend);
        // Enlarged along with the color, or distant mips average the bumps away to flat.
        vec3 fineNormal = sampleAtOctave(textureNormalArray, layer, uv, dx, dy, octaveFloor);
        vec3 coarseNormal =
            sampleAtOctave(textureNormalArray, layer, uv, dx, dy, octaveFloor + 1.0);
        mapNormal += weight * (mix(fineNormal, coarseNormal, octaveBlend) * 2.0 - 1.0);
        roughness += weight * layerRoughness[layer];
    }
    mapNormal = normalize(mapNormal);

    return albedo * broadBrightness(teWorldPos.xz);
}

// Debug: bypasses all lighting/texture blending and outputs raw slope as grayscale (0 = flat,
// 1 = vertical) so the underlying slope signal can be inspected directly, decoupled from whatever
// the blend logic does with it. Flip to false and relaunch to go back to normal shading.
const bool DEBUG_SHOW_SLOPE = false;
// Debug: bypasses lighting/shadow/ambient entirely and outputs raw getAlbedoColor() output --
// isolates whether the near/far distance blend is going black at distance, independent of
// lighting, shadow cascades, or SSAO. Flip to false and relaunch to go back to normal shading.
const bool DEBUG_SHOW_ALBEDO = false;

// Steps toward the sun across the bumps, looking for one tall enough to block it.
float bumpShadow(vec2 worldXZ, vec3 normal, float spacing) {
    float flatLength = length(lightDir.xz);
    if (flatLength < 1e-3) return 1.0;
    vec2 direction = lightDir.xz / flatLength;
    // How fast the ray to the sun climbs away from the terrain's own slope.
    float climb = lightDir.y / flatLength + dot(normal.xz, direction) / normal.y;
    if (climb <= 0.0) return 1.0;

    const int STEPS = 8;
    float reach = min(0.4 * DETAIL_HEIGHT / climb, 2.5);
    float start = detailHeight(worldXZ, spacing);
    float excess = 0.0;
    for (int i = 1; i <= STEPS; i++) {
        float along = reach * float(i) / float(STEPS);
        float rise = detailHeight(worldXZ + direction * along, spacing) - start;
        excess = max(excess, rise / along - climb);
    }
    return 1.0 - smoothstep(0.0, 0.25, excess);
}

void main() {
    vec2 tilingUV = teWorldPos.xz / chunkWorldSize;
    vec2 screenUV = vec2(gl_FragCoord.xy / vec2(screenWidth, screenHeight));

    // Read per pixel: distant triangles are far larger than the baked normal's texels.
    vec3 baked = bakedSurface(teSmoothPos.xz);
    vec3 geometryNormal = normalFromBaked(baked);

    if (DEBUG_SHOW_SLOPE) {
        float debugSlope = 1.0 - dot(geometryNormal, vec3(0.0, 1.0, 0.0));
        FragColor = vec4(vec3(debugSlope), 1.0);
        return;
    }

    vec3 T = normalize(vec3(1.0, -geometryNormal.x / geometryNormal.y, 0.0));
    T = normalize(T - geometryNormal * dot(T, geometryNormal));
    vec3 B = cross(T, geometryNormal);  // toward +Z, where the flipped image's green points

    mat3 TBN = mat3(T, B, geometryNormal);

    vec3 mapNormal;
    float roughness;
    vec3 baseColor = getAlbedoColor(tilingUV, geometryNormal, mapNormal, roughness);

    if (DEBUG_SHOW_ALBEDO) {
        FragColor = vec4(baseColor, 1.0);
        return;
    }

    mapNormal = TBN * mapNormal;
    vec3 blendedNormal = normalize(mix(mapNormal, geometryNormal, 0.2));

    // The mesh only holds the larger bumps; lighting them per pixel shows the rest.
    float bumpShade = 1.0;
    float hollowShade = 1.0;
    float bumpAmount = 1.0 - smoothstep(100.0, 300.0, teViewSpaceDepth);
    if (bumpAmount > 0.0) {
        vec2 xz = teWorldPos.xz;
        float spacing = max(0.03, 0.002 * teViewSpaceDepth);
        float height = detailHeight(xz, spacing);
        vec3 gradient = vec3(detailHeight(xz + vec2(spacing, 0.0), spacing) - height, 0.0,
                             detailHeight(xz + vec2(0.0, spacing), spacing) - height) / spacing;
        gradient -= geometryNormal * dot(gradient, geometryNormal);
        blendedNormal = normalize(blendedNormal - bumpAmount * gradient);
        bumpShade = mix(1.0, bumpShadow(xz, geometryNormal, spacing), bumpAmount);
        // Hollows see less of the sky than the tops of bumps do.
        hollowShade = mix(1.0, mix(0.6, 1.0, smoothstep(-0.16, 0.07, height / DETAIL_HEIGHT)), bumpAmount);
    }

    vec3 viewDir = normalize(viewPos - teWorldPos);
    float ssao = texture(ssaoBlurTexture, screenUV).r;
    float shadow = sunVisibility(teSmoothPos, geometryNormal, lightDir, teViewSpaceDepth) * bumpShade;

    Surface surface = makeSurface(blendedNormal, baseColor, roughness, 0.0);
    vec3 result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                  skyLight(surface, viewDir) * ambientStrength * ssao *
                      skyAccess(baked.z) * hollowShade;

    FragColor = vec4(result, 1.0);
}