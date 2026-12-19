#version 420 core

in vec2 streak;
flat in vec3 litColor;
flat in float opacity;

out vec4 FragColor;

void main() {
    float across = 1.0 - streak.x * streak.x;
    float along = smoothstep(0.0, 0.3, streak.y) * (1.0 - smoothstep(0.7, 1.0, streak.y));
    FragColor = vec4(litColor, opacity * across * along);
}
