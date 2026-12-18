#pragma once

#include "common/PairHash.hpp"
#include "components/collision/ShapeData.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"

struct Trunk {
    glm::vec3 base{0.0f};
    float radius = 0.0f;
    float height = 0.0f;

    // Its tree species' entity, and this tree's index in that model's allInstances.
    entt::entity tree = entt::null;
    uint32_t instance = 0;

    // Reaches below the ground, so its rounded end doesn't leave a gap there on slopes.
    CapsuleData capsule() const;
};

// Tree trunks sorted into grid cells, so a body only has to check the few beside it. There are far
// too many trees to make each one an entity.
class TrunkGrid {
   public:
    explicit TrunkGrid(const std::vector<Trunk>& trunks);

    std::vector<Trunk> findNear(const glm::vec3& position, float reach) const;

    // Visits every trunk in the cells an X/Z rectangle touches; the caller does the exact test.
    template <typename Visit>
    void forEachInRect(const glm::vec2& min, const glm::vec2& max, Visit&& visit) const {
        glm::dvec2 first = glm::floor(glm::dvec2(min) / double(cellSize));
        glm::dvec2 last = glm::floor(glm::dvec2(max) / double(cellSize));
        double spanned = (last.x - first.x + 1.0) * (last.y - first.y + 1.0);
        // A huge or unbounded rectangle is cheaper to answer by walking the occupied cells.
        if (!(spanned <= double(cells.size()))) {
            for (const auto& [cell, trunks] : cells) {
                if (cell.x < first.x || cell.x > last.x || cell.y < first.y || cell.y > last.y)
                    continue;
                for (const Trunk& trunk : trunks) visit(trunk);
            }
            return;
        }
        for (int z = int(first.y); z <= int(last.y); z++) {
            for (int x = int(first.x); x <= int(last.x); x++) {
                auto cell = cells.find(glm::ivec2(x, z));
                if (cell == cells.end()) continue;
                for (const Trunk& trunk : cell->second) visit(trunk);
            }
        }
    }

    // Visits one species' instances under a rectangle; false, visiting none, if a scan is cheaper.
    template <typename Visit>
    bool forEachInstanceInRect(entt::entity tree, const glm::vec2& min, const glm::vec2& max,
                               Visit&& visit) const {
        const PackedSpecies* packed = find(tree);
        if (!packed) return false;
        glm::dvec2 lastCell(packed->firstCell + packed->cellCount - 1);
        glm::dvec2 first = glm::floor(glm::dvec2(min) / double(cellSize));
        glm::dvec2 last = glm::floor(glm::dvec2(max) / double(cellSize));
        if (glm::any(glm::isnan(first)) || glm::any(glm::isnan(last))) return false;
        first = glm::max(first, glm::dvec2(packed->firstCell));
        last = glm::min(last, lastCell);
        if (first.x > last.x || first.y > last.y) return true;  // no trees of it there

        // Past half its cells, reading the model's instances straight through is faster.
        double spanned = (last.x - first.x + 1.0) * (last.y - first.y + 1.0);
        if (2.0 * spanned > double(packed->cellCount.x) * packed->cellCount.y) return false;

        for (int z = int(first.y); z <= int(last.y); z++) {
            int row = (z - packed->firstCell.y) * packed->cellCount.x - packed->firstCell.x;
            uint32_t begin = packed->cellStart[row + int(first.x)];
            uint32_t end = packed->cellStart[row + int(last.x) + 1];
            for (uint32_t i = begin; i < end; i++) visit(packed->instances[i]);
        }
        return true;
    }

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

    // One species' instance indices packed cell by cell over a dense block of cells.
    struct PackedSpecies {
        entt::entity tree = entt::null;
        glm::ivec2 firstCell{0};
        glm::ivec2 cellCount{0};
        std::vector<uint32_t> cellStart;  // per cell, row by row, plus one: offsets into instances
        std::vector<uint32_t> instances;
    };
    std::vector<PackedSpecies> species;

    const PackedSpecies* find(entt::entity tree) const {
        for (const PackedSpecies& packed : species) {
            if (packed.tree == tree) return &packed;
        }
        return nullptr;
    }

    inline static std::atomic<std::shared_ptr<const TrunkGrid>> active;
};
