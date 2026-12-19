#version 420 core

in vec2 TexCoords;
flat in vec3 glow;
flat in vec2 shape;  // x opacity, y spikes

out vec4 FragColor;

void main() {
    vec2 fromCenter = 2.0 * (TexCoords - 0.5);
    float radius = length(fromCenter);
    // Five spikes; the tiny offset keeps atan defined at the center.
    float spike = abs(cos(2.5 * atan(fromCenter.y, fromCenter.x + 1e-5)));
    float reach = mix(1.0, 0.35 + 0.65 * spike * spike, shape.y);
    float strength = 1.0 - smoothstep(0.0, reach, radius);
    float alpha = shape.x * strength;
    if (alpha < 0.004) discard;
    FragColor = vec4(glow, alpha);
}
