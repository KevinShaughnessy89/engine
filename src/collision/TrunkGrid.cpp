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
        if (trunk.radius <= 0.0f) continue;  // ferns and the like only need culling
        cells[cellAt(trunk.base.x, trunk.base.z)].push_back(trunk);
        widestRadius = std::max(widestRadius, trunk.radius);
    }

    // Each species' bounds in cells, then a counting sort of its instances into them.
    auto speciesOf = [&](entt::entity tree) -> PackedSpecies* {
        for (PackedSpecies& packed : species) {
            if (packed.tree == tree) return &packed;
        }
        return nullptr;
    };
    for (const Trunk& trunk : trunks) {
        if (trunk.tree == entt::null) continue;
        glm::ivec2 cell = cellAt(trunk.base.x, trunk.base.z);
        PackedSpecies* packed = speciesOf(trunk.tree);
        if (!packed) {
            species.push_back({trunk.tree, cell, glm::ivec2(1), {}, {}});
            continue;
        }
        glm::ivec2 last = glm::max(packed->firstCell + packed->cellCount - 1, cell);
        packed->firstCell = glm::min(packed->firstCell, cell);
        packed->cellCount = last - packed->firstCell + 1;
    }
    for (PackedSpecies& packed : species) {
        packed.cellStart.assign(size_t(packed.cellCount.x) * packed.cellCount.y + 1, 0);
    }
    auto cellIndex = [](const PackedSpecies& packed, const Trunk& trunk) {
        glm::ivec2 cell = cellAt(trunk.base.x, trunk.base.z) - packed.firstCell;
        return size_t(cell.y) * packed.cellCount.x + cell.x;
    };
    for (const Trunk& trunk : trunks) {
        if (trunk.tree == entt::null) continue;
        PackedSpecies& packed = *speciesOf(trunk.tree);
        packed.cellStart[cellIndex(packed, trunk) + 1]++;
    }
    for (PackedSpecies& packed : species) {
        for (size_t i = 1; i < packed.cellStart.size(); i++)
            packed.cellStart[i] += packed.cellStart[i - 1];
        packed.instances.resize(packed.cellStart.back());
    }
    // Trunks arrive in instance order, so each cell's indices come out ascending.
    std::vector<std::vector<uint32_t>> filled(species.size());
    for (size_t s = 0; s < species.size(); s++) {
        filled[s].assign(species[s].cellStart.begin(), species[s].cellStart.end() - 1);
    }
    for (const Trunk& trunk : trunks) {
        if (trunk.tree == entt::null) continue;
        PackedSpecies* packed = speciesOf(trunk.tree);
        size_t s = size_t(packed - species.data());
        packed->instances[filled[s][cellIndex(*packed, trunk)]++] = trunk.instance;
    }
}

std::vector<Trunk> TrunkGrid::findNear(const glm::vec3& position, float reach) const {
    std::vector<Trunk> found;
    float searchRadius = reach + widestRadius;
    glm::vec2 center(position.x, position.z);
    forEachInRect(center - searchRadius, center + searchRadius, [&](const Trunk& trunk) {
        float limit = reach + trunk.radius;
        glm::vec2 offset(position.x - trunk.base.x, position.z - trunk.base.z);
        if (glm::dot(offset, offset) < limit * limit) found.push_back(trunk);
    });
    return found;
}
