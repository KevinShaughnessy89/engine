#version 420 core

in vec2 TexCoords;

uniform sampler2D textureDiffuse;
uniform bool isAlphaCutout;

void main() {
    if (isAlphaCutout && texture(textureDiffuse, TexCoords).a < 0.5) discard;
}
