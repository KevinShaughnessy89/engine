#version 420 core

in vec2 TexCoords;

uniform sampler2D treeAtlasTexture;

void main() {
    if (texture(treeAtlasTexture, TexCoords).a < 0.5) discard;
}
