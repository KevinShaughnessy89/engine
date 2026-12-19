#include "Ray.hpp"

#include "collision/CollisionResult.hpp"
#include "geometry/TriangleGeometry.hpp"

CollisionResult Ray::intersectTriangle(const RayData& ray, const TriangleData& triangle) {
    const float EPSILON = 1e-6f;
    const float BARY_EPS = 1e-4f;

    CollisionResult result;

    const glm::vec3& v0 = triangle.vertices[0];
    const glm::vec3& v1 = triangle.vertices[1];
    const glm::vec3& v2 = triangle.vertices[2];

    glm::vec3 rayDir =
        glm::normalize(ray.direction);  // Might be wasted computation if the ray direction is
                                        // always along the y axis (already normalized, (0,-1,0))
    glm::vec3 edge1 = v1 - v0;
    glm::vec3 edge2 = v2 - v0;

    glm::vec3 pVec = glm::cross(rayDir, edge2);
    float det = glm::dot(edge1, pVec);

    if (std::abs(det) < EPSILON) {
        return result;  // Ray is parallel to the triangle
    }

    float invDet = 1.0f / det;
    glm::vec3 tVec = ray.origin - v0;
    float u = invDet * glm::dot(tVec, pVec);

    if (u < -BARY_EPS || u > 1.0f + BARY_EPS) {
        return result;
    }

    glm::vec3 qVec = glm::cross(tVec, edge1);
    float v = invDet * glm::dot(rayDir, qVec);

    if (v < -BARY_EPS || (u + v) > 1.0f + BARY_EPS) {
        return result;
    }

    float t = invDet * glm::dot(edge2, qVec);

    if (t > EPSILON) {
        result.collided = true;
        result.t = t;
        result.contactPoint.position = ray.origin + rayDir * t;
        result.contactPoint.normal = triangle.normal;
    }

    return result;
}

CollisionResult Ray::intersectTriangleStraightDown(const RayData& ray, const TriangleData& tri) {
    glm::vec3 N = tri.normal;  // assume unit length, precomputed or cross(B-A,C-A) normalized
    if (N.y < 0) N.y = -N.y;
    float maxDist = 100.f;
    CollisionResult result;

    float denom = glm::dot(N, glm::vec3(0.f, -1.f, 0.f));
    if (glm::abs(denom) < 1e-6f) {
        result.collided = false;
        return result;
    }

    float t = glm::dot(tri.vertices[0] - ray.origin, N) / denom;

    if (t < 0.f || t > maxDist) {
        result.collided = false;
        return result;  // plane hit is behind ray or beyond your probe distance
    }

    glm::vec3 point = ray.origin + glm::vec3(0.f, -1.f, 0.f) * t;

    if (!TriangleGeometry::isPointInTriangle(tri, point)) {
        result.collided = false;
        return result;  // hit the infinite plane, but outside the triangle's edges
    }

    result.collided = true;
    result.contactPoint.position = point;
    return result;
}

CollisionResult Ray::intersectAABB(const RayData& ray, const glm::vec3& min, const glm::vec3& max) {
    CollisionResult result;

    glm::vec3 inverseDirection = 1.0f / ray.direction;
    glm::vec3 toMin = (min - ray.origin) * inverseDirection;
    glm::vec3 toMax = (max - ray.origin) * inverseDirection;
    glm::vec3 entry = glm::min(toMin, toMax);
    glm::vec3 exit = glm::max(toMin, toMax);

    float tNear = std::max({entry.x, entry.y, entry.z});
    float tFar = std::min({exit.x, exit.y, exit.z});
    if (tNear > tFar || tFar < 0.0f) return result;

    result.collided = true;
    result.t = std::max(tNear, 0.0f);  // 0 when the ray starts inside the box
    result.contactPoint.position = ray.origin + ray.direction * result.t;
    return result;
}
