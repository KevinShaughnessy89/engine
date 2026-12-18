#pragma once

struct CascadeData {
    static constexpr int maxCascades = 8;  // must match shadows.glsl
    glm::mat4 lightSpaceMatrices[maxCascades];
    // Packed four to a vec4, since std140 would pad a float array to 16 bytes per element.
    glm::vec4 cascadeSplits[maxCascades / 4] = {};
    // Depth-compare bias per cascade, in the shadow map's [0,1] depth units.
    glm::vec4 cascadeBiases[maxCascades / 4] = {};
};

// The shadow maps of the spot lights that cast them, one array layer each.
struct SpotShadowData {
    static constexpr int maxShadows = 4;  // must match MAX_SPOT_SHADOWS in spotLights.glsl
    glm::mat4 matrices[maxShadows];       // world space to the light's clip space
    glm::vec4 params[maxShadows] = {};    // x near, y far, z world width of a texel at 1 m depth
};

namespace ShadowState {
inline CascadeData cascadeData;
inline GLuint shadowMapFBO;
inline int shadowMapSize = 2048;
inline float shadowNearPlane = 1.0f;
inline float shadowFarPlane = 600.0f;  // where the near cascades end
inline float distantShadowEnd = 4000.0f;  // where the last cascade ends
// Mutable at runtime via the debug panel's Shadow tab, up to CascadeData::maxCascades.
inline int shadowCascadeCount = 4;
inline GLuint shadowTextureArray;
inline GLuint cascadeUBO;
// Fixed unit well past any per-entity material sampler count, so it never collides with
// TextureState::firstFreeTextureID's per-entity counter. Global texture units (shadow map,
// irradiance map, SSAO blur, ...) start at 20 by convention to leave headroom as per-entity
// material texture counts grow -- see SceneState::irradianceMapTextureUnit and
// OcclusionMapGenerator::ssaoBlurTextureUnit for the rest of the block.
inline constexpr int shadowMapTextureUnit = 20;

inline int spotShadowMapSize = 1024;
inline float spotShadowNearPlane = 0.25f;
inline float spotShadowMaxRange = 35.0f;  // shadows stop here, however far the light reaches
inline GLuint spotShadowFBO = 0;
inline GLuint spotShadowTextureArray = 0;
inline GLuint spotShadowUBO = 0;
inline constexpr int spotShadowTextureUnit = 26;      // must match the sampler's binding in spotLights.glsl
inline constexpr GLuint spotShadowBindingPoint = 2;   // must match the SpotShadows block's binding
}  // namespace ShadowState
