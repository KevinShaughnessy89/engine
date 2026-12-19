// How far the bumps and the snow on them move a point on the smooth terrain.

#include "groundDetail.glsl"
#include "snowCover.glsl"

uniform float seaLevel;

// finestSpacing is the closest the mesh's vertices can get, in metres.
vec3 snowyGroundOffset(vec3 worldPosition, vec3 normal, float finestSpacing) {
    float viewDistance = distance(viewPos, worldPosition);
    float fade = 1.0 - smoothstep(DETAIL_FADE_START, DETAIL_FADE_END, viewDistance);
    if (fade <= 0.0) return vec3(0.0);

    vec2 xz = worldPosition.xz;
    float spacing = detailVertexSpacing(viewDistance);
    float snow = snowOnGround(xz, normal.y, worldPosition.y - seaLevel, viewDistance);
    vec3 offset = normal * detailHeight(xz, spacing) * bumpsShowing(snow);
    if (snow > 0.0) {
        // Averaged over about a vertex's share of the ground, or narrow tracks turn into spikes.
        float reach = 0.25 * max(spacing, finestSpacing);
        vec2 trail = 0.25 * (snowTrailAt(xz + vec2(reach, reach)) +
                             snowTrailAt(xz + vec2(-reach, reach)) +
                             snowTrailAt(xz + vec2(reach, -reach)) +
                             snowTrailAt(xz - vec2(reach, reach)));
        offset.y += snowHeight(trail, snow);
    }
    return fade * offset;
}
