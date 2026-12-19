#version 420 core

#include "spotLights.glsl"
#include "waterWaves.glsl"
#include "weather.glsl"

out vec4 FragColor;

in vec3 worldPos;
in vec3 viewSpacePos;
in vec2 basePos;
in float shoreScale;

uniform mat4 view;
uniform mat4 projection;
uniform vec3 viewPos;
uniform float seaLevel;
uniform vec3 sunPosition;
uniform vec3 lightColor;
uniform vec3 topColor;
uniform vec3 horizonColor;
uniform vec3 bottomColor;

uniform sampler2D sceneColor;  // everything drawn before the water
uniform sampler2D sceneDepth;

uniform float clarity;  // metres of water you can see through
uniform float foamAmount;
uniform bool screenReflections;

float hash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// Smooth value noise: value in x, slope in yz.
vec3 noised(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 s = f * f * (3.0 - 2.0 * f);
    vec2 ds = 6.0 * f * (1.0 - f);
    float a = hash(i);
    float b = hash(i + vec2(1.0, 0.0));
    float c = hash(i + vec2(0.0, 1.0));
    float d = hash(i + vec2(1.0, 1.0));
    return vec3(mix(mix(a, b, s.x), mix(c, d, s.x), s.y),
                ds * vec2(mix(b - a, d - c, s.y), mix(c - a, d - b, s.x)));
}

// Small ripples on top of the swell, each faded out before it can shimmer.
vec2 ripples(vec2 p, float viewDistance) {
    const vec4 layers[4] = vec4[](vec4(0.9, 0.35, 0.25, 0.05), vec4(2.3, -0.5, 0.6, 0.07),
                                  vec4(6.1, 0.9, -0.7, 0.08), vec4(23.0, -1.4, -1.0, 0.07));
    vec2 slope = vec2(0.0);
    for (int i = 0; i < 4; i++) {
        float size = layers[i].x;
        float fade = 1.0 - smoothstep(60.0 * size, 220.0 * size, viewDistance);
        slope += noised((p + layers[i].yz * time) / size).yz * layers[i].w * fade;
    }
    return slope;
}

// The sky colors are for clear weather; clouds turn them grey.
vec3 clouded(vec3 color) {
    float brightness = dot(color, vec3(0.2126, 0.7152, 0.0722));
    return mix(color, 0.65 * brightness * vec3(0.92, 0.97, 1.05), overcast);
}

vec3 skyColor(vec3 direction, vec3 sun) {
    float t = clamp(direction.y, 0.0, 1.0);
    vec3 sky = t < 0.3 ? mix(bottomColor, horizonColor, t / 0.3)
                       : mix(horizonColor, topColor, (t - 0.3) / 0.7);
    return clouded(sky) +
           pow(max(dot(direction, sun), 0.0), 100.0) * vec3(1.0, 0.6, 0.3) * (1.0 - overcast);
}

// Distance along the view axis of a stored depth value.
float linearDepth(float depth) {
    return projection[3][2] / (depth * 2.0 - 1.0 + projection[2][2]);
}

vec2 toScreen(vec3 p) {
    vec4 clip = projection * vec4(p, 1.0);
    return clip.xy / clip.w * 0.5 + 0.5;
}

// Marches the reflected ray through the depth copy; alpha is how far to trust the hit.
vec4 traceReflection(vec3 origin, vec3 direction) {
    float stepSize = 1.0;
    float travelled = stepSize * hash(gl_FragCoord.xy);
    for (int i = 0; i < 40; i++) {
        travelled += stepSize;
        vec3 p = origin + direction * travelled;
        if (p.z > -1.0) break;
        vec2 uv = toScreen(p);
        // Rays may stray a little past the sides, where the edge column stands in for them.
        if (uv.y < 0.0 || uv.y > 1.0 || abs(uv.x - 0.5) > 0.65) break;

        float depth = textureLod(sceneDepth, uv, 0.0).r;
        float behind = -p.z - linearDepth(depth);
        if (depth < 1.0 && behind > 0.0 && behind < stepSize * 1.5 + 2.0) {
            float low = travelled - stepSize;
            float high = travelled;
            for (int j = 0; j < 6; j++) {
                float middle = 0.5 * (low + high);
                vec3 q = origin + direction * middle;
                if (-q.z > linearDepth(textureLod(sceneDepth, toScreen(q), 0.0).r)) high = middle;
                else low = middle;
            }
            uv = toScreen(origin + direction * high);
            float sides = 1.0 - smoothstep(0.53, 0.65, abs(uv.x - 0.5));
            float ends = smoothstep(0.0, 0.03, uv.y) * (1.0 - smoothstep(0.97, 1.0, uv.y));
            return vec4(textureLod(sceneColor, uv, 0.0).rgb, sides * ends);
        }
        stepSize *= 1.22;
    }
    return vec4(0.0);
}

