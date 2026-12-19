#version 420 core
#include "mist.glsl"

out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D sceneTex;
uniform sampler2D bloomBlur;  // blurred bright light in rgb, blurred sun mask in alpha
uniform sampler2D volumetricTex;  // light scattered by the air, at quarter size
uniform float volumetricStrength;
uniform vec3 sunGlowColor;
uniform float bloomStrength;
uniform sampler2D sceneDepth;
uniform samplerCube skyMap;   // the sky without clouds or stars
uniform mat3 cameraBasis;     // view space to world space
uniform vec3 cameraPosition;
uniform vec2 tanHalfFov;      // x horizontal, y vertical
uniform float nearPlane;
uniform float farPlane;
uniform bool fogEnabled;
uniform float fogVisibility;  // metres at which 2% of a surface's own color is left
uniform float time;

const int TONEMAP_ACES = 0;
const int TONEMAP_PBR_NEUTRAL = 1;
const int toneMapper = TONEMAP_PBR_NEUTRAL;

float exposure = 1.5;
float vignetteStrength = 0.5;
float aberrationAmount = 0.0003;
float saturation = 1.0;     // 1.0 = unchanged, <1 desaturate, >1 boost
float contrastGamma = 1.0;  // 1.0 = unchanged
float grainStrength = 0.02;

vec3 ACESFilm(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// Khronos PBR Neutral: leaves colors below about 0.8 as they are, then rolls the top off toward
// white, so base colors stay true instead of being tinted by the curve.
vec3 PBRNeutral(vec3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;

    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;

    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;

    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return mix(color, newPeak * vec3(1.0), g);
}

vec3 toneMap(vec3 color) {
    return toneMapper == TONEMAP_PBR_NEUTRAL ? PBRNeutral(color) : ACESFilm(color);
}

// Light that bleeds from bright surfaces, plus the sun's tinted glow.
vec3 bloomAt(vec2 uv) {
    vec4 bloom = texture(bloomBlur, uv);
    return bloom.rgb * bloomStrength + bloom.a * sunGlowColor;
}

// Fades distant surfaces into the sky behind them, and anything behind mist into the horizon.
vec3 applyFog(vec3 color, vec2 uv) {
    float depth = texture(sceneDepth, uv).r;
    bool isSky = depth >= 1.0;
    bool hazy = fogEnabled && !isSky;  // the sky already includes the haze in front of it
    if (!hazy && mistDensity <= 0.0) return color;

    float viewDepth = 2.0 * nearPlane * farPlane /
                      (farPlane + nearPlane - (depth * 2.0 - 1.0) * (farPlane - nearPlane));
    vec3 viewRay = vec3((uv * 2.0 - 1.0) * tanHalfFov, -1.0);
    float rayLength = viewDepth * length(viewRay);
    vec3 direction = normalize(cameraBasis * viewRay);
    float opticalDepth = mistAlongRay(cameraPosition, direction, rayLength);
    float relativeDistance = rayLength / fogVisibility;
    // Squared, which keeps nearby things clear.
    if (hazy) opticalDepth += 3.912 * relativeDistance * relativeDistance;
    float remaining = exp(-opticalDepth);

    // The sky map darkens below the horizon, so rays toward the ground take the horizon's color.
    direction.y = max(direction.y, 0.01);
    return mix(textureLod(skyMap, direction, 0.0).rgb, color, remaining);
}

void main() {
    vec2 uv = TexCoords;

    // 1. Chromatic aberration - re-sample scene+bloom per channel at offset UVs
    vec3 hdrColor;
    hdrColor.r = texture(sceneTex, uv + vec2(aberrationAmount, 0.0)).r;
    hdrColor.g = texture(sceneTex, uv).g;
    hdrColor.b = texture(sceneTex, uv - vec2(aberrationAmount, 0.0)).b;
    hdrColor = applyFog(hdrColor, uv);
    hdrColor.r += bloomAt(uv + vec2(aberrationAmount, 0.0)).r;
    hdrColor.g += bloomAt(uv).g;
    hdrColor.b += bloomAt(uv - vec2(aberrationAmount, 0.0)).b;
    hdrColor += texture(volumetricTex, uv).rgb * volumetricStrength;

    // 2. Vignette - darken edges
    float vignette = 1.0 - dot(uv - 0.5, uv - 0.5) * vignetteStrength;
    hdrColor *= vignette;

    // 3. Tone map (HDR -> LDR)
    vec3 color = toneMap(hdrColor * exposure);

    // // 4. Contrast + saturation - operates on the now-LDR color
    // color = mix(vec3(dot(color, vec3(0.299, 0.587, 0.114))), color, saturation);
    // color = pow(color, vec3(contrastGamma));

    // 5. Film grain - additive noise, applied last
    // float grain =
    //     (fract(sin(dot(uv + time, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) * grainStrength;
    // color += grain;

    FragColor = vec4(color, 1.0);
}
