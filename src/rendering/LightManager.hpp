#pragma once

#include "core/PrecompiledHeader.hpp"
#include "rendering/ShadowMapGenerator.hpp"
#include "rendering/ShadowState.hpp"

// Packs the enabled spot and point lights into one UBO that the lit shaders loop over.
class LightManager {
   public:
    // Must match MAX_SPOT_LIGHTS and the block's binding in pbr.glsl.
    static constexpr int maxSpotLights = 16;  // spot and point lights together
    static constexpr GLuint bindingPoint = 1;

    void init();
    void update();

    // The lights that got a shadow map this frame; entry i is the map's layer i.
    std::span<const ShadowMapGenerator::SpotShadowCaster> shadowCasters() const {
        return shadowCasterList;
    }

   private:
    GLuint spotLightUBO = 0;
    std::vector<ShadowMapGenerator::SpotShadowCaster> shadowCasterList;
};
