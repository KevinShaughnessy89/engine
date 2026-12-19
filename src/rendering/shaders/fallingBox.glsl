// Drops and flakes fill boxes that repeat around the camera, so they never run out.

uniform vec3 cameraInBox;  // the camera wrapped into FAR_BOX, to keep precision far from the origin
uniform vec3 fallen;       // how far everything has fallen

const float NEAR_BOX = 24.0;        // must divide FAR_BOX evenly
const float FAR_BOX = 72.0;         // must match Weather::fallBoxSize
const float SPEED_FRACTIONS = 8.0;  // must match Weather::fallSpeedFractions

vec3 random3(uint n) {
    uvec3 v = uvec3(n, n + 7919u, n + 15485863u) * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return vec3(v >> 8u) / 16777216.0;
}

// Where one drop or flake is, relative to the camera; speed varies between them.
vec3 fallingCenter(int index, bool isFar, out float speed) {
    float box = isFar ? FAR_BOX : NEAR_BOX;
    // Whole fractions, so every drop still lines up when the fallen distance wraps.
    speed = float(6 + (index / 2) % 5) / SPEED_FRACTIONS;
    return mod(random3(uint(index)) * box + fallen * speed - cameraInBox, box) - 0.5 * box;
}

// Hides the box's edges, the near plane, and far drops too coarse to see up close.
float fallingFade(vec3 center, bool isFar) {
    vec3 edge = abs(center) / (isFar ? FAR_BOX : NEAR_BOX);
    float viewDistance = length(center);
    return (1.0 - smoothstep(0.35, 0.5, max(edge.x, max(edge.y, edge.z)))) *
           (isFar ? smoothstep(8.0, 14.0, viewDistance) : smoothstep(1.0, 2.5, viewDistance));
}
