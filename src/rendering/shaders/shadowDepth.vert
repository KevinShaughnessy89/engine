#version 460 core

#include "skinning.glsl"

layout(location = 0) in vec4 position;

uniform mat4 lightSpaceMatrix;
uniform mat4 model;

void main() {
    gl_Position = lightSpaceMatrix * model * skinMatrix() * position;
}
