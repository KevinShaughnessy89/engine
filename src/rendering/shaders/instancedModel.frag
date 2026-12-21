#version 420 core

#include "pbr.glsl"
#include "shadows.glsl"

out vec4 FragColor;
in vec2 TexCoords;
in vec3 FragPos;
in vec3 Normal;
in vec3 Tangent;
in vec3 Bitangent;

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
uniform bool depthOnly;  // records where blended leaves are, without shading them

// Metres of canopy the sun passes freely: shadows come from fewer, larger leaf cards.
const float LEAF_SHADOW_CLEARANCE = 0.4;
// Sunlight leaving a leaf's far side: how much, and the yellow-green it picks up on the way through.
const float LEAF_GLOW = 0.6;
const vec3 LEAF_GLOW_TINT = vec3(1.1, 1.2, 0.4);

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
    Surface surface = makeSurface(norm, texColor.rgb, roughness, 0.0);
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
        // A leaf card stands in for many leaves facing different ways, but shares one normal, so a
        // reflection would light up the whole card at once. imposterModel.frag omits it too.
        float facing = dot(norm, lightDir);
        // One tap rather than nine, since leaves overlap many times over.
        float shadow = shadowTap(shadowCoords(FragPos + LEAF_SHADOW_CLEARANCE * lightDir, lightDir,
                                              lightDir, viewDepth),
                                 vec2(0.0));
        // Strongest when looking toward the sun, with a little on any leaf lit from behind.
        float towardSun = pow(max(dot(-viewDir, lightDir), 0.0), 4.0);
        float glow = LEAF_GLOW * (0.7 * towardSun + 0.3 * max(-facing, 0.0));
        glow *= 1.0 - snowCover * snowHeld;
        vec3 sun = lightColor * shadow * (max(facing, 0.0) + glow * LEAF_GLOW_TINT) / PI;
        vec3 sky = texture(irradianceMap, norm).rgb * ambientStrength * ssao;
        // No sheen for the same reason as the sun above.
        Surface leaf = surface;
        leaf.specularScale = 0.0;
        result = surface.albedo * (sun + sky) + spotLightsTotal(leaf, FragPos, viewDir);
    } else {
        float shadow =
            dot(norm, lightDir) > 0.0 ? sunVisibility(FragPos, N, lightDir, viewDepth) : 1.0;
        result = sunLight(surface, viewDir, lightDir, lightColor) * shadow +
                 skyLight(surface, viewDir) * ambientStrength * ssao +
                 spotLightsTotal(surface, FragPos, viewDir);
    }
    FragColor = vec4(result, alpha);
}
