#version 420 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D image;
uniform bool horizontal;

// Blurs all four channels: color in rgb, the sun mask in alpha.
void main() {
    // Gaussian, sigma 1.75 pixels; counting both sides these add up to 1, so brightness is kept.
    // Each outer tap sits between two pixels, so linear filtering averages both in one read.
    const float weights[3] = float[](0.230070, 0.315154, 0.069811);
    const float offsets[3] = float[](0.0, 1.379942, 3.241796);
    vec2 texel = 1.0 / vec2(textureSize(image, 0));
    vec2 direction = horizontal ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);
    vec4 result = texture(image, TexCoords) * weights[0];
    for (int i = 1; i < 3; ++i) {
        result += texture(image, TexCoords + direction * offsets[i]) * weights[i];
        result += texture(image, TexCoords - direction * offsets[i]) * weights[i];
    }
    FragColor = result;
}
