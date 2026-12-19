#version 460 core

layout(location = 0) out vec4 gPosition;
layout(location = 1) out vec4 gNormal;

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoords;

uniform sampler2D textureDiffuse;

void main() {
    // Mirror instancedModel.frag's cutout -- without this the G-buffer treats the whole
    // rectangular card as solid geometry, so SSAO self-occludes against the transparent parts of
    // overlapping/intersecting cards instead of the actual cutout leaf shape.
    if (texture(textureDiffuse, TexCoords).a < 0.5) discard;

    // A normal facing away would point ssao.frag's samples into the surface, occluding them all.
    vec3 normal = dot(Normal, FragPos) > 0.0 ? -Normal : Normal;

    gPosition = vec4(FragPos, 1.0);
    gNormal = vec4(normal, 1.0);
}
