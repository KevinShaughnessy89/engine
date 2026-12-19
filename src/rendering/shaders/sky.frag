#version 420 core

#include "weather.glsl"

out vec4 FragColor;

in vec3 worldPosition;

uniform vec3 sunPosition;
uniform float time;
uniform bool skyOnly;  // set while capturing the sky into skyMap
uniform samplerCube skyMap;  // the captured sky in rgb, the air's share of its light in alpha

const float starScale = 150.0;    // higher gives smaller, more numerous stars
const float starDensity = 0.015;  // share of cells holding a star

// Earth's atmosphere, in meters.
const float planetRadius = 6360e3;
const float atmosphereRadius = 6420e3;
const float viewerHeight = 200.0;
const float rayleighHeight = 8000.0;  // height over which air thins by a factor of e
const float mieHeight = 1200.0;       // the same for haze, which stays low
const vec3 rayleighScattering = vec3(5.8e-6, 13.5e-6, 33.1e-6);  // air scatters blue most
const float mieScattering = 8e-6;  // raise for hazier skies, wider sun glow and redder sunsets
const float mieExtinction = mieScattering * 1.11;
const vec3 ozoneAbsorption = vec3(0.65e-6, 1.881e-6, 0.085e-6);  // keeps twilight zenith blue
const float mieG = 0.76;          // how strongly haze scatters forward, around the sun
const float sunIntensity = 50.0;  // overall sky brightness; tune against the tonemapper
const int viewSteps = 16;
const int lightSteps = 6;

// Cloud layer, drawn flat but shaded to look rounded.
const float clearCloudCover = 0.5;    // 0 is no clouds, 1 is no gaps
const float overcastCloudCover = 0.95;
const float overcastBrightness = 0.4;  // the flat grey behind the clouds, by day
const float cloudSpeed = 0.01;
const float cloudHeight = 3000.0;     // meters, for the sunlight that reaches the clouds
const float cloudBrightness = 2.0;
const float cloudBump = 1.5;          // how strongly billows face toward or away from the sun
const float cloudShadowStep = 0.06;   // spacing of the self-shadow samples toward the sun
const int cloudShadowSteps = 3;

float hash(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 s = f * f * (3.0 - 2.0 * f);
    float a = hash(vec3(i, 0.0));
    float b = hash(vec3(i + vec2(1.0, 0.0), 0.0));
    float c = hash(vec3(i + vec2(0.0, 1.0), 0.0));
    float d = hash(vec3(i + vec2(1.0, 1.0), 0.0));
    return mix(mix(a, b, s.x), mix(c, d, s.x), s.y);
}

float fbm(vec2 p, int octaves) {
    float sum = 0.0;
    float weight = 0.5;
    for (int i = 0; i < octaves; i++) {
        sum += noise(p) * weight;
        p = mat2(1.6, 1.2, -1.2, 1.6) * p;  // rotate each octave to hide the grid
        weight *= 0.5;
    }
    return sum;
}

vec3 stars(vec3 direction) {
    vec3 p = direction * starScale;
    vec3 cell = floor(p);
    if (hash(cell) > starDensity) return vec3(0.0);

    vec3 center = cell + 0.25 + 0.5 * vec3(hash(cell + 1.0), hash(cell + 2.0), hash(cell + 3.0));
    float radius = max(0.15, length(fwidth(p)) * 0.7);  // at least about a pixel, to avoid shimmer
    float point = 1.0 - smoothstep(0.0, radius, length(p - center));
    float brightness = 0.3 + 0.9 * pow(hash(cell + 4.0), 3.0);
    float twinkle = 0.8 + 0.2 * sin(time * 3.0 + hash(cell + 5.0) * 6.283);
    vec3 tint = mix(vec3(0.7, 0.8, 1.0), vec3(1.0, 0.9, 0.7), hash(cell + 6.0));
    return tint * point * brightness * twinkle;
}

float henyeyGreenstein(float cosAngle, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (12.566 * pow(1.0 + g2 - 2.0 * g * cosAngle, 1.5));
}

// Distances to where a ray enters and leaves a sphere at the origin; misses are negative.
vec2 raySphere(vec3 origin, vec3 direction, float radius) {
    float b = dot(origin, direction);
    float c = dot(origin, origin) - radius * radius;
    float d = b * b - c;
    if (d < 0.0) return vec2(-1.0);
    d = sqrt(d);
    return vec2(-b - d, -b + d);
}

