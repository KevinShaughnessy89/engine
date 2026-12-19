#version 420 core
#include "mist.glsl"
#include "shadows.glsl"
#include "spotLights.glsl"

// Light the air scatters toward the camera, marched through the sun and spot shadow maps.

out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D sceneDepth;
uniform mat3 cameraBasis;   // view space to world space
uniform vec3 cameraPosition;
uniform vec2 tanHalfFov;    // x horizontal, y vertical
uniform float nearPlane;
uniform float farPlane;
uniform vec3 sunDirection;  // toward the sun
uniform vec3 sunColor;
uniform float density;      // share of light scattered per metre
uniform float maxDistance;
uniform int stepCount;
uniform float anisotropy;   // Henyey-Greenstein g for the sun: above 0 favors looking toward it
uniform float spotScattering;
uniform float mistScattering;  // share of what the mist blocks that lights it up instead

const float PI = 3.14159265;

float phaseHG(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5));
}

float interleavedGradientNoise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

float sunLit(vec3 position, float viewDepth) {
    // Passing the light as the normal leaves only the cascade's base bias.
    vec4 coords = shadowCoords(position, sunDirection, sunDirection, viewDepth);
    return coords.w > textureLod(shadowMapArray, coords.xyz, 0.0).r ? 0.0 : 1.0;
}

// One tap of spotShadowVisibility, with no surface to push off from.
float spotLit(SpotLight light, vec3 position) {
    if (light.direction.w < 0.0) return 1.0;
    int layer = int(light.direction.w + 0.5);
    vec4 params = spotShadowParams[layer];
    vec4 clip = spotShadowMatrices[layer] * vec4(position, 1.0);
    if (clip.w <= 0.0 || clip.w >= params.y) return 1.0;
    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
    float stored = textureLod(spotShadowMaps, vec3(uv, float(layer)), 0.0).r;
    float blocker = spotShadowLinearDepth(stored, params.x, params.y);
    return clip.w - params.z * clip.w * 2.0 > blocker ? 0.0 : 1.0;
}

void main() {
    vec3 viewRay = vec3((TexCoords * 2.0 - 1.0) * tanHalfFov, -1.0);
    float rayPerViewDepth = length(viewRay);
    vec3 rayDir = cameraBasis * (viewRay / rayPerViewDepth);

    float ndcDepth = texture(sceneDepth, TexCoords).r * 2.0 - 1.0;
    float sceneViewDepth =
        2.0 * nearPlane * farPlane / (farPlane + nearPlane - ndcDepth * (farPlane - nearPlane));
    float rayLength = min(sceneViewDepth * rayPerViewDepth, maxDistance);

    bool sunUp = sunDirection.y > 0.0;
    float sunPhase = phaseHG(dot(rayDir, sunDirection), anisotropy);
    float jitter = interleavedGradientNoise(gl_FragCoord.xy);

    vec3 scattered = vec3(0.0);
    float transmittance = 1.0;
    for (int i = 0; i < stepCount; ++i) {
        // Steps bunch up near the camera, where the headlamp's beam is.
        float s = (float(i) + jitter) / float(stepCount);
        float t = rayLength * s * s;
        float dt = rayLength * 2.0 * s / float(stepCount);
        vec3 position = cameraPosition + rayDir * t;

        vec3 incoming = vec3(0.0);
        if (sunUp) incoming += sunColor * sunPhase * sunLit(position, t / rayPerViewDepth);
        for (int j = 0; j < spotLightCount; ++j) {
            vec3 toLight;
            vec3 radiance = spotLightRadiance(spotLights[j], position, toLight);
            if (dot(radiance, radiance) <= 0.0) continue;
            incoming += radiance * spotScattering / (4.0 * PI) * spotLit(spotLights[j], position);
        }

        float mist = mistAt(position.y);
        scattered += transmittance * incoming * (density + mist * mistScattering) * dt;
        transmittance *= exp(-(density + mist) * dt);
    }
    FragColor = vec4(scattered, 1.0);
}
