#version 460 core

#include "groundDetail.glsl"

layout(vertices = 3) out;

// Enough pieces that each is about as long as the bumps need at this distance.
float edgeTessLevel(vec3 a, vec3 b) {
    float viewDistance = distance(viewPos, (a + b) / 2.0);
    float level = clamp(distance(a, b) / detailVertexSpacing(viewDistance), 1.0, 64.0);
    return mix(level, 1.0, smoothstep(DETAIL_FADE_START, DETAIL_FADE_END, viewDistance));
}

void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    if (gl_InvocationID == 0) {
        vec3 p0 = gl_in[0].gl_Position.xyz;
        vec3 p1 = gl_in[1].gl_Position.xyz;
        vec3 p2 = gl_in[2].gl_Position.xyz;

        float l0 = edgeTessLevel(p1, p2);
        float l1 = edgeTessLevel(p0, p2);
        float l2 = edgeTessLevel(p0, p1);

        gl_TessLevelOuter[0] = l0;
        gl_TessLevelOuter[1] = l1;
        gl_TessLevelOuter[2] = l2;
        gl_TessLevelInner[0] = (l0 + l1 + l2) / 3.0;
    }
}