// Air, haze and ozone density at a height, each relative to sea level (ozone peaks at 25km).
vec3 densities(float height) {
    float ozone = max(0.0, 1.0 - abs(height - 25000.0) / 15000.0);
    return vec3(exp(-height / rayleighHeight), exp(-height / mieHeight), ozone);
}

vec3 extinction(vec3 depth) {
    return rayleighScattering * depth.x + mieExtinction * depth.y + ozoneAbsorption * depth.z;
}

// Density summed along the path to the sun; the planet's shadow makes it effectively infinite.
vec3 depthToSun(vec3 position, vec3 sunDirection) {
    if (raySphere(position, sunDirection, planetRadius).x > 0.0) return vec3(1e9);
    float stepSize = raySphere(position, sunDirection, atmosphereRadius).y / float(lightSteps);
    vec3 depth = vec3(0.0);
    for (int i = 0; i < lightSteps; i++) {
        vec3 point = position + sunDirection * (float(i) + 0.5) * stepSize;
        depth += densities(length(point) - planetRadius) * stepSize;
    }
    return depth;
}

// Sunlight left after crossing the atmosphere to a point at this height.
vec3 sunlightAt(float height, vec3 sunDirection) {
    return exp(-extinction(depthToSun(vec3(0.0, planetRadius + height, 0.0), sunDirection)));
}

// Single scattering along the view ray; also returns the air's share alone, without the sun's halo.
vec3 atmosphere(vec3 direction, vec3 sunDirection, out vec3 airLight) {
    vec3 origin = vec3(0.0, planetRadius + viewerHeight, 0.0);
    float rayLength = raySphere(origin, direction, atmosphereRadius).y;
    float ground = raySphere(origin, direction, planetRadius).x;
    if (ground > 0.0) rayLength = ground;

    vec3 rayleighSum = vec3(0.0);
    vec3 mieSum = vec3(0.0);
    vec3 viewDepth = vec3(0.0);
    for (int i = 0; i < viewSteps; i++) {
        // Steps grow with distance, since the dense air that matters most is near the viewer.
        float t0 = rayLength * pow(float(i) / float(viewSteps), 2.0);
        float t1 = rayLength * pow(float(i + 1) / float(viewSteps), 2.0);
        vec3 position = origin + direction * (0.5 * (t0 + t1));
        vec3 density = densities(length(position) - planetRadius) * (t1 - t0);

        viewDepth += density * 0.5;
        vec3 transmittance = exp(-extinction(viewDepth + depthToSun(position, sunDirection)));
        viewDepth += density * 0.5;

        rayleighSum += transmittance * density.x;
        mieSum += transmittance * density.y;
    }

    float mu = dot(direction, sunDirection);
    float rayleighPhase = 0.0597 * (1.0 + mu * mu);
    airLight = sunIntensity * rayleighSum * rayleighScattering * rayleighPhase;
    return airLight + sunIntensity * mieSum * mieScattering * henyeyGreenstein(mu, mieG);
}

