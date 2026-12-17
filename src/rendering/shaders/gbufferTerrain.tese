#version 460 core

layout(triangles, fractional_odd_spacing, ccw) in;

out vec3 FragPos;
out vec3 Normal;

uniform sampler2D normalMapBuffer;
uniform sampler2D textureDisplacement;
// Must match terrain.tese's values -- this pass feeds SSAO/depth, so its displaced geometry has
// to agree with what the main color pass actually renders, or AO reads as offset from the surface.
float displacementScale = 0.40;
// The displacement texture's average, so bumps don't shift the ground off the collision height.
float displacementMidLevel = 0.372;
float tileScale = 4.0;  // must match terrain.tese, or SSAO sees different bumps than are drawn

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform float worldTexelSize;       // world units per clipmap texel: gridSize / triangleCount
uniform float normalMapBufferSize;  // normalMapBuffer's actual texel dimension (its bufferSize)
uniform float chunkWorldSize;       // TerrainConfig::gridSize, set from C++ each frame
uniform float lod2Stride;           // TerrainConfig::lod2Stride: LOD2 vertex spacing in cells

vec3 normalAt(vec2 worldXZ) {
    // Texel centers sit on the grid vertices, hence the half-texel shift.
    vec2 xz =
        texture(normalMapBuffer, (worldXZ / worldTexelSize + 0.5) / normalMapBufferSize).rg;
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

    // localPos.y is already the correct baked terrain height -- normalMapBuffer only feeds the
    // precomputed normal below; textureDisplacement is what actually moves the vertex.
    vec4 worldPosition = model * vec4(localPos, 1.0);
    vec2 worldXZ = worldPosition.xz;
    // Same precomputed normal as terrain.tese -- see that file for the derivation.
    vec3 geometricNormal = normalAt(worldXZ);

    // Same crack-free border handling as terrain.tese.
    worldPosition.xyz += detailOffset(worldXZ);

    vec4 viewPosition = view * worldPosition;

    FragPos = viewPosition.xyz;
    Normal = normalize(mat3(transpose(inverse(view * model))) * geometricNormal);

    gl_Position = projection * viewPosition;
}
