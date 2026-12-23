#version 420 core

#include "pbr.glsl"
#include "groundCover.glsl"
#include "groundDetail.glsl"
#include "shadows.glsl"
#include "snowCover.glsl"
#include "terrainSurface.glsl"

layout(location = 0) out vec4 FragColor;

// Order must match the textures loaded in ChunkModel::initialize.
const int GRASS = 0;
const int DIRT = 1;
const int SCREE = 2;
const int ROCK = 3;
const int SNOW = 4;
const int LAYER_COUNT = 5;

// Multiplies each texture's color. The two stone textures are nearly white untinted; the snow
// photo is underexposed.
const vec3 layerTint[LAYER_COUNT] = vec3[](GRASS_TINT, vec3(1.05, 1.0, 0.95),
                                           vec3(0.60, 0.55, 0.50), vec3(0.65, 0.62, 0.58),
                                           vec3(1.9, 1.9, 1.92));
const float layerRoughness[LAYER_COUNT] = float[](0.95, 0.95, 0.85, 0.8, 0.9);
// The rock wall map is much shallower than the others.
const float layerBumpStrength[LAYER_COUNT] = float[](1.0, 1.0, 1.0, 2.5, 1.0);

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
uniform float seaLevel;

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
// TerrainAssetFactory.cpp repeats the rock part to keep trees off it, so change both together.
float[LAYER_COUNT] layerWeights(vec3 geometryNormal, float snow) {
    float noise = coverNoise(teWorldPos.xz);
    float slope = noisySlope(geometryNormal, noise);

    float rock = smoothstep(ROCK_START, ROCK_FULL, slope);
    float scree = smoothstep(SCREE_START, SCREE_FULL, slope) * (1.0 - rock);
    float ground = 1.0 - rock - scree;
    float grass = grassAmount(slope, noise);

    // Along the water, gravel with patches of bare rock takes over from the soil.
    float shore = shoreAmount(teWorldPos.xz, teSmoothPos.y - seaLevel);
    float outcrop = smoothstep(0.55, 0.75, valueNoise(teWorldPos.xz / 18.0));
    float soil = ground * (1.0 - shore) * (1.0 - snow);
    float bare = 1.0 - snow;
    return float[](soil * grass, soil * (1.0 - grass), bare * (scree + ground * shore * (1.0 - outcrop)),
                   bare * (rock + ground * shore * outcrop), snow);
}

// Samples a layer with its tiles enlarged `octave` times over, doubling each time.
vec3 sampleAtOctave(sampler2DArray maps, int layer, vec2 uv, vec2 dx, vec2 dy, float octave) {
    float scale = exp2(-octave);
    // The offset keeps the octaves' tile corners from lining up.
    vec2 scaledUV = uv * scale + octave * vec2(0.37, 0.61);
    return textureGrad(maps, vec3(scaledUV, layer), dx * scale, dy * scale).rgb;
}

// Blends the layers' color and normal map, and sets roughness to match.
vec3 getAlbedoColor(vec2 worldUV, vec3 geometryNormal, float snow, out vec3 mapNormal,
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
    // Flat at both ends, where one octave alone will do; that covers all the ground up close.
    float octaveBlend = smoothstep(0.1, 0.9, octave - octaveFloor);

    float weights[LAYER_COUNT] = layerWeights(geometryNormal, snow);
    vec3 albedo = vec3(0.0);
    mapNormal = vec3(0.0);
    roughness = 0.0;
    float weightTotal = 0.0;
    for (int layer = 0; layer < LAYER_COUNT; ++layer) {
        // Subtracted rather than cut off, so a layer too faint to see leaves no edge where it ends.
        float weight = weights[layer] - 0.04;
        if (weight <= 0.0) continue;  // most points need only one or two layers
        weightTotal += weight;

        vec3 color = vec3(0.0);
        vec3 normal = vec3(0.0);
        for (int i = 0; i < 2; ++i) {
            float share = i == 0 ? 1.0 - octaveBlend : octaveBlend;
            if (share <= 0.0) continue;
            float sampledOctave = octaveFloor + float(i);
            color += share * sampleAtOctave(textureDiffuseArray, layer, uv, dx, dy, sampledOctave);
            // Enlarged along with the color, or distant mips average the bumps away to flat.
            normal += share * sampleAtOctave(textureNormalArray, layer, uv, dx, dy, sampledOctave);
        }
        albedo += weight * layerTint[layer] * color;
        normal = normal * 2.0 - 1.0;
        // The smallest mip is the map's average, which should be straight up but leans in ours.
        normal.xy -= textureLod(textureNormalArray, vec3(0.5, 0.5, layer), 16.0).xy * 2.0 - 1.0;
        // Averaging two octaves cancels some of the bumps, so scale them back up.
        normal.xy *= layerBumpStrength[layer] / length(vec2(octaveBlend, 1.0 - octaveBlend));
        mapNormal += weight * normalize(normal);
        roughness += weight * layerRoughness[layer];
    }
    mapNormal = normalize(mapNormal);
    roughness /= weightTotal;

    return albedo / weightTotal * broadBrightness(teWorldPos.xz);
}

