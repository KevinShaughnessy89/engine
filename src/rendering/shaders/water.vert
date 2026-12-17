#version 420 core

// A flat grid at sea level built from the vertex number, dense at the camera and sparse far away.
out vec3 worldPos;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform float seaLevel;
uniform float halfExtent;
uniform int cellsPerSide;

void main() {
    const vec2 corners[6] = vec2[](vec2(0, 0), vec2(0, 1), vec2(1, 0),
                                   vec2(1, 0), vec2(0, 1), vec2(1, 1));
    int cell = gl_VertexID / 6;
    vec2 grid = vec2(cell % cellsPerSide, cell / cellsPerSide) + corners[gl_VertexID % 6];
    vec2 u = grid / float(cellsPerSide) * 2.0 - 1.0;

    vec2 offset = u * u * u * halfExtent;  // cubed, so each side keeps its sign
    worldPos = vec3(viewPos.x + offset.x, seaLevel, viewPos.z + offset.y);
    gl_Position = projection * view * vec4(worldPos, 1.0);
}
