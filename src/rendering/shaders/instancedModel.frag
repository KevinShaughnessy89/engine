#version 420 core

#include "pbr.glsl"
#include "shadows.glsl"

out vec4 FragColor;
in vec2 TexCoords;
in vec3 FragPos;
in vec3 Normal;
in vec3 Tangent;
in vec3 Bitangent;
flat in vec3 LeafTint;
flat in float CrownLight;

uniform sampler2D textureDiffuse;
uniform sampler2D textureNormal;
uniform sampler2D textureAlpha;
uniform sampler2D textureRoughness;
uniform bool useNormalMap;
uniform bool useRoughnessMap;
uniform float roughnessFactor;
uniform mat4 view;
uniform vec3 sunPosition;
uniform vec3 viewPos;
uniform vec3 lightColor;
uniform float ambientStrength;
uniform sampler2D ssaoBlurTexture;
uniform float screenWidth;
uniform float screenHeight;
uniform bool useAlphaMap;
uniform bool isAlphaCutout;
uniform int leafCards;  // more than 0 for tree leaves
uniform bool depthOnly;  // records where blended leaves are, without shading them

// Metres of canopy the sun passes freely: shadows come from fewer, larger leaf cards.
const float LEAF_SHADOW_CLEARANCE = 0.4;
const float LEAF_ROUGHNESS = 0.6;
const float LEAF_SPECULAR = 1.0;  // 0 turns the sheen off

void main() {
    vec4 texColor = texture(textureDiffuse, TexCoords);

    float alpha = 1.0;
    if (useAlphaMap) {
        alpha = texture(textureAlpha, TexCoords).r;
        if (depthOnly) {
            if (alpha < 0.3) discard;  // low, since distant leaves blur toward transparent
            FragColor = vec4(0.0);
            return;
        }
        if (alpha < 0.004) discard;  // blends to nothing, so skip lighting it
    } else {
        if (texColor.a < 0.1) {
            discard;
        }
    }

    vec3 N = normalize(Normal);
    vec3 T = normalize(Tangent);
    vec3 B = normalize(Bitangent);
    // Double-sided geometry (e.g. cross-card foliage) needs this regardless of whether a normal
    // map is present, or the backface just reuses the frontface's normal and reads as unlit.
    // Leaf cards carry their whole clump's normal, which is the same from either side.
    if (!gl_FrontFacing && !isAlphaCutout) {
        N = -N;
        B = -B;  // flip bitangent too, which keeps TBN a proper right-handed basis
    }
    vec3 norm = N;
    if (useNormalMap) {
        norm = normalize(mat3(T, B, N) * (texture(textureNormal, TexCoords).rgb * 2.0 - 1.0));
    }

    float roughness = roughnessFactor;
    if (useRoughnessMap) roughness *= texture(textureRoughness, TexCoords).g;
    if (leafCards > 0) roughness = LEAF_ROUGHNESS;
    Surface surface = makeSurface(norm, texColor.rgb * LeafTint, roughness, 0.0);
    wetSurface(surface, 1.0);
    // Leaf cards face every way but stand for a whole clump, so even upright ones catch some.
    float snowHeld = useAlphaMap || isAlphaCutout ? 0.7 * smoothstep(-0.5, 0.8, norm.y)
                                                  : smoothstep(0.3, 0.7, norm.y);
    snowSurface(surface, snowCover * snowHeld);

    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 lightDir = normalize(sunPosition);
    float viewDepth = -(view * vec4(FragPos, 1.0)).z;
    float ssao = texture(ssaoBlurTexture, gl_FragCoord.xy / vec2(screenWidth, screenHeight)).r;

    vec3 result;
    if (isAlphaCutout) {
        // Only tree leaves are tilted card by card; elsewhere a whole clump would shine at once.
        surface.specularScale = leafCards > 0 ? LEAF_SPECULAR : 0.0;
        // One tap rather than nine, since leaves overlap many times over.
        float shadow = shadowTap(shadowCoords(FragPos + LEAF_SHADOW_CLEARANCE * lightDir, lightDir,
                                              lightDir, viewDepth),
                                 vec2(0.0));
        // The shadow map's fewer cards let too much sun into the crown.
        shadow *= mix(0.6, 1.0, CrownLight);
        vec3 sky = texture(irradianceMap, norm).rgb * ambientStrength * ssao * CrownLight;
        // Reflects the blurred sky evenly, since overlapping leaves make skyLight() costly.
        result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                 sky * (surface.albedo + surface.specularScale * surface.F0) +
                 spotLightsTotal(surface, FragPos, viewDir);
    } else {
        float shadow =
            dot(norm, lightDir) > 0.0 ? sunVisibility(FragPos, N, lightDir, viewDepth) : 1.0;
        result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                 skyLight(surface, viewDir) * ambientStrength * ssao +
                 spotLightsTotal(surface, FragPos, viewDir);
    }
    FragColor = vec4(result, alpha);
}
