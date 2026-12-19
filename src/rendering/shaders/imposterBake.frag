#version 420 core

layout(location = 0) out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D textureDiffuse;

void main() {
    vec4 texColor = texture(textureDiffuse, TexCoords);
    // Low, since a tree this small blurs its thin leaves toward transparent.
    if (texColor.a < 0.3) discard;

    FragColor = vec4(texColor.rgb, 1.0);
}
