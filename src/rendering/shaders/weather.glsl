// The weather every shader shares. Include after #version.

// Binding must match RainRenderer::weatherBindingPoint.
layout(std140, binding = 3) uniform Weather {
    float overcast;     // 0 clear, 1 clouded over
    float rainAmount;   // 0 dry, 1 pouring
    float wetness;      // how soaked the ground is; rises in rain, dries slowly after
    float weatherTime;  // seconds, stopped while the world is paused
    float snowCover;    // how much of the ground snow hides
    float snowDepth;    // metres, where nothing has trodden it
    vec2 trailCenter;   // world XZ that snowTrail is centred on
};

const float WET_DARKENING = 0.6;  // soaked surfaces keep this share of their color

const vec3 SNOW_ALBEDO = vec3(0.78, 0.79, 0.81);

vec3 wetAlbedo(vec3 albedo) { return albedo * mix(1.0, WET_DARKENING, wetness); }

vec3 weatherHash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx);
}

// Slope of the rings that raindrops leave on still water, at a point in metres.
vec2 rainRipples(vec2 p) {
    vec2 slope = vec2(0.0);
    for (int layer = 0; layer < 3; layer++) {
        vec2 scaled = p * (2.2 + 0.9 * float(layer)) + float(layer) * vec2(0.37, 0.71);
        vec2 cell = floor(scaled);
        // Each cell gets one drop after another, every one landing somewhere new.
        float clock = weatherTime * 1.4 + weatherHash(vec3(cell, float(layer))).x;
        float age = fract(clock);
        vec3 drop = weatherHash(vec3(cell, floor(clock) + 17.0 * float(layer)));
        if (drop.z > rainAmount) continue;

        // Rings stay within the cell, so neighbours never need checking.
        vec2 offset = scaled - cell - mix(vec2(0.35), vec2(0.65), drop.xy);
        float fromCenter = max(length(offset), 1e-3);
        float fromRing = (fromCenter - 0.35 * age) / 0.07;
        float wave = sin(fromRing * 4.0) * exp(-fromRing * fromRing);
        slope += offset / fromCenter * wave * (1.0 - age) * (1.0 - age);
    }
    return slope * 0.35;
}
