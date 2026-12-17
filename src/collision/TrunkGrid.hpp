#pragma once

#include "common/PairHash.hpp"
#include "components/collision/ShapeData.hpp"
#include "core/PrecompiledHeader.hpp"

struct Trunk {
    glm::vec3 base{0.0f};
    float radius = 0.0f;
    float height = 0.0f;

    // Reaches below the ground, so its rounded end doesn't leave a gap there on slopes.
    CapsuleData capsule() const;
};

// Tree trunks sorted into grid cells, so a body only has to check the few beside it. There are far
// too many trees to make each one an entity.
class TrunkGrid {
   public:
    explicit TrunkGrid(const std::vector<Trunk>& trunks);

    std::vector<Trunk> findNear(const glm::vec3& position, float reach) const;

    // The physics thread reads the grid while the main thread may be replacing it, so each side
    // works with its own reference. Null until the trees are planted.
    static std::shared_ptr<const TrunkGrid> current() { return active.load(); }
    static void replace(const std::vector<Trunk>& trunks) {
        active.store(std::make_shared<const TrunkGrid>(trunks));
    }

   private:
    static constexpr float cellSize = 16.0f;
    static glm::ivec2 cellAt(float x, float z) {
        return glm::ivec2(glm::floor(glm::vec2(x, z) / cellSize));
    }

    std::unordered_map<glm::ivec2, std::vector<Trunk>, PairHash_1> cells;
    float widestRadius = 0.0f;

    inline static std::atomic<std::shared_ptr<const TrunkGrid>> active;
};
