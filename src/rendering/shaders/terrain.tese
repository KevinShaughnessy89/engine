#version 460 core

#include "snowyGround.glsl"
#include "terrainSurface.glsl"

layout(triangles, fractional_odd_spacing, ccw) in;

out vec3 teWorldPos;
out vec3 teSmoothPos;  // before the bumps and snow, which the shadow map leaves out
out float teViewSpaceDepth;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main() {
    vec3 p0 = gl_in[0].gl_Position.xyz;
    vec3 p1 = gl_in[1].gl_Position.xyz;
    vec3 p2 = gl_in[2].gl_Position.xyz;

    vec3 localPos = gl_TessCoord.x * p0 + gl_TessCoord.y * p1 + gl_TessCoord.z * p2;

    // localPos.y is already the baked terrain height; only bumps and snow move the vertex.
    vec4 worldPosition = model * vec4(localPos, 1.0);
    vec3 normal = normalFromBaked(bakedSurface(worldPosition.xz));

    teSmoothPos = worldPosition.xyz;
    worldPosition.xyz += snowyGroundOffset(worldPosition.xyz, normal, worldTexelSize / 64.0);

    teWorldPos = worldPosition.xyz;
    teViewSpaceDepth = -(view * worldPosition).z;
    gl_Position = projection * view * worldPosition;
}
