// Where snow lies and how deep, shared so the ground, its lighting and the grass all agree.

#include "groundCover.glsl"
#include "lodge.glsl"
#include "weather.glsl"

// Red is how far feet pressed the snow down, green how much they pushed up beside it.
layout(binding = 28) uniform sampler2D snowTrail;  // must match SnowTrail::textureUnit
const float TRAIL_SIZE = 96.0;    // must match SnowTrail::windowSize
const float TRAIL_RANGE = 0.51;   // must match SnowTrail::range
const float PACKED_SHARE = 0.15;  // of the depth, left underfoot

// Steep ground sheds snow; elsewhere it starts as patches that grow together.
float groundSnow(vec2 worldXZ, float normalY, float viewDistance) {
    if (snowCover <= 0.0 || underLodge(worldXZ)) return 0.0;
    float held = smoothstep(0.55, 0.8, normalY);
    if (snowCover >= 1.0) return held;
    float nearby = 1.0 - smoothstep(80.0, 250.0, viewDistance);
    float resistance = valueNoise(worldXZ / 40.0);
    // The small patches would shimmer far away.
    if (nearby > 0.0) {
        float patches = 0.6 * valueNoise(worldXZ / 3.0) + 0.4 * valueNoise(worldXZ / 0.7);
        resistance = mix(resistance, patches, nearby);
    }
    return held * smoothstep(0.8 * resistance, 0.8 * resistance + 0.2, snowCover);
}

// The same, with the water's edge kept clear by the waves.
float snowOnGround(vec2 worldXZ, float normalY, float aboveSea, float viewDistance) {
    return groundSnow(worldXZ, normalY, viewDistance) * smoothstep(0.1, 0.6, aboveSea);
}

// Metres pressed down, then metres piled up.
vec2 snowTrailAt(vec2 worldXZ) {
    if (snowDepth <= 0.0) return vec2(0.0);
    vec2 fromCenter = abs(worldXZ - trailCenter) / TRAIL_SIZE;
    float fade = 1.0 - smoothstep(0.4, 0.47, max(fromCenter.x, fromCenter.y));
    if (fade <= 0.0) return vec2(0.0);
    return fade * TRAIL_RANGE * textureLod(snowTrail, worldXZ / TRAIL_SIZE, 0.0).rg;
}

// 1 where a fire melted the snow through; SnowTrail::update keeps feet from pressing this far.
float snowMelted(vec2 trail) { return smoothstep(0.87, 0.98, trail.x / TRAIL_RANGE); }

// How high the snow's surface stands above the bare ground.
float snowHeight(vec2 trail, float snow) {
    float depth = snowDepth * snow;
    float underfoot = PACKED_SHARE * depth * (1.0 - snowMelted(trail));
    return max(depth - trail.x, underfoot) + trail.y * snow;
}

// Deep snow fills the ground's bumps in; this much of them still shows.
float bumpsShowing(float snow) {
    return mix(1.0, 0.4, snow * min(snowDepth / 0.3, 1.0));
}
