#include "rendering/InstanceCulling.hpp"

#include "components/rendering/CloseUpTree.hpp"
#include "components/rendering/TerrainTreeImposter.hpp"
#include "core/Core.hpp"

InstanceBounds::InstanceBounds(InstancedModel& model) {
    glm::vec3 localMin = model.getMinCoordinates();
    glm::vec3 localMax = model.getMaxCoordinates();
    for (int i = 0; i < 3; i++) {
        if (!std::isfinite(localMin[i]) || !std::isfinite(localMax[i])) return;  // never culled
    }
    // Yaw turns the model about its placement, so the horizontal reach is the widest corner's.
    float horizontal = glm::length(glm::max(glm::abs(glm::vec2(localMin.x, localMin.z)),
                                            glm::abs(glm::vec2(localMax.x, localMax.z))));
    float halfHeight = 0.5f * (localMax.y - localMin.y);
    centerHeight = 0.5f * (localMin.y + localMax.y);
    radius = std::sqrt(horizontal * horizontal + halfHeight * halfHeight);
}

entt::entity instanceGridKey(entt::entity entity) {
    if (const auto* imposter = Registry.try_get<TerrainTreeImposter>(entity)) return imposter->tree;
    if (const auto* closeUp = Registry.try_get<CloseUpTree>(entity)) return closeUp->tree;
    return entity;
}
