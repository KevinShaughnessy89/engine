#version 420 core

#include "pbr.glsl"
#include "shadows.glsl"

out vec4 FragColor;

in vec2 TexCoords;
in vec3 FragPos;
in vec3 Normal;
in vec3 Tangent;
in vec3 Bitangent;

uniform vec3 tint;
uniform sampler2D textureDiffuse;
uniform sampler2D textureNormal;
uniform sampler2D textureSpecular;
uniform sampler2D textureRoughness;
uniform sampler2D textureMetallic;
uniform sampler2D textureEmissive;
uniform sampler2D ssaoBlurTexture;

uniform bool useDiffuseMap;
uniform bool useNormalMap;
uniform bool useSpecularMap;
uniform bool useRoughnessMap;
uniform bool useMetallicMap;
uniform bool useEmissiveMap;

uniform float roughnessFactor;
uniform float metalnessFactor;

uniform mat4 view;
uniform vec3 sunPosition;
uniform vec3 viewPos;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform float screenWidth;
uniform float screenHeight;

// Older models have only a specular map. Only bare metal is painted near white in one, so
// brightness splits metal from the rest, and shinier also means smoother.
Surface surfaceFromSpecularMap(vec3 normal, vec3 albedo, vec3 specular) {
    float shine = max(specular.r, max(specular.g, specular.b));
    float metalness = smoothstep(0.6, 0.85, shine);
    Surface surface = makeSurface(normal, albedo, mix(0.85, 0.35, shine), metalness);
    // The color map is too dark to be a metal's color, so half of it comes from the specular map.
    surface.F0 = mix(vec3(0.04), 0.5 * (albedo + specular * specular), metalness);
    return surface;
}

void main() {
    // Without the check, a mesh with no texture shows whichever one was bound last.
    vec4 texColor = useDiffuseMap ? texture(textureDiffuse, TexCoords) : vec4(1.0);
    if (texColor.a < 0.1) {
        discard;
    }
    vec3 albedo = texColor.rgb * tint;

    vec3 N = normalize(Normal);
    vec3 T = normalize(Tangent);
    vec3 B = normalize(Bitangent);
    if (!gl_FrontFacing) {
        N = -N;
        B = -B;
    }

    vec3 norm = N;
    if (useNormalMap) {
        norm = normalize(mat3(T, B, N) * (texture(textureNormal, TexCoords).rgb * 2.0 - 1.0));
    }

    Surface surface;
    if (useSpecularMap && !useRoughnessMap) {
        surface = surfaceFromSpecularMap(norm, albedo, texture(textureSpecular, TexCoords).rgb);
    } else {
        // glTF packs both into one image: roughness in green, metalness in blue.
        float roughness = roughnessFactor;
        float metalness = metalnessFactor;
        if (useRoughnessMap) roughness *= texture(textureRoughness, TexCoords).g;
        if (useMetallicMap) metalness *= texture(textureMetallic, TexCoords).b;
        surface = makeSurface(norm, albedo, roughness, metalness);
    }

    wetSurface(surface, 1.0);

    vec3 viewDir = normalize(viewPos - FragPos);
    float ssao = texture(ssaoBlurTexture, gl_FragCoord.xy / vec2(screenWidth, screenHeight)).r;

    vec3 lightDir = normalize(sunPosition);
    float viewDepth = -(view * vec4(FragPos, 1.0)).z;
    float shadow = sunVisibility(FragPos, N, lightDir, viewDepth);

    vec3 result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                  skyLight(surface, viewDir) * ambientStrength * ssao +
                  spotLightsTotal(surface, FragPos, viewDir, FragPos, N);
    if (useEmissiveMap) result += texture(textureEmissive, TexCoords).rgb;

    FragColor = vec4(result, texColor.a);
}
