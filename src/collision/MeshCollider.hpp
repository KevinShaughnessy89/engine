#pragma once

#include <shared_mutex>

#include "core/PrecompiledHeader.hpp"

class Model;

// Collides an upright capsule with a model's own triangles, so a building's doorways stay open and
// its floors and stairs can be walked on. Both sides of a triangle are solid.
// Only the main thread changes the colliders, so only other threads need the mutex to read them.
class MeshCollider {
   public:
    static constexpr float stepHeight = 0.35f;     // m a body walks up or down without jumping
    static constexpr float walkableNormalY = 0.64f;  // floors tilt up to about 50 degrees

    struct Move {
        glm::vec3 position{0.0f};  // of the feet
        bool isStanding = false;   // on one of the triangles
        bool hitCeiling = false;
    };

    inline static std::shared_mutex mutex;

    // World-space corners, three to a triangle.
    explicit MeshCollider(const std::vector<glm::vec3>& corners);

    // Both return the collider's index, which stays good until clear().
    static size_t add(const Model& model, const glm::mat4& transform);
    static size_t add(MeshCollider collider) {
        std::unique_lock lock(mutex);
        colliders.push_back(std::move(collider));
        return colliders.size() - 1;
    }
    // For things that stop being in the way, like an open door.
    static void setSolid(size_t index, bool solid) {
        std::unique_lock lock(mutex);
        colliders[index].isSolid = solid;
    }
    static void clear() {
        std::unique_lock lock(mutex);
        colliders.clear();
    }

    // Walks a body from one place toward another, sliding along whatever is in the way.
    static Move slide(const glm::vec3& from, const glm::vec3& to, float radius, float height,
                      bool isGrounded);

    // The highest floor at a spot, between two heights; false if there is none.
    static bool findFloor(const glm::vec3& spot, float lowest, float highest, float& floor);

    // The point a ball sinks deepest into; false if it touches nothing.
    static bool findDeepest(const glm::vec3& center, float radius, glm::vec3& point);

   private:
    using Corners = std::array<glm::vec3, 3>;

    std::vector<Corners> triangles;
    bool isSolid = true;
    glm::vec3 boundsMin{std::numeric_limits<float>::max()};
    glm::vec3 boundsMax{std::numeric_limits<float>::lowest()};

    // Square columns over the ground; a triangle is listed in each one its bounds touch.
    float cellSize = 1.0f;
    glm::ivec2 cellCount{0};
    std::vector<std::vector<uint32_t>> cells;

    inline static std::vector<MeshCollider> colliders;

    // Visits triangles that may touch the box, some of them more than once.
    template <typename Visit>
    void forEachNear(const glm::vec3& min, const glm::vec3& max, Visit&& visit) const {
        if (glm::any(glm::lessThan(max, boundsMin)) || glm::any(glm::greaterThan(min, boundsMax)))
            return;
        const glm::vec2 origin(boundsMin.x, boundsMin.z);
        const glm::ivec2 first = glm::clamp(
            glm::ivec2((glm::vec2(min.x, min.z) - origin) / cellSize), glm::ivec2(0), cellCount - 1);
        const glm::ivec2 last = glm::clamp(
            glm::ivec2((glm::vec2(max.x, max.z) - origin) / cellSize), glm::ivec2(0), cellCount - 1);
        for (int z = first.y; z <= last.y; z++) {
            for (int x = first.x; x <= last.x; x++) {
                for (uint32_t index : cells[z * cellCount.x + x]) {
                    const auto& [a, b, c] = triangles[index];
                    if (glm::any(glm::lessThan(max, glm::min(a, glm::min(b, c)))) ||
                        glm::any(glm::greaterThan(min, glm::max(a, glm::max(b, c)))))
                        continue;
                    visit(triangles[index]);
                }
            }
        }
    }
};
