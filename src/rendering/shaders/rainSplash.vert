#version 420 core

// The little crown of water a drop throws up where it lands, built from its number.
#include "groundDetail.glsl"
#include "rainLight.glsl"
#include "terrainSurface.glsl"
#include "weather.glsl"

uniform mat4 view;
uniform mat4 projection;
uniform sampler2D heightBuffer;
uniform float seaLevel;

// Read by rain.frag, which fades to nothing at y = 0: the crown's rim.
out vec2 streak;
flat out vec3 litColor;
flat out float opacity;

const int SEGMENTS = 8;        // must match RainRenderer's splashVertices
const float REACH = 10.0;      // metres around the camera that get splashes
const float LIFETIME = 0.3;    // seconds

float cornerHeight(vec2 gridCorner) {
    return textureLod(heightBuffer, (gridCorner + 0.5) / normalMapBufferSize, 0.0).r;
}

// Same triangle split as grassBlades.comp, so splashes sit on the drawn mesh.
float groundHeight(vec2 worldXZ) {
    vec2 grid = worldXZ / worldTexelSize;
    vec2 cell = floor(grid);
    vec2 f = grid - cell;
    float topRight = cornerHeight(cell + vec2(1.0, 0.0));
    float bottomLeft = cornerHeight(cell + vec2(0.0, 1.0));
    if (f.x + f.y <= 1.0) {
        float topLeft = cornerHeight(cell);
        return topLeft + f.x * (topRight - topLeft) + f.y * (bottomLeft - topLeft);
    }
    float bottomRight = cornerHeight(cell + 1.0);
    return bottomRight + (1.0 - f.x) * (bottomLeft - bottomRight) +
           (1.0 - f.y) * (topRight - bottomRight);
}

void main() {
    streak = vec2(0.0);
    litColor = vec3(0.0);
    opacity = 0.0;
    gl_Position = vec4(0.0, 0.0, 2.0, 1.0);

    // Each instance is one splash after another, every one somewhere new.
    float slot = float(gl_InstanceID);
    float clock = weatherTime / LIFETIME + weatherHash(vec3(slot, 3.0, 11.0)).x;
    float age = fract(clock);
    vec3 random = weatherHash(vec3(slot, floor(clock), 29.0));

    // Fixed in the world, repeating around the camera, so splashes don't slide along with it.
    vec2 fromCamera = mod(random.xy * 2.0 * REACH - viewPos.xz, 2.0 * REACH) - REACH;
    float fade = 1.0 - smoothstep(0.6 * REACH, REACH, length(fromCamera));
    if (fade <= 0.0) return;

    vec2 worldXZ = viewPos.xz + fromCamera;
    vec3 ground = vec3(worldXZ.x, groundHeight(worldXZ), worldXZ.y);
    vec3 normal = normalFromBaked(bakedSurface(worldXZ));
    ground += detailOffset(ground, normal);
    if (ground.y < seaLevel) return;  // water shows rings instead

    // The crown spreads as it ages, rising then falling back; every other spoke is shorter.
    int spoke = gl_VertexID / 2;
    bool isRim = gl_VertexID % 2 == 1;
    float size = mix(0.6, 1.4, random.z);
    float radius = size * (0.015 + 0.05 * sqrt(age)) * (isRim ? 1.5 : 1.0);
    float height = size * 0.32 * age * (1.0 - age) * (spoke % 2 == 0 ? 1.0 : 0.55);
    float angle = 6.2831853 * float(spoke % SEGMENTS) / float(SEGMENTS) + random.x * 6.2831853;

    vec3 tangent = normalize(cross(normal, vec3(0.0, 0.0, 1.0)));
    vec3 bitangent = cross(tangent, normal);
    vec3 position = ground + (tangent * cos(angle) + bitangent * sin(angle)) * radius +
                    normal * (0.01 + (isRim ? height : 0.0));

    streak = vec2(0.0, isRim ? 0.0 : 0.5);
    opacity = 0.6 * fade * (1.0 - age);
    litColor = rainLight(ground, normalize(ground - viewPos));
    gl_Position = projection * view * vec4(position, 1.0);
}
