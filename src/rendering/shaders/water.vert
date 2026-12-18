#version 420 core

// A camera-centred grid built from the vertex number: even spacing nearby, stretched to the horizon.
#include "waterWaves.glsl"

out vec3 worldPos;
out vec3 viewSpacePos;
out vec2 basePos;      // the point before the waves moved it
out float shoreScale;  // waves die down in the shallows

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform float seaLevel;
uniform float halfExtent;
uniform float nearExtent;
const int cellsPerSide = 128;  // fewer than the C++ side draws; the rest are discarded

uniform sampler2D heightBuffer;
uniform float worldTexelSize;
uniform float normalMapBufferSize;
uniform float heightRange;

void main() {
    const vec2 corners[6] = vec2[](vec2(0, 0), vec2(0, 1), vec2(1, 0),
                                   vec2(1, 0), vec2(0, 1), vec2(1, 1));
    int cell = gl_VertexID / 6;
    vec2 grid = vec2(cell % cellsPerSide, cell / cellsPerSide) + corners[gl_VertexID % 6];
    vec2 u = grid / float(cellsPerSide) * 2.0 - 1.0;

    // Snapped to whole cells so the waves don't swim as the camera moves.
    float cellSize = 2.0 * nearExtent / float(cellsPerSide);
    vec2 center = floor(viewPos.xz / cellSize + 0.5) * cellSize;
    vec2 u3 = u * u * u;
    basePos = center + u * nearExtent + u3 * u3 * u * halfExtent;

    shoreScale = 1.0;
    if (distance(basePos, viewPos.xz) < heightRange) {
        vec2 uv = (basePos / worldTexelSize + 0.5) / normalMapBufferSize;
        shoreScale = clamp((seaLevel - textureLod(heightBuffer, uv, 0.0).r) / 6.0, 0.05, 1.0);
    }

    // The far cells are too big to carry waves, so the geometry flattens out there.
    float reach = 1.0 - smoothstep(0.6 * nearExtent, 0.95 * nearExtent, distance(basePos, viewPos.xz));
    vec3 normal;
    float crest;
    vec3 offset = gerstner(basePos, shoreScale * reach, normal, crest);
    worldPos = vec3(basePos.x, seaLevel, basePos.y) + offset;

    viewSpacePos = (view * vec4(worldPos, 1.0)).xyz;
    gl_Position = projection * vec4(viewSpacePos, 1.0);
    if (cell >= cellsPerSide * cellsPerSide) gl_Position = vec4(0.0);
}
