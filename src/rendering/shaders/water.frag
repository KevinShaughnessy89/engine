#version 420 core

out vec4 FragColor;

in vec3 worldPos;

uniform vec3 viewPos;
uniform float seaLevel;
uniform float time;
uniform vec3 sunPosition;
uniform vec3 lightColor;
uniform vec3 topColor;
uniform vec3 horizonColor;
uniform vec3 bottomColor;

uniform sampler2D heightBuffer;
uniform float worldTexelSize;
uniform float normalMapBufferSize;
uniform float heightRange;  // past this from the camera the height buffer holds nothing useful

float hash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// Slope of smooth value noise.
vec2 noiseSlope(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 s = f * f * (3.0 - 2.0 * f);
    vec2 ds = 6.0 * f * (1.0 - f);
    float a = hash(i);
    float b = hash(i + vec2(1.0, 0.0));
    float c = hash(i + vec2(0.0, 1.0));
    float d = hash(i + vec2(1.0, 1.0));
    return ds * vec2(mix(b - a, d - c, s.y), mix(c - a, d - b, s.x));
}

// One layer of moving ripples, faded out before it gets small enough to shimmer.
vec2 ripple(float wavelength, vec2 drift, float steepness, float viewDistance) {
    float fade = 1.0 - smoothstep(60.0 * wavelength, 200.0 * wavelength, viewDistance);
    return noiseSlope((worldPos.xz + drift * time) / wavelength) * steepness * fade;
}

vec3 skyColor(vec3 direction) {
    float t = clamp(direction.y, 0.0, 1.0);
    return t < 0.3 ? mix(bottomColor, horizonColor, t / 0.3)
                   : mix(horizonColor, topColor, (t - 0.3) / 0.7);
}

void main() {
    vec3 toCamera = viewPos - worldPos;
    float viewDistance = length(toCamera);
    vec3 V = toCamera / viewDistance;

    vec2 slope = ripple(2.0, vec2(0.5, 0.3), 0.08, viewDistance) +
                 ripple(7.0, vec2(-0.8, 0.6), 0.10, viewDistance) +
                 ripple(31.0, vec2(1.1, -0.9), 0.08, viewDistance);
    vec3 N = normalize(vec3(-slope.x, 1.0, -slope.y));
    if (V.y < 0.0) N = -N;  // seen from below

    float depth = 1000.0;
    if (distance(worldPos.xz, viewPos.xz) < heightRange) {
        vec2 uv = (worldPos.xz / worldTexelSize + 0.5) / normalMapBufferSize;
        depth = max(seaLevel - textureLod(heightBuffer, uv, 0.0).r, 0.0);
    }

    vec3 sun = normalize(sunPosition);
    vec3 reflected = reflect(-V, N);
    reflected.y = abs(reflected.y);
    float fresnel = 0.02 + 0.98 * pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);

    vec3 body = mix(vec3(0.04, 0.16, 0.14), vec3(0.004, 0.025, 0.05), 1.0 - exp(-depth / 12.0));
    body *= lightColor * max(sun.y, 0.0) / 3.14159 + topColor * 0.5;

    vec3 color = mix(body, skyColor(reflected), fresnel);
    color += lightColor * pow(max(dot(reflected, sun), 0.0), 600.0) * step(0.0, sun.y);

    // Clear in the shallows, and gone right at the shore so the edge is soft.
    float alpha = max(1.0 - exp(-depth / 3.0), fresnel) * smoothstep(0.0, 0.4, depth);
    FragColor = vec4(color, alpha);
}
