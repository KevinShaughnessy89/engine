#pragma once
#include <span>

#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

namespace ShadowMapGenerator {
inline std::vector<glm::mat4> lightSpaceMatrices;
inline std::vector<glm::mat4> lightProjections;

void init();
void renderShadowPass();
void computeLightSpaceMatrices();
// Clamps to [1, maxCascades], then frees and rebuilds the shadow
// depth texture array/FBO/UBO at the new depth. No-op if count doesn't change.
void setCascadeCount(int count);

void initializeShadowMap();

// A spot light that wants a shadow this frame. Any light that fits this can be given one.
struct SpotShadowCaster {
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
    float outerAngle = 0.5f;  // half-angle of the cone, in radians
    float range = 10.0f;
    entt::entity ignored = entt::null;  // never blocks this light, e.g. the character wearing it
};

void initSpotShadows();
// Redraws one shadow map per caster, in order, so caster i is layer i. Extras past
// SpotShadowData::maxShadows are dropped.
void renderSpotShadows(std::span<const SpotShadowCaster> casters);
}  // namespace ShadowMapGenerator
