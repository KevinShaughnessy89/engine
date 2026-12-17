#version 460 core

layout(triangles, fractional_odd_spacing, ccw) in;

out vec3 teNormal;
out vec3 teWorldPos;
out float teViewSpaceDepth;
out float teSkyVisibility;
out vec3 teTangent;
out vec3 teBitangent;

// XZ components of the precomputed per-texel normal (Y reconstructed below); baked on the CPU by
// TerrainMeshGenerator::calculateNormals using the same Sobel gradient this shader used to compute
// per-fragment, now a single texture fetch instead of an 8-tap kernel.
uniform sampler2D normalMapBuffer;
uniform sampler2D textureDisplacement;
float displacementScale = 0.40;  // Adjust this value to control the height of the displacement
// The displacement texture's average, so bumps don't shift the ground off the collision height.
float displacementMidLevel = 0.372;
float tileScale = 4.0;  // must match gbufferTerrain.tese (terrain.frag tiles separately)

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform float worldTexelSize;       // world units per clipmap texel: gridSize / triangleCount
uniform float normalMapBufferSize;  // normalMapBuffer's actual texel dimension (its bufferSize)
uniform float chunkWorldSize;       // TerrainConfig::gridSize, set from C++ each frame
uniform float lod2Stride;           // TerrainConfig::lod2Stride: LOD2 vertex spacing in cells

// Normal XZ, then sky visibility.
vec3 bakedSurface(vec2 worldXZ) {
    // Texel centers sit on the grid vertices, hence the half-texel shift.
    return texture(normalMapBuffer, (worldXZ / worldTexelSize + 0.5) / normalMapBufferSize).rgb;
}

vec3 normalAt(vec2 worldXZ) {
    vec2 xz = bakedSurface(worldXZ).xy;
    return vec3(xz.x, sqrt(max(0.0, 1.0 - xz.x * xz.x - xz.y * xz.y)), xz.y);
}

// Detail displacement at a point: a pure function of world XZ, so both chunks agree on it.
vec3 detailOffsetAt(vec2 worldXZ) {
    float detailHeight = texture(textureDisplacement, worldXZ / chunkWorldSize * tileScale).r;
    return normalAt(worldXZ) * ((detailHeight - displacementMidLevel) * displacementScale);
}

// Neighbouring chunks at different LODs have different vertices along their shared border, so
// there the offset is interpolated between LOD2 lattice points (every lod2Stride cells), which
// both sides share. The border is then the same straight line from either side: no crack.
vec3 detailOffset(vec2 worldXZ) {
    vec2 toBorder = abs(worldXZ - round(worldXZ / chunkWorldSize) * chunkWorldSize);
    float tolerance = 0.01 * worldTexelSize;
    bool onXBorder = toBorder.x < tolerance;  // on a line x = k * chunkWorldSize
    bool onZBorder = toBorder.y < tolerance;
    if (!onXBorder && !onZBorder) return detailOffsetAt(worldXZ);

    float spacing = lod2Stride * worldTexelSize;
    float along = onXBorder ? worldXZ.y : worldXZ.x;
    float start = floor(along / spacing) * spacing;
    float t = (along - start) / spacing;
    vec2 a = onXBorder ? vec2(worldXZ.x, start) : vec2(start, worldXZ.y);
    vec2 b = onXBorder ? vec2(worldXZ.x, start + spacing) : vec2(start + spacing, worldXZ.y);
    return mix(detailOffsetAt(a), detailOffsetAt(b), t);
}

void main() {
    vec3 p0 = gl_in[0].gl_Position.xyz;
    vec3 p1 = gl_in[1].gl_Position.xyz;
    vec3 p2 = gl_in[2].gl_Position.xyz;

    vec3 localPos = gl_TessCoord.x * p0 + gl_TessCoord.y * p1 + gl_TessCoord.z * p2;

    // localPos.y is already the correct baked macro terrain height (TerrainMeshGenerator::
    // generateVertices writes it straight into the vertex buffer) -- normalMapBuffer only feeds
    // the smooth per-vertex normal below, since linear (barycentric) interpolation of p0/p1/p2
    // alone would give a faceted normal. It never moves the vertex -- only the artist-authored
    // textureDisplacement detail layer does that, below.
    vec4 worldPosition = model * vec4(localPos, 1.0);
    vec2 worldXZ = worldPosition.xz;

    vec3 normal = normalAt(worldXZ);

    // tangent/bitangent are pure functions of normal (no independent data), same construction as
    // the old Sobel path: tangent = normalize(vec3(1, Gx*scale, 0)) where Gx*scale == -normal.x/
    // normal.y by construction of normal above, then Gram-Schmidt against normal.
    vec3 tangent = normalize(vec3(1.0, -normal.x / normal.y, 0.0));
    tangent = normalize(tangent - normal * dot(tangent, normal));

    vec3 bitangent = cross(normal, tangent);

    // Artist-authored detail displacement, tiled in world space and applied along the normal so
    // bumps follow the slope; see detailOffset() for how chunk borders are kept crack-free.
    worldPosition.xyz += detailOffset(worldXZ);

    teNormal = normal;
    teWorldPos = worldPosition.xyz;
    teSkyVisibility = bakedSurface(worldXZ).z;
    teViewSpaceDepth = -(view * worldPosition).z;
    teTangent = tangent;
    teBitangent = bitangent;
    gl_Position = projection * view * worldPosition;
}