// Wobbling bright net that the waves focus onto the bed.
float caustics(vec2 p) {
    float a = noised(p * 0.45 + vec2(time * 0.35, time * 0.2)).x;
    float b = noised(p * 0.62 - vec2(time * 0.25, time * 0.4)).x;
    return pow(1.0 - abs(a - b), 12.0);
}

// A GGX highlight of a light in direction L; a2 is roughness to the fourth.
float glitter(vec3 L, vec3 N, vec3 V, float a2) {
    vec3 H = normalize(L + V);
    float nh = max(dot(N, H), 0.0);
    float spread = nh * nh * (a2 - 1.0) + 1.0;
    float lobe = a2 / (3.14159 * spread * spread);
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(V, H), 0.0), 5.0);
    return min(lobe * fresnel * 0.25, 20.0);
}

void main() {
    vec3 toCamera = viewPos - worldPos;
    float viewDistance = length(toCamera);
    vec3 V = toCamera / viewDistance;
    vec3 sun = normalize(sunPosition);
    float sunUp = smoothstep(-0.05, 0.15, sun.y);

    vec3 swellNormal;
    float crest;
    float swellFade = 1.0 - smoothstep(500.0, 2500.0, viewDistance);
    gerstner(basePos, shoreScale * swellFade, swellNormal, crest);
    vec2 slope = ripples(worldPos.xz, viewDistance);
    if (rainAmount > 0.0 && viewDistance < 50.0) {
        slope += rainRipples(worldPos.xz) * (1.0 - smoothstep(15.0, 50.0, viewDistance));
    }
    vec3 N = normalize(swellNormal + vec3(-slope.x, 0.0, -slope.y));

    bool below = viewPos.y < seaLevel;
    if (below) N = -N;

    vec2 screenUV = gl_FragCoord.xy / vec2(textureSize(sceneColor, 0));
    float surfaceDepth = -viewSpacePos.z;
    float bedDepth = linearDepth(textureLod(sceneDepth, screenUV, 0.0).r);

    // Bend the view through the surface, unless that would pick up something in front of the water.
    vec3 viewNormal = mat3(view) * N;
    vec3 flatNormal = mat3(view) * vec3(0.0, below ? -1.0 : 1.0, 0.0);
    float shallow = clamp((bedDepth - surfaceDepth) * 0.25, 0.0, 1.0);
    vec2 bentUV = screenUV + (viewNormal.xy - flatNormal.xy) * 0.12 * shallow;
    float bentDepth = linearDepth(textureLod(sceneDepth, bentUV, 0.0).r);
    if (bentDepth < surfaceDepth) {
        bentUV = screenUV;
        bentDepth = bedDepth;
    }
    vec3 behind = textureLod(sceneColor, bentUV, 0.0).rgb;

    // Where the bed seen through this pixel is, along the same ray.
    float stretch = bentDepth / surfaceDepth;
    vec3 bedPos = viewPos - toCamera * stretch;
    float waterPath = max(viewDistance * (stretch - 1.0), 0.0);
    float waterDepth = max(worldPos.y - bedPos.y, 0.0);

    vec3 sunLight = lightColor * sunUp / 3.14159;
    vec3 ambient = clouded(topColor * 0.5 + horizonColor * 0.2);
    vec3 scatterColor = vec3(0.008, 0.09, 0.11) * (sunLight * max(sun.y, 0.0) + ambient);

    // Red dies first, then green, so deep water turns blue.
    vec3 transmit = exp(-vec3(3.0, 1.1, 0.8) * waterPath / clarity);
    float net = caustics(bedPos.xz + sun.xz * waterDepth) * exp(-waterDepth / 7.0) *
                smoothstep(0.1, 1.0, waterDepth);
    behind *= 1.0 + net * 2.5 * sunUp;
    vec3 refracted = behind * transmit + scatterColor * (1.0 - transmit);

    vec3 reflectDir = reflect(-V, N);
    float cosine = clamp(dot(N, V), 0.0, 1.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - cosine, 5.0);

    vec3 color;
    if (below) {
        // Snell's window: outside it the underside is a mirror of the deep.
        vec3 out_ = refract(-V, N, 1.333);
        vec3 above = dot(out_, out_) > 0.0 ? skyColor(out_, sun) : scatterColor;
        color = mix(above, scatterColor, dot(out_, out_) > 0.0 ? fresnel : 1.0);
        vec3 fog = exp(-vec3(3.0, 1.1, 0.8) * viewDistance / clarity);
        color = color * fog + scatterColor * (1.0 - fog);
        FragColor = vec4(color, 1.0);
        return;
    }

    reflectDir.y = max(reflectDir.y, 0.02);
    reflectDir = normalize(reflectDir);
    vec3 reflected = skyColor(reflectDir, sun);
    if (screenReflections) {
        vec4 hit = traceReflection(viewSpacePos, normalize(mat3(view) * reflectDir));
        reflected = mix(reflected, hit.rgb, hit.a);
    }

    // Light coming through the backs of the crests when looking toward the sun.
    float through = pow(max(dot(V, -normalize(vec3(sun.x, 0.0, sun.z) + 0.0001)), 0.0), 4.0) *
                    smoothstep(0.0, 0.8, crest) * swellFade;
    refracted += vec3(0.02, 0.25, 0.18) * through * sunLight;

    color = mix(refracted, reflected, fresnel);

    // Sun glitter: a GGX lobe that widens with distance, where the ripples can't be resolved.
    float roughness = mix(0.06, 0.3, smoothstep(50.0, 3000.0, viewDistance));
    float a2 = pow(roughness, 4.0);
    color += lightColor * sunUp * glitter(sun, N, V, a2);

    // The spot lights glitter on the surface the same way.
    for (int i = 0; i < spotLightCount; i++) {
        vec3 lampDir;
        vec3 radiance = spotLightRadiance(spotLights[i], worldPos, lampDir);
        color += radiance * glitter(lampDir, N, V, a2) * max(dot(N, lampDir), 0.0);
    }

    // Foam: surf rolling up the shallows, and whitecaps on the highest crests.
    float grain = noised(worldPos.xz * 1.7 + time * 0.4).x * 0.6 +
                  noised(worldPos.xz * 0.43 - time * 0.2).x * 0.4;
    float surfZone = 1.0 - smoothstep(0.0, 2.5, waterDepth);
    float surf = smoothstep(0.55, 0.95, sin(waterDepth * 5.0 - time * 1.8 + grain * 4.0));
    float lace = 1.0 - smoothstep(0.0, 0.35, waterDepth);
    float caps = smoothstep(0.45, 0.8, crest) * smoothstep(0.5, 1.5, waveHeight) * swellFade;
    float foam = clamp((surf * surfZone + lace + caps) * smoothstep(0.3, 0.7, grain) * foamAmount,
                       0.0, 1.0);
    vec3 foamColor = vec3(0.8) * (sunLight * max(sun.y, 0.0) + ambient +
                                  spotLightsLambert(N, worldPos));
    color = mix(color, foamColor, foam);

    // Melt into the shore instead of cutting a hard line.
    color = mix(behind, color, smoothstep(0.0, 0.25, waterDepth));
    FragColor = vec4(color, 1.0);
}
