#version 420 core

#include "groundCover.glsl"
#include "shadows.glsl"

// Draws grass with no vertex buffer: gl_InstanceID picks the blade, gl_VertexID the point on it.

out vec3 color;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform float screenHeight;
uniform float time;

// Set by GrassRenderer, which uses the same values to pick how many blades to draw.
uniform ivec2 tile;
uniform float tileSize;
uniform int bladesPerTile;
uniform int bladeSegments;
uniform float fullDensityDistance;
uniform float densityFalloff;
uniform bool isFarField;
uniform vec2 handover;  // the distances over which the far field replaces the near one
uniform float maxDistance;

uniform sampler2D heightBuffer;
uniform sampler2D normalMapBuffer;
uniform float worldTexelSize;
uniform float normalMapBufferSize;
uniform sampler2D textureDisplacement;
uniform sampler2DArray textureDiffuseArray;
uniform float chunkWorldSize;

uniform samplerCube irradianceMap;
uniform vec3 sunPosition;
uniform vec3 lightColor;
uniform float ambientStrength;

const float MIN_HEIGHT = 0.3;
const float MAX_HEIGHT = 0.75;
const float BLADE_WIDTH = 0.03;
const float ROOT_DEPTH = 0.06;  // hides gaps where the tessellated bumps dip below the root
const vec2 WIND_DIRECTION = normalize(vec2(1.0, 0.4));
const float WIND_SPEED = 4.0;
const float WIND_STRENGTH = 0.7;

// Must match terrain.frag and terrain.tese.
const int GRASS_LAYER = 0;
const float DIFFUSE_TILE_SCALE = 128.0;
const float DISPLACEMENT_TILE_SCALE = 4.0;
const float DISPLACEMENT_SCALE = 0.40;
const float DISPLACEMENT_MID_LEVEL = 0.372;

