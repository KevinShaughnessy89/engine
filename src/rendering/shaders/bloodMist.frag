#version 420 core

in vec2 TexCoords;
flat in vec3 litColor;
flat in vec2 fade;  // x opacity, y softness

out vec4 FragColor;

void main() {
    float radius = 2.0 * length(TexCoords - 0.5);
    float alpha = fade.x * (1.0 - smoothstep(1.0 - fade.y, 1.0, radius));
    if (alpha < 0.004) discard;
    FragColor = vec4(litColor, alpha);
}
