#version 420 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D image;
uniform bool horizontal;

void main() {
    
    // Gaussian, sigma 1.75 pixels; counting both sides these add up to 1, so brightness is kept.
    float weights[5] = float[](0.230070, 0.195414, 0.119740, 0.052931, 0.016880);
    vec2 tex_offset = 1.0 / textureSize(image, 0); // gets size of single texel
    float result = texture(image, TexCoords).r * weights[0];
    for (int i = 1; i < 5; ++i) {
        vec2 offset = horizontal ? vec2(tex_offset.x * i, 0.0) : vec2(0.0, tex_offset.y * i);
        result += texture(image, TexCoords + offset).r * weights[i];
        result += texture(image, TexCoords - offset).r * weights[i];
    }
    FragColor = vec4(result);
}