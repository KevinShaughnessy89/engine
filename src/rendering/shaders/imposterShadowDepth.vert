#version 420 core

layout(location = 0) in vec3 position;  // quad-local, already scaled to boundingRadius
layout(location = 1) in vec2 inTexCoords;
layout(location = 2) in vec3 instancePosition;
layout(location = 3) in float size;
layout(location = 6) in float rotation;

uniform mat4 lightSpaceMatrix;
uniform vec3 centerOffset;  // tree origin to the model center the atlas was baked around
uniform vec3 sunDirection;  // toward the sun
uniform float gridRes;

out vec2 TexCoords;

mat3 rotationY(float angle) {
    float c = cos(angle);
    float s = sin(angle);

    return mat3(c, 0, s, 0, 1, 0, -s, 0, c);
}

void main() {
    // The atlas was baked around the unrotated tree, so the sun is looked up in the tree's frame.
    mat3 rot = rotationY(rotation);
    vec3 localSun = transpose(rot) * sunDirection;

    // The atlas only holds views with z >= 0; the opposite view's axes mirror the outline.
    vec3 viewDirection = localSun.z < 0.0 ? -localSun : localSun;
    vec2 oct = viewDirection.xy / (abs(viewDirection.x) + abs(viewDirection.y) + viewDirection.z);
    vec2 tile = clamp(floor((oct * 0.5 + 0.5) * gridRes), 0.0, gridRes - 1.0);

    // Rebuild the camera axes ImposterBaker::captureView used for that tile.
    vec2 tileCenter = (tile + 0.5) / gridRes * 2.0 - 1.0;
    vec3 bakedDirection =
        normalize(vec3(tileCenter, 1.0 - abs(tileCenter.x) - abs(tileCenter.y)));
    vec3 bakedUp = abs(bakedDirection.y) > 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 quadRight = normalize(cross(bakedUp, bakedDirection));
    vec3 quadUp = cross(bakedDirection, quadRight);

    vec3 center = instancePosition + rot * (centerOffset * size);
    vec3 worldPosition = center + rot * (quadRight * position.x + quadUp * position.y) * size;

    TexCoords = (tile + inTexCoords) / gridRes;
    gl_Position = lightSpaceMatrix * vec4(worldPosition, 1.0);
}
