#include "TrunkGrid.hpp"

CapsuleData Trunk::capsule() const {
    constexpr float buried = 1.0f;
    CapsuleData capsule;
    capsule.radius = radius;
    capsule.height = height + buried;
    capsule.currentCenter = base + glm::vec3(0.0f, 0.5f * (height - buried), 0.0f);
    return capsule;
}

TrunkGrid::TrunkGrid(const std::vector<Trunk>& trunks) {
    for (const Trunk& trunk : trunks) {
        cells[cellAt(trunk.base.x, trunk.base.z)].push_back(trunk);
        widestRadius = std::max(widestRadius, trunk.radius);
    }
}

std::vector<Trunk> TrunkGrid::findNear(const glm::vec3& position, float reach) const {
    std::vector<Trunk> found;
    float searchRadius = reach + widestRadius;
    glm::ivec2 first = cellAt(position.x - searchRadius, position.z - searchRadius);
    glm::ivec2 last = cellAt(position.x + searchRadius, position.z + searchRadius);
    for (int z = first.y; z <= last.y; z++) {
        for (int x = first.x; x <= last.x; x++) {
            auto cell = cells.find(glm::ivec2(x, z));
            if (cell == cells.end()) continue;
            for (const Trunk& trunk : cell->second) {
                float limit = reach + trunk.radius;
                glm::vec2 offset(position.x - trunk.base.x, position.z - trunk.base.z);
                if (glm::dot(offset, offset) < limit * limit) found.push_back(trunk);
            }
        }
    }
    return found;
}
