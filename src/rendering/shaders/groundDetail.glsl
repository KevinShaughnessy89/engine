// Bumps too small for the terrain mesh. Shared so the ground, the occlusion pass and the grass roots
// all agree on them, and so does the lighting.

#include "lodge.glsl"

uniform sampler2D textureDisplacement;
uniform vec3 viewPos;

// Must divide the chunk size evenly. Collision ignores the bumps, so they can't get much taller.
const float DETAIL_TILE_SIZE = 4.0;
const float DETAIL_HEIGHT = 0.5;
const float DETAIL_MID_LEVEL = 0.372;  // the texture's average, so bumps don't shift the ground

const float DETAIL_VERTEX_SPACING = 0.12;
const float DETAIL_FULL_DISTANCE = 14.0;  // the spacing widens beyond this
const float DETAIL_FADE_START = 60.0;
const float DETAIL_FADE_END = 120.0;  // flat well before chunks change LOD, so borders never crack

float detailVertexSpacing(float viewDistance) {
    return DETAIL_VERTEX_SPACING * max(1.0, viewDistance / DETAIL_FULL_DISTANCE);
}

// Height in world units, blurred to the given sample spacing so nothing finer than it aliases.
float detailHeight(vec2 worldXZ, float spacing) {
    if (underLodge(worldXZ)) return 0.0;
    float texelSize = DETAIL_TILE_SIZE / float(textureSize(textureDisplacement, 0).x);
    float height = textureLod(textureDisplacement, worldXZ / DETAIL_TILE_SIZE,
                              log2(max(spacing / texelSize, 1.0))).r;
    return (height - DETAIL_MID_LEVEL) * DETAIL_HEIGHT;
}

// How far the bumps move a point on the smooth terrain.
vec3 detailOffset(vec3 worldPosition, vec3 normal) {
    float viewDistance = distance(viewPos, worldPosition);
    float fade = 1.0 - smoothstep(DETAIL_FADE_START, DETAIL_FADE_END, viewDistance);
    if (fade <= 0.0) return vec3(0.0);
    return normal * fade * detailHeight(worldPosition.xz, detailVertexSpacing(viewDistance));
}
