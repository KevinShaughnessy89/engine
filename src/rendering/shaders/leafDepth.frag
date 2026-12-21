#version 420 core

in vec2 TexCoords;

uniform sampler2D textureDiffuse;

void main() {
    // Must match instancedModel.frag, or a leaf's edge would be left with depth but no color.
    if (texture(textureDiffuse, TexCoords).a < 0.1) discard;
}
