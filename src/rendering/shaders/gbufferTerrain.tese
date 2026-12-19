#version 460 core

#include "snowyGround.glsl"

layout(triangles, fractional_odd_spacing, ccw) in;

out vec3 FragPos;
out vec3 Normal;

uniform sampler2D normalMapBuffer;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform float worldTexelSize;       // world units per clipmap texel: gridSize / triangleCount
uniform float normalMapBufferSize;  // normalMapBuffer's actual texel dimension (its bufferSize)

vec3 normalAt(vec2 worldXZ) {
    // Texel centers sit on the grid vertices, hence the half-texel shift.
    vec2 xz =
        texture(normalMapBuffer, (worldXZ / worldTexelSize + 0.5) / normalMapBufferSize).rg;
    return vec3(xz.x, sqrt(max(0.0, 1.0 - xz.x * xz.x - xz.y * xz.y)), xz.y);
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

    worldPosition.xyz +=
        snowyGroundOffset(worldPosition.xyz, geometricNormal, worldTexelSize / 64.0);

    vec4 viewPosition = view * worldPosition;

    FragPos = viewPosition.xyz;
    Normal = normalize(mat3(transpose(inverse(view * model))) * geometricNormal);

    gl_Position = projection * viewPosition;
}
