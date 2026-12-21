// Thins a tree's leaves smoothly with distance: cards shrink away one by one as the rest grow.
// Include after #version, in vertex shaders.

uniform int leafCards;         // cards in the mesh, or 0 when it isn't thinned
uniform vec2 leafShareRange;   // least and most of them a tree may show
uniform vec2 leafThinning;     // x metres where thinning starts, y falloff
uniform vec3 leafEye;          // the camera, in the shadow passes too

const float LEAF_SHRINK_BAND = 0.25;  // must match shrinkBand in InstancedMesh::leafIndexCount
const float LEAF_MAX_GROWTH = 2.6;

vec3 thinnedLeaf(vec3 corner, vec3 center, vec3 instancePosition) {
    if (leafCards == 0) return corner;

    float eyeDistance = max(length(leafEye - instancePosition), leafThinning.x);
    float share = clamp(pow(leafThinning.x / eyeDistance, leafThinning.y), leafShareRange.x,
                        leafShareRange.y);

    // The cards are stored in random order, four corners each.
    float rank = (float(gl_VertexID / 4) + 0.5) / float(leafCards);
    float shown = clamp((share * (1.0 + LEAF_SHRINK_BAND) - rank) / (share * LEAF_SHRINK_BAND),
                        0.0, 1.0);
    float growth = min(inversesqrt(share), LEAF_MAX_GROWTH);
    return center + (corner - center) * shown * growth;
}
