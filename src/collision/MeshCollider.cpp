#include "collision/MeshCollider.hpp"

#include <tracy/Tracy.hpp>

#include "rendering/Mesh.hpp"
#include "rendering/Model.hpp"

namespace {
// The point of a triangle nearest to p, from Ericson's Real-Time Collision Detection.
glm::vec3 closestOnTriangle(const glm::vec3& p, const std::array<glm::vec3, 3>& corners) {
    const auto& [a, b, c] = corners;
    const glm::vec3 ab = b - a, ac = c - a;
    const float d1 = glm::dot(ab, p - a), d2 = glm::dot(ac, p - a);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const float d3 = glm::dot(ab, p - b), d4 = glm::dot(ac, p - b);
    if (d3 >= 0.0f && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    const float d5 = glm::dot(ab, p - c), d6 = glm::dot(ac, p - c);
    if (d6 >= 0.0f && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && d4 >= d3 && d5 >= d6) {
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    return a + (ab * vb + ac * vc) / (va + vb + vc);
}

// Where a vertical line through (x, z) meets a triangle; false if it misses.
bool heightAt(const std::array<glm::vec3, 3>& corners, float x, float z, float& height) {
    const auto& [a, b, c] = corners;
    const float area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
    if (std::abs(area) < 1e-9f) return false;
    const float v = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
    const float w = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / area;
    constexpr float slack = 1e-4f;  // so nothing falls through the seam between two triangles
    if (v < -slack || w < -slack || v + w > 1.0f + slack) return false;
    height = a.y + v * (b.y - a.y) + w * (c.y - a.y);
    return true;
}
}  // namespace

MeshCollider::MeshCollider(const std::vector<glm::vec3>& corners) {
    ZoneScoped;
    for (size_t i = 0; i + 2 < corners.size(); i += 3) {
        const Corners triangle{corners[i], corners[i + 1], corners[i + 2]};
        const glm::vec3 cross = glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
        if (glm::dot(cross, cross) < 1e-12f) continue;  // no area, so nothing to touch
        triangles.push_back(triangle);
        for (const glm::vec3& corner : triangle) {
            boundsMin = glm::min(boundsMin, corner);
            boundsMax = glm::max(boundsMax, corner);
        }
    }
    if (triangles.empty()) return;

    const glm::vec2 origin(boundsMin.x, boundsMin.z);
    const glm::vec2 extent = glm::vec2(boundsMax.x, boundsMax.z) - origin;
    cellSize = std::max(1.0f, std::max(extent.x, extent.y) / 128.0f);
    cellCount = glm::ivec2(extent / cellSize) + 1;
    cells.resize(size_t(cellCount.x) * cellCount.y);
    for (uint32_t i = 0; i < triangles.size(); i++) {
        const auto& [a, b, c] = triangles[i];
        const glm::vec3 min = glm::min(a, glm::min(b, c)), max = glm::max(a, glm::max(b, c));
        const glm::ivec2 first((glm::vec2(min.x, min.z) - origin) / cellSize);
        const glm::ivec2 last((glm::vec2(max.x, max.z) - origin) / cellSize);
        for (int z = first.y; z <= last.y; z++) {
            for (int x = first.x; x <= last.x; x++) cells[z * cellCount.x + x].push_back(i);
        }
    }
}

size_t MeshCollider::add(const Model& model, const glm::mat4& transform) {
    std::vector<glm::vec3> corners;
    for (const auto& mesh : model.meshes) {
        for (unsigned int index : mesh->indices) {
            corners.push_back(glm::vec3(transform * mesh->vertices[index].position));
        }
    }
    return add(MeshCollider(corners));
}

bool MeshCollider::findFloor(const glm::vec3& spot, float lowest, float highest, float& floor) {
    bool found = false;
    for (const MeshCollider& collider : colliders) {
        if (!collider.isSolid) continue;
        collider.forEachNear(
            glm::vec3(spot.x, lowest, spot.z), glm::vec3(spot.x, highest, spot.z),
            [&](const Corners& triangle) {
                float at;
                if (!heightAt(triangle, spot.x, spot.z, at)) return;
                if (at < lowest || at > highest || (found && at <= floor)) return;
                const glm::vec3 normal = glm::normalize(
                    glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]));
                if (std::abs(normal.y) < walkableNormalY) return;
                floor = at;
                found = true;
            });
    }
    return found;
}

bool MeshCollider::findDeepest(const glm::vec3& center, float radius, glm::vec3& point) {
    float nearestDistance = radius;
    for (const MeshCollider& collider : colliders) {
        if (!collider.isSolid) continue;
        collider.forEachNear(center - radius, center + radius, [&](const Corners& triangle) {
            const glm::vec3 closest = closestOnTriangle(center, triangle);
            const float distance = glm::distance(center, closest);
            if (distance >= nearestDistance) return;
            nearestDistance = distance;
            point = closest;
        });
    }
    return nearestDistance < radius;
}

