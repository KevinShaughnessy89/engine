#version 460 core

#include "groundDetail.glsl"

layout(vertices = 3) out;

uniform mat4 view;
uniform mat4 projection;
uniform float maxPatchDistance;  // metres past which patches are dropped, or 0 for no limit

const float PATCH_MARGIN = 2.0;  // metres; more than bumps and snow can move the ground

bool outsidePlane(vec4 plane, vec3 a, vec3 b, vec3 c) {
    float highest = max(dot(plane.xyz, a), max(dot(plane.xyz, b), dot(plane.xyz, c)));
    return highest + plane.w < -PATCH_MARGIN * length(plane.xyz);
}

bool patchHidden(vec3 a, vec3 b, vec3 c) {
    mat4 rows = transpose(projection * view);
    if (outsidePlane(rows[3] + rows[0], a, b, c) || outsidePlane(rows[3] - rows[0], a, b, c) ||
        outsidePlane(rows[3] + rows[1], a, b, c) || outsidePlane(rows[3] - rows[1], a, b, c) ||
        outsidePlane(rows[3] + rows[2], a, b, c))
        return true;

    vec3 center = (a + b + c) / 3.0;
    float reach = max(distance(center, a), max(distance(center, b), distance(center, c)));
    float viewDistance = distance(viewPos, center);
    if (maxPatchDistance > 0.0 && viewDistance - reach > maxPatchDistance + PATCH_MARGIN) return true;

    // Slopes facing well away; nearly edge-on ones stay, since their bumps can still show.
    vec3 normal = normalize(cross(b - a, c - a));
    return dot(normal, viewPos - center) < -(PATCH_MARGIN + 0.3 * viewDistance);
}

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

        // A level of 0 discards the patch before any of its pieces are made.
        if (patchHidden(p0, p1, p2)) {
            gl_TessLevelOuter[0] = 0.0;
            gl_TessLevelOuter[1] = 0.0;
            gl_TessLevelOuter[2] = 0.0;
            gl_TessLevelInner[0] = 0.0;
            return;
        }

        float l0 = edgeTessLevel(p1, p2);
        float l1 = edgeTessLevel(p0, p2);
        float l2 = edgeTessLevel(p0, p1);

        gl_TessLevelOuter[0] = l0;
        gl_TessLevelOuter[1] = l1;
        gl_TessLevelOuter[2] = l2;
        gl_TessLevelInner[0] = (l0 + l1 + l2) / 3.0;
    }
}
