// Where grass grows and what color it is, shared so the blades always match the painted ground.

const vec3 GRASS_TINT = vec3(0.60, 0.74, 0.42);

// Slope is 1 - normal.y. Erosion leaves only about 5% of the terrain steeper than 35 degrees.
const float GRASS_FADE_START = 1.0 - cos(radians(28.0));
const float GRASS_FADE_END = 1.0 - cos(radians(38.0));

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float valueNoise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = smoothstep(0.0, 1.0, fract(p));
    float bottom = mix(hash21(cell), hash21(cell + vec2(1.0, 0.0)), f.x);
    float top = mix(hash21(cell + vec2(0.0, 1.0)), hash21(cell + vec2(1.0, 1.0)), f.x);
    return mix(bottom, top, f.y);
}

float coverNoise(vec2 worldXZ) {
    return 0.65 * valueNoise(worldXZ / 50.0) + 0.35 * valueNoise(worldXZ / 12.0);
}

// Shifting the slope by noise breaks up what would otherwise be clean contour lines.
float noisySlope(vec3 normal, float noise) {
    return 1.0 - normal.y + (noise - 0.5) * 0.04;
}

// How much of the soil is grass rather than dirt.
float grassAmount(float slope, float noise) {
    return smoothstep(0.14, 0.32, noise) *
           (1.0 - smoothstep(GRASS_FADE_START, GRASS_FADE_END, slope));
}

// How much of the ground is bare stony shore; `height` is metres above the water.
float shoreAmount(vec2 worldXZ, float height) {
    float top = mix(0.3, 2.0, valueNoise(worldXZ / 60.0)) + 0.5 * (valueNoise(worldXZ / 9.0) - 0.5);
    return 1.0 - smoothstep(top - 0.25, top + 0.25, height);
}

// Turns baked sky visibility into a multiplier for sky light. Squared to deepen the valleys: the
// physical amount reads as too subtle.
float skyAccess(float visibility) {
    return visibility * visibility;
}

// Broad light and dark patches, so large areas of one layer don't look uniform.
float broadBrightness(vec2 worldXZ) {
    return mix(0.8, 1.2, valueNoise(worldXZ / 350.0));
}