// Stands in for the texture that grass blades give nearby; returns a brightness multiplier.
float distantMottle(vec2 worldXZ, float footprint) {
    const float cellSizes[3] = float[](2.5, 8.0, 27.0);
    const float strengths[3] = float[](0.3, 0.25, 0.2);
    float mottle = 1.0;
    for (int i = 0; i < 3; ++i) {
        // Drop patches too small for the pixel, which would shimmer.
        float visible = 1.0 - smoothstep(0.35, 0.8, footprint / cellSizes[i]);
        vec2 p = worldXZ / cellSizes[i] + float(i) * vec2(17.3, 41.7);
        mottle += strengths[i] * visible * (valueNoise(p) - 0.5);
    }
    return mottle;
}

// Debug: bypasses all lighting/texture blending and outputs raw slope as grayscale (0 = flat,
// 1 = vertical) so the underlying slope signal can be inspected directly, decoupled from whatever
// the blend logic does with it. Flip to false and relaunch to go back to normal shading.
const bool DEBUG_SHOW_SLOPE = false;
// Debug: bypasses lighting/shadow/ambient entirely and outputs raw getAlbedoColor() output --
// isolates whether the near/far distance blend is going black at distance, independent of
// lighting, shadow cascades, or SSAO. Flip to false and relaunch to go back to normal shading.
const bool DEBUG_SHOW_ALBEDO = false;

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

    float snowLying = snowOnGround(teSmoothPos.xz, geometryNormal.y, teSmoothPos.y - seaLevel,
                                   distance(viewPos, teSmoothPos));
    vec2 trail = snowLying > 0.0 ? snowTrailAt(teSmoothPos.xz) : vec2(0.0);
    // Prints in thin snow show the ground through.
    float trodden = min(trail.x / max(snowDepth * snowLying, 0.001), 1.0);
    float snow = snowLying * mix(1.0, smoothstep(0.0, 0.015, PACKED_SHARE * snowDepth), trodden);
    snow *= 1.0 - snowMelted(trail);

    vec3 mapNormal;
    float roughness;
    vec3 baseColor = getAlbedoColor(tilingUV, geometryNormal, snow, mapNormal, roughness);

    if (DEBUG_SHOW_ALBEDO) {
        FragColor = vec4(baseColor, 1.0);
        return;
    }

    // Geometric mean of the pixel's two sides, since its long side alone blurs flat ground early.
    vec2 xzdx = dFdx(teWorldPos.xz);
    vec2 xzdy = dFdy(teWorldPos.xz);
    float footprint = sqrt(length(xzdx) * length(xzdy));
    float mottleAmount = smoothstep(40.0, 130.0, distance(viewPos, teWorldPos)) * (1.0 - snow);
    if (mottleAmount > 0.0) {
        baseColor *= mix(1.0, distantMottle(teWorldPos.xz, footprint), mottleAmount);
    }

    // Stones are darker where the water wets them.
    baseColor *= mix(0.55, 1.0, smoothstep(0.05, 0.6, teSmoothPos.y - seaLevel));

    vec3 blendedNormal = normalize(TBN * mapNormal);

    // The mesh only holds the larger bumps; lighting them per pixel shows the rest.
    float hollowShade = 1.0;
    float bump = 0.0;  // how far the ground rises here, as a share of the tallest bumps
    float bumpAmount = 1.0 - smoothstep(100.0, 300.0, teViewSpaceDepth);
    if (bumpAmount > 0.0) {
        vec2 xz = teWorldPos.xz;
        float spacing = max(0.03, 0.002 * teViewSpaceDepth);
        float height = detailHeight(xz, spacing);
        vec3 gradient = vec3(detailHeight(xz + vec2(spacing, 0.0), spacing) - height, 0.0,
                             detailHeight(xz + vec2(0.0, spacing), spacing) - height) / spacing;
        gradient *= mix(1.0, 0.4, snow);
        if (snowLying > 0.0) {
            // Tracks are finer than the mesh, so most of their shape comes from here.
            vec2 snowXZ = teSmoothPos.xz;
            float reach = max(0.05, spacing);
            float level = snowHeight(trail, snowLying);
            vec2 trailX = snowTrailAt(snowXZ + vec2(reach, 0.0));
            vec2 trailZ = snowTrailAt(snowXZ + vec2(0.0, reach));
            gradient.x += (snowHeight(trailX, snowLying) - level) / reach;
            gradient.z += (snowHeight(trailZ, snowLying) - level) / reach;
        }
        gradient -= geometryNormal * dot(gradient, geometryNormal);
        blendedNormal = normalize(blendedNormal - bumpAmount * gradient);
        bump = bumpAmount * height / DETAIL_HEIGHT;
        // Hollows see less of the sky than the tops of bumps do.
        hollowShade = mix(1.0, mix(0.6, 1.0, smoothstep(-0.16, 0.07, height / DETAIL_HEIGHT)), bumpAmount);
    }

    hollowShade *= 1.0 - 0.45 * min(min(trail.x, snowDepth * snowLying) / 0.4, 1.0);  // little sky reaches into a trough

    // Water gathers in the hollows of level ground, and spreads as the ground soaks.
    float puddle = 0.0;
    float levelGround = smoothstep(0.985, 0.997, geometryNormal.y);
    if (wetness > 0.0 && levelGround > 0.0 && teViewSpaceDepth < 250.0) {
        float hollow = 0.6 * valueNoise(teWorldPos.xz / 7.0) +
                       0.4 * valueNoise(teWorldPos.xz / 2.3) - 1.2 * bump;
        float edge = mix(1.2, 0.6, wetness);
        puddle = (1.0 - snow) * levelGround * smoothstep(edge, edge + 0.08, hollow) *
                 (1.0 - smoothstep(120.0, 250.0, teViewSpaceDepth));
    }
    if (puddle > 0.0) {
        vec2 ripple = vec2(0.0);
        if (rainAmount > 0.0 && teViewSpaceDepth < 30.0) {
            ripple = rainRipples(teWorldPos.xz) * (1.0 - smoothstep(10.0, 30.0, teViewSpaceDepth));
        }
        blendedNormal = normalize(mix(blendedNormal, vec3(-ripple.x, 1.0, -ripple.y), puddle));
    }

    vec3 viewDir = normalize(viewPos - teWorldPos);
    float ssao = texture(ssaoBlurTexture, screenUV).r;
    // Ground facing away from the sun gets none of its light, shadowed or not.
    float shadow = dot(blendedNormal, lightDir) > 0.0
                       ? sunVisibility(teSmoothPos, geometryNormal, lightDir, teViewSpaceDepth)
                       : 0.0;

    Surface surface = makeSurface(blendedNormal, baseColor, roughness, 0.0);
    // Less sheen, more so far off, where it washed out the texture.
    surface.specularScale = mix(0.6, 0.15, smoothstep(60.0, 350.0, distance(viewPos, teWorldPos)));
    wetSurface(surface, 1.0 - snow);
    surface.albedo *= mix(1.0, 0.6, puddle);
    surface.roughness = mix(surface.roughness, 0.08, puddle);
    surface.specularScale = mix(surface.specularScale, 1.0, puddle);
    vec3 result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                  skyLight(surface, viewDir) * ambientStrength * ssao *
                      skyAccess(baked.z) * hollowShade +
                  spotLightsTotal(surface, teWorldPos, viewDir, teSmoothPos, geometryNormal);

    // A mirror shows the sky at full brightness, where ambientStrength dims the light it casts.
    if (puddle > 0.0) {
        vec3 reflected = reflect(-viewDir, blendedNormal);
        reflected = normalize(vec3(reflected.x, max(reflected.y, 0.02), reflected.z));
        float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(blendedNormal, viewDir), 0.0), 5.0);
        vec3 mirrored = textureLod(prefilterMap, reflected, 0.0).rgb * skyAccess(baked.z);
        result = mix(result, mirrored, fresnel * puddle);
    }

    FragColor = vec4(result, 1.0);
}