// Shades the flat layer as if it had depth; rgb is the cloud color, a its opacity.
vec4 shadeClouds(vec3 direction, vec3 sunDirection, vec3 airLight) {
    float elevation = direction.y;
    vec2 uv = direction.xz / (elevation + 0.15) * 1.5 + time * cloudSpeed * vec2(1.0, 0.4);
    float edge = 1.0 - mix(clearCloudCover, overcastCloudCover, overcast);
    float coverage = fbm(uv, 5);
    float density = smoothstep(edge, edge + 0.15, coverage);
    if (density <= 0.0) return vec4(0.0);
    float thickness = smoothstep(edge, edge + 0.45, coverage);  // 0 at wispy edges, 1 in cores

    // Treat coverage as a bumpy surface, so each billow has a side facing the sun.
    const float e = 0.02;
    vec2 gradient = vec2(fbm(uv + vec2(e, 0.0), 5), fbm(uv + vec2(0.0, e), 5)) - coverage;
    vec3 normal = normalize(vec3(-gradient.x / e * cloudBump, 1.0, -gradient.y / e * cloudBump));
    float facing = clamp((dot(normal, sunDirection) + 0.5) / 1.5, 0.0, 1.0);

    // Cloud crossed on the way toward the sun shades this spot; a low sun crosses more.
    vec2 sunStep = normalize(sunDirection.xz + vec2(1e-5)) * cloudShadowStep;
    sunStep *= 1.0 + 2.0 * (1.0 - smoothstep(0.0, 0.3, sunDirection.y));
    float depth = 0.0;
    for (int i = 1; i <= cloudShadowSteps; i++) {
        depth += max(fbm(uv + sunStep * float(i), 3) - edge, 0.0);
    }
    depth *= 6.0;
    float sunReach = max(exp(-depth), 0.7 * exp(-0.25 * depth));  // long tail for bounced light

    float mu = dot(direction, sunDirection);
    vec2 flatDirection = normalize(direction.xz + vec2(1e-5));
    float sunSide = dot(flatDirection, normalize(sunDirection.xz + vec2(1e-5))) * 0.5 + 0.5;
    float powder = mix(1.0 - exp(-density * 4.0), 1.0, max(mu, 0.0));  // dark-edged billows
    float light = sunReach * facing * powder * (0.6 + 0.4 * sunSide);

    // Sunlight reddens and goes out with the sun; thick cores block the sky light from above.
    vec3 sunlight = sunlightAt(cloudHeight, sunDirection) * cloudBrightness;
    vec3 color = airLight * 0.6 * mix(1.0, 0.6, thickness) + sunlight * (0.1 + 0.9 * light);

    // Light scatters forward through thin cloud, so edges near the sun shine.
    color += sunlight * henyeyGreenstein(mu, 0.7) * (1.0 - thickness) * 1.25;

    color *= mix(1.0, 0.75, overcast);  // rain clouds are deep, so less light comes through

    float night = 1.0 - smoothstep(-0.2, -0.05, sunDirection.y);
    color += mix(vec3(0.015, 0.018, 0.03), vec3(0.05, 0.055, 0.08), light) * night;
    return vec4(color, density * smoothstep(0.02, 0.25, elevation));
}

// The sky without clouds or stars; marching it costs too much to do for every pixel on screen.
vec4 captureSky(vec3 direction, vec3 sunDirection) {
    float elevation = direction.y;
    // Below the horizon the dome shows a darkened horizon, since terrain covers most of it.
    vec3 skyDirection = normalize(vec3(direction.x, max(elevation, 0.001), direction.z));
    vec3 airLight;
    vec3 skyColor = atmosphere(skyDirection, sunDirection, airLight);
    skyColor *= mix(0.5, 1.0, smoothstep(-0.3, 0.0, elevation));

    // Faint airglow and starlight so night isn't pure black.
    skyColor += mix(vec3(0.015, 0.015, 0.04), vec3(0.005, 0.005, 0.015),
                    smoothstep(0.0, 0.5, elevation));
    const vec3 luminance = vec3(0.2126, 0.7152, 0.0722);
    float airShare = min(dot(airLight, luminance) / dot(skyColor, luminance), 1.0);

    // Under solid cloud the sky is an even grey, brightest overhead, with no sign of the sun.
    float day = smoothstep(-0.12, 0.3, sunDirection.y);
    vec3 grey = vec3(0.92, 0.97, 1.05) * mix(0.012, overcastBrightness, day) *
                mix(0.75, 1.0, smoothstep(0.0, 0.6, elevation)) *
                mix(0.5, 1.0, smoothstep(-0.3, 0.0, elevation));
    return vec4(mix(skyColor, grey, overcast), mix(airShare, 1.0, overcast));
}

void main() {
    vec3 sunDirection = normalize(sunPosition);
    vec3 direction = normalize(worldPosition);
    if (skyOnly) {
        FragColor = captureSky(direction, sunDirection);
        return;
    }

    float elevation = direction.y;
    vec4 captured = textureLod(skyMap, direction, 0.0);
    vec3 skyColor = captured.rgb;

    float night = 1.0 - smoothstep(-0.12, 0.02, sunDirection.y);
    if (night > 0.0 && elevation > 0.0) {
        skyColor += stars(direction) * night * smoothstep(0.0, 0.15, elevation) * (1.0 - overcast);
    }

    if (elevation > 0.0) {
        vec4 clouds = shadeClouds(direction, sunDirection, captured.rgb * captured.a);
        skyColor = mix(skyColor, clouds.rgb, clouds.a);
    }

    FragColor = vec4(skyColor, 1.0);
}
