#version 460 core

#include "skinning.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

out vec3 FragPos;
out vec3 Normal;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main() {
    mat4 modelView = view * model * skinMatrix();
    vec4 worldPosition = modelView * vec4(position, 1.0);
    FragPos = worldPosition.xyz;

    mat3 normalMatrix = transpose(inverse(mat3(modelView)));
    Normal = normalize(normalMatrix * normal);

    gl_Position = projection * worldPosition;
}