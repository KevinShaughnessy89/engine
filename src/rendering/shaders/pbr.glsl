// Shared PBR lighting. Every lit surface gets four terms: diffuse and specular, each from the sun
// and from the sky. Include after #version.

#include "spotLights.glsl"
#include "weather.glsl"

const float PI = 3.14159265359;

uniform samplerCube irradianceMap;  // sky light summed over the hemisphere around each direction
uniform samplerCube prefilterMap;   // sky reflections, blurrier at each mip for rougher surfaces
uniform sampler2D brdfLUT;          // reflection strength by view angle and roughness

const float PREFILTER_LAST_MIP = 4.0;  // must match ImageBasedLighting::prefilterMipCount - 1

struct Surface {
    vec3 normal;
    vec3 albedo;
    vec3
        F0;  // color reflected head-on: about 0.04 for non-metals, the metal's own color for metals
    float roughness;
    float metalness;
    float specularScale;  // below 1 for rough ground, whose own bumps hide most of its sheen
};

Surface makeSurface(vec3 normal, vec3 albedo, float roughness, float metalness) {
    return Surface(normal, albedo, mix(vec3(0.04), albedo, metalness), clamp(roughness, 0.05, 1.0),
                   metalness, 1.0);
}

// Water soaks in and fills the pores: darker and smoother, most of all where rain can land.
void wetSurface(inout Surface s, float exposed) {
    float soak = exposed * wetness * smoothstep(-0.4, 0.4, s.normal.y);
    s.albedo *= mix(1.0, WET_DARKENING, soak * (1.0 - s.metalness));
    s.roughness *= mix(1.0, 0.5, soak);
    s.roughness = max(s.roughness, 0.05);
}

void snowSurface(inout Surface s, float amount) {
    s.albedo = mix(s.albedo, SNOW_ALBEDO, amount);
    s.F0 = mix(s.F0, vec3(0.04), amount);
    s.roughness = mix(s.roughness, 0.9, amount);
    s.metalness *= 1.0 - amount;
}

// How many microfacets face the half vector (GGX).
float D_GGX(float NdotH, float roughness) {
    float a2 = roughness * roughness * roughness * roughness;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * denom * denom);
}

// How much the microfacets shadow and hide each other.
float G_Smith(float NdotV, float NdotL, float roughness) {
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    return NdotV / (NdotV * (1.0 - k) + k) * NdotL / (NdotL * (1.0 - k) + k);
}

// Everything reflects more at grazing angles.
vec3 F_Schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// The same for sky light, which has no single half vector: rough surfaces gain less at the edges.
vec3 F_SchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 sunLight(Surface s, vec3 viewDir, vec3 lightDir, vec3 radiance) {
    float NdotL = max(dot(s.normal, lightDir), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);
    float NdotV = max(dot(s.normal, viewDir), 1e-4);
    vec3 H = normalize(viewDir + lightDir);

    vec3 F = s.specularScale * F_Schlick(max(dot(H, viewDir), 0.0), s.F0);
    float D = D_GGX(max(dot(s.normal, H), 0.0), s.roughness);
    float G = G_Smith(NdotV, NdotL, s.roughness);
    vec3 specular = D * G * F / (4.0 * NdotV * NdotL);

    // Light that reflects can't also scatter, and metals absorb whatever enters them.
    vec3 diffuse = (1.0 - F) * (1.0 - s.metalness) * s.albedo / PI;
    return (diffuse + specular) * radiance * NdotL;
}

// Every spot light in the scene, lit the same way as the sun. The shadow lookup takes the surface
// as the depth pass drew it (smooth position, geometric normal), not the bump-mapped one.
vec3 spotLightsTotal(Surface s, vec3 fragPos, vec3 viewDir, vec3 shadowPos, vec3 shadowNormal) {
    vec3 total = vec3(0.0);
    for (int i = 0; i < spotLightCount; i++) {
        vec3 lightDir;
        vec3 radiance = spotLightRadiance(spotLights[i], fragPos, lightDir);
        if (dot(radiance, radiance) <= 0.0) continue;
        float visibility = spotShadowVisibility(spotLights[i], shadowPos, shadowNormal);
        radiance *= visibility;
        total += sunLight(s, viewDir, lightDir, radiance);
    }
    return total;
}

vec3 spotLightsTotal(Surface s, vec3 fragPos, vec3 viewDir) {
    return spotLightsTotal(s, fragPos, viewDir, fragPos, s.normal);
}

vec3 skyLight(Surface s, vec3 viewDir) {
    float NdotV = max(dot(s.normal, viewDir), 0.0);
    vec3 F = s.specularScale * F_SchlickRoughness(NdotV, s.F0, s.roughness);
    vec3 diffuse =
        (1.0 - F) * (1.0 - s.metalness) * s.albedo * texture(irradianceMap, s.normal).rgb;

    // Epic's split sum: the blurred sky and the surface's response are precomputed separately.
    vec3 reflected =
        textureLod(prefilterMap, reflect(-viewDir, s.normal), s.roughness * PREFILTER_LAST_MIP).rgb;
    vec2 response = texture(brdfLUT, vec2(NdotV, s.roughness)).rg;
    return diffuse + s.specularScale * reflected * (s.F0 * response.x + response.y);
}