uint scramble(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float random(inout uint seed) {
    seed = scramble(seed);
    return float(seed >> 8u) / 16777216.0;
}

float cornerHeight(vec2 gridCorner) {
    return textureLod(heightBuffer, (gridCorner + 0.5) / normalMapBufferSize, 0.0).r;
}

// Same triangle split as HeightMapGenerator::bilerpHeightAt, so roots sit on the drawn mesh.
float groundHeight(vec2 worldXZ) {
    vec2 grid = worldXZ / worldTexelSize;
    vec2 cell = floor(grid);
    vec2 f = grid - cell;
    float topRight = cornerHeight(cell + vec2(1.0, 0.0));
    float bottomLeft = cornerHeight(cell + vec2(0.0, 1.0));
    if (f.x + f.y <= 1.0) {
        float topLeft = cornerHeight(cell);
        return topLeft + f.x * (topRight - topLeft) + f.y * (bottomLeft - topLeft);
    }
    float bottomRight = cornerHeight(cell + 1.0);
    return bottomRight + (1.0 - f.x) * (bottomLeft - bottomRight) +
           (1.0 - f.y) * (topRight - bottomRight);
}

vec3 groundNormal(vec2 worldXZ, out float skyVisibility) {
    vec2 uv = (worldXZ / worldTexelSize + 0.5) / normalMapBufferSize;
    vec3 surface = textureLod(normalMapBuffer, uv, 0.0).rgb;
    vec2 xz = surface.xy;
    skyVisibility = surface.z;
    return vec3(xz.x, sqrt(max(0.0, 1.0 - dot(xz, xz))), xz.y);
}

// The ground's own color around the root, blurred to about a metre.
vec3 groundColor(vec2 worldXZ) {
    float mipLevel = log2(float(textureSize(textureDiffuseArray, 0).x)) - 2.0;
    vec3 uv = vec3(worldXZ / chunkWorldSize * DIFFUSE_TILE_SCALE, GRASS_LAYER);
    return textureLod(textureDiffuseArray, uv, mipLevel).rgb * GRASS_TINT *
           broadBrightness(worldXZ);
}

void skipBlade() {
    color = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

void main() {
    uint seed = scramble(uint(tile.x) ^ scramble(uint(tile.y)));
    vec2 tileOffset = vec2(random(seed), random(seed));
    seed = scramble(seed ^ uint(gl_InstanceID));

    // The R2 sequence: any first N blades are evenly spread, so a tile is thinned by drawing fewer.
    vec2 inTile = fract(tileOffset + float(gl_InstanceID) * vec2(0.7548777, 0.5698403));
    float spacing = tileSize / sqrt(float(bladesPerTile));
    vec2 jitter = (vec2(random(seed), random(seed)) - 0.5) * spacing;
    vec2 rootXZ = (vec2(tile) + inTile) * tileSize + jitter;

    float skyVisibility;
    vec3 normal = groundNormal(rootXZ, skyVisibility);
    float noise = coverNoise(rootXZ);
    float cover = grassAmount(noisySlope(normal, noise), noise);
    if (random(seed) >= cover) {
        skipBlade();
        return;
    }

    float bump = textureLod(textureDisplacement,
                            rootXZ / chunkWorldSize * DISPLACEMENT_TILE_SCALE, 0.0).r;
    vec3 root = vec3(rootXZ.x, groundHeight(rootXZ), rootXZ.y) +
                normal * (bump - DISPLACEMENT_MID_LEVEL) * DISPLACEMENT_SCALE;

    // Blades past the density for this distance shrink away instead of popping.
    float viewDistance = distance(viewPos, root);
    float density = min(1.0, pow(fullDensityDistance / viewDistance, densityFalloff));
    float rank = (float(gl_InstanceID) + 0.5) / float(bladesPerTile);
    float growth = (1.0 - smoothstep(0.8 * density, density, rank)) *
                   (1.0 - smoothstep(0.7 * maxDistance, maxDistance, viewDistance));

    // Blades swap fields one by one, each at its own distance, so the handover never shows.
    float progress = clamp((viewDistance - handover.x) / (handover.y - handover.x), 0.0, 1.0);
    float swapStart = 0.8 * random(seed);
    float inFarField = smoothstep(swapStart, swapStart + 0.2, progress);
    growth *= isFarField ? inFarField : 1.0 - inFarField;
    if (growth <= 0.0) {
        skipBlade();
        return;
    }

    float clump = valueNoise(rootXZ / 1.7);
    float height = mix(MIN_HEIGHT, MAX_HEIGHT, 0.6 * clump + 0.4 * random(seed)) *
                   mix(0.5, 1.0, cover) * growth;

    float angle = random(seed) * 6.2831853;
    vec2 facing = vec2(cos(angle), sin(angle));
    vec3 side = vec3(-facing.y, 0.0, facing.x);

    // Gusts are noise sliding downwind, so they cross the field as visible waves.
    float gust = valueNoise((rootXZ - WIND_DIRECTION * WIND_SPEED * time) / 9.0);
    float flutter = 0.08 * sin(time * 5.0 + random(seed) * 6.2831853);
    vec2 lean = facing * mix(0.2, 0.9, random(seed)) +
                WIND_DIRECTION * (WIND_STRENGTH * gust * gust + flutter);

    // A quadratic Bezier curve from root to tip; the control point keeps the base upright.
    vec3 tipOffset = normalize(vec3(lean.x, 1.0, lean.y)) * height;
    vec3 control = vec3(0.0, 0.6 * height, 0.0);
    float t = float(gl_VertexID / 2) / float(bladeSegments);
    vec3 curve = 2.0 * t * (1.0 - t) * control + t * t * tipOffset;
    vec3 tangent = normalize(2.0 * (1.0 - t) * control + 2.0 * t * (tipOffset - control));

    // Fewer blades get wider to cover the same ground, and never thinner than a pixel.
    float pixelSize = 2.0 * viewDistance / (projection[1][1] * screenHeight);
    float width = max(BLADE_WIDTH / sqrt(density), pixelSize) * (1.0 - t * t);
    float across = float(gl_VertexID % 2) - 0.5;
    if (gl_VertexID == 2 * bladeSegments) across = 0.0;

    vec3 position = root - vec3(0.0, ROOT_DEPTH, 0.0) * (1.0 - t) + curve + side * across * width;

    vec3 viewDir = normalize(viewPos - position);
    vec3 lightDir = normalize(sunPosition);
    vec3 bladeNormal = cross(side, tangent);
    bladeNormal *= sign(dot(bladeNormal, viewDir) + 1e-5);

    // Far grass is shaded as plain ground, so the edge of the field blends into the terrain.
    float detail = 1.0 - smoothstep(0.3 * maxDistance, 0.9 * maxDistance, viewDistance);
    vec3 shadingNormal = normalize(normal + 0.5 * detail * bladeNormal);

    vec3 tipTint = mix(vec3(0.95, 1.35, 0.9), vec3(1.5, 1.45, 0.8), random(seed));
    vec3 albedo = groundColor(rootXZ) * mix(vec3(1.0), mix(vec3(0.32, 0.45, 0.35), tipTint, t), detail);

    // Thin blades glow when the sun is behind them.
    float backlight = 0.5 * detail * t * pow(max(dot(viewDir, -lightDir), 0.0), 4.0);
    float direct = (max(dot(shadingNormal, lightDir), 0.0) + backlight) / 3.14159265;
    vec3 ambient = textureLod(irradianceMap, shadingNormal, 0.0).rgb * ambientStrength *
                   skyAccess(skyVisibility);
    // One tap per blade is enough: neighbouring blades soften the edge between them.
    float rootDepth = -(view * vec4(root, 1.0)).z;
    float shadow = shadowTap(shadowCoords(root, normal, lightDir, rootDepth), vec2(0.0));
    color = albedo * (lightColor * direct * shadow + ambient);

    gl_Position = projection * view * vec4(position, 1.0);
}