MeshCollider::Move MeshCollider::slide(const glm::vec3& from, const glm::vec3& to, float radius,
                                       float height, bool isGrounded) {
    Move move;
    move.position = to;

    const glm::vec3 margin(radius + 0.1f, stepHeight + 0.1f, radius + 0.1f);
    const glm::vec3 sweptMin = glm::min(from, to) - margin;
    const glm::vec3 sweptMax = glm::max(from, to) + margin + glm::vec3(0.0f, height, 0.0f);
    std::vector<const MeshCollider*> nearby;
    for (const MeshCollider& collider : colliders) {
        if (!collider.isSolid || glm::any(glm::lessThan(sweptMax, collider.boundsMin)) ||
            glm::any(glm::greaterThan(sweptMin, collider.boundsMax)))
            continue;
        nearby.push_back(&collider);
    }
    if (nearby.empty()) return move;
    ZoneScoped;

    // Shorter than the radius, so not even a long frame can carry the body through a thin wall.
    const glm::vec3 travel = to - from;
    const int steps = std::clamp(
        static_cast<int>(std::ceil(glm::length(travel) / (0.4f * radius))), 1, 256);
    glm::vec3 position = from;
    bool isWalking = isGrounded;
    for (int step = 0; step < steps; step++) {
        const glm::vec3 before = position;
        glm::vec3 stepTravel = travel / static_cast<float>(steps);
        if (move.hitCeiling) stepTravel.y = std::min(stepTravel.y, 0.0f);
        position += stepTravel;

        // Anything lower than a step is left for the feet to climb.
        constexpr int maxPushes = 8;
        bool isStuck = false;
        for (int push = 0; push <= maxPushes; push++) {
            const float bottom = position.y + stepHeight + radius;
            const float top = std::max(position.y + height - radius, bottom);
            float deepest = 1e-4f;
            glm::vec3 correction(0.0f);
            bool isCeiling = false;
            const glm::vec3 reach(radius, 0.0f, radius);
            auto consider = [&](const Corners& triangle) {
                // The body's middle is a vertical line, so sliding a point along it to whatever is
                // nearest settles on the closest pair.
                glm::vec3 center(position.x, 0.5f * (bottom + top), position.z);
                glm::vec3 nearest(0.0f);
                for (int i = 0; i < 12; i++) {
                    nearest = closestOnTriangle(center, triangle);
                    const float y = glm::clamp(nearest.y, bottom, top);
                    if (std::abs(y - center.y) < 1e-5f) break;
                    center.y = y;
                }
                const glm::vec3 apart = center - nearest;
                const float distance = glm::length(apart);
                if (distance >= radius) return;

                if (apart.y < -0.7f * distance) {
                    // Overhead: only a body in the air can be pushed down.
                    if (isWalking) return;
                    const float sideways = glm::length2(glm::vec2(apart.x, apart.z));
                    const float overlap = std::sqrt(radius * radius - sideways) + apart.y;
                    if (overlap <= deepest) return;
                    deepest = overlap;
                    correction = glm::vec3(0.0f, -overlap, 0.0f);
                    isCeiling = true;
                    return;
                }

                glm::vec2 away(apart.x, apart.z);
                const float sideways = glm::length(away);
                const float overlap = std::sqrt(radius * radius - apart.y * apart.y) - sideways;
                if (overlap <= deepest) return;
                if (sideways > 1e-4f) {
                    away /= sideways;
                } else {
                    // Right on the surface, so back out to the side it came from.
                    const glm::vec3 normal =
                        glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
                    away = glm::vec2(normal.x, normal.z);
                    if (glm::length(away) < 1e-6f) return;
                    away = glm::normalize(away);
                    const glm::vec2 cameFrom(before.x - nearest.x, before.z - nearest.z);
                    if (glm::dot(away, cameFrom) < 0.0f) away = -away;
                }
                deepest = overlap;
                correction = glm::vec3(away.x * overlap, 0.0f, away.y * overlap);
                isCeiling = false;
            };
            for (const MeshCollider* collider : nearby) {
                collider->forEachNear(glm::vec3(position.x, bottom - radius, position.z) - reach,
                                      glm::vec3(position.x, top + radius, position.z) + reach,
                                      consider);
            }
            if (deepest <= 1e-4f) break;
            if (push == maxPushes) {
                isStuck = deepest > 0.02f;
                break;
            }
            position += correction;
            if (isCeiling) move.hitCeiling = true;
        }
        // Wedged into a corner too tight to settle in, so don't go there.
        if (isStuck) position = glm::vec3(before.x, std::min(position.y, before.y), before.z);

        // A rising body passes ledges by; a falling one is lifted onto any its feet clipped into.
        move.isStanding = false;
        const bool isRising = !isWalking && stepTravel.y > 0.0f;
        if (isRising) continue;
        const float lowest = position.y - (isWalking ? stepHeight : 0.0f);
        float floor;
        if (findFloor(position, lowest, position.y + stepHeight, floor)) {
            position.y = floor;
            move.isStanding = true;
            if (!isWalking) break;  // landed, and the next frame walks on from here
        }
    }
    move.position = position;
    return move;
}
