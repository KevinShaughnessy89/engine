#version 420 core

layout(location = 0) in vec3 corner;
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 center;
layout(location = 3) in float size;
layout(location = 4) in vec3 emitted;
layout(location = 5) in vec2 opacitySpikes;
layout(location = 6) in float rotation;

uniform mat4 view;
uniform mat4 projection;

out vec2 TexCoords;
flat out vec3 glow;
flat out vec2 shape;

void main() {
    float c = cos(rotation);
    float s = sin(rotation);
    vec2 turned = mat2(c, s, -s, c) * corner.xy;
    gl_Position = projection * (view * vec4(center, 1.0) + vec4(turned * size, 0.0, 0.0));
    TexCoords = inTexCoords;
    glow = emitted;
    shape = opacitySpikes;
}
