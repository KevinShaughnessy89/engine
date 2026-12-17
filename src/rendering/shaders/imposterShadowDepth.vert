#version 420 core

layout(location = 0) in vec3 position;  // quad-local, already scaled to boundingRadius
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 instancePosition;
layout(location = 3) in float size;

uniform mat4 lightSpaceMatrix;
uniform vec3 centerOffset;  // tree origin to the model center the atlas was baked around
uniform vec3 quadRight;     // axes of the baked view, so the silhouette lines up with the real tree
uniform vec3 quadUp;
uniform vec2 atlasTile;  // baked view nearest the sun; the sun is directional, so all trees share it
uniform float gridRes;

out vec2 TexCoords;

void main() {
    vec3 center = instancePosition + centerOffset * size;
    vec3 worldPosition = center + (quadRight * position.x + quadUp * position.y) * size;

    TexCoords = (atlasTile + inTexCoords) / gridRes;
    gl_Position = lightSpaceMatrix * vec4(worldPosition, 1.0);
}
