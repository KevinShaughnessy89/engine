#version 460 core

layout(location = 0) out float viewDepth;

uniform sampler2D sceneDepth;
uniform float nearPlane;
uniform float farPlane;

const int BLOCK = 8;  // must match SceneDepth::blockSize

// Closer than this is mostly the weapon in hand, which moves with the camera and so hides nothing.
const float NEAREST_OCCLUDER = 3.0;

float linearDepth(float depth) {
    return nearPlane * farPlane / (farPlane - depth * (farPlane - nearPlane));
}

// Keeps the farthest depth in each block, so a gap anywhere in it counts as open.
void main() {
    ivec2 last = textureSize(sceneDepth, 0) - 1;
    ivec2 corner = ivec2(gl_FragCoord.xy) * BLOCK;
    float nearest = 1.0;
    float farthest = 0.0;
    for (int y = 0; y < BLOCK; y++) {
        for (int x = 0; x < BLOCK; x++) {
            float depth = texelFetch(sceneDepth, min(corner + ivec2(x, y), last), 0).r;
            nearest = min(nearest, depth);
            farthest = max(farthest, depth);
        }
    }
    viewDepth = linearDepth(nearest) < NEAREST_OCCLUDER ? farPlane : linearDepth(farthest);
}
