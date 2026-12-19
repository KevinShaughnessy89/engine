#version 420 core

in vec2 disc;
flat in vec3 litColor;
flat in float opacity;

out vec4 FragColor;

void main() {
    FragColor = vec4(litColor, opacity * (1.0 - smoothstep(0.3, 1.0, length(disc))));
}
