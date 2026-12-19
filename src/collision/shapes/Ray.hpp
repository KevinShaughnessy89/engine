#pragma once

#include "collision/CollisionResult.hpp"
#include "components/collision/ShapeData.hpp"
#include "core/PrecompiledHeader.hpp"

class OBB;
class CollisionShape;
struct CollisionResult;
class PhysicsObject;

class Ray {
   public:
    Ray() = default;
    // The box is axis-aligned in the ray's own space; t is in units of the ray's direction.
    static CollisionResult intersectAABB(const RayData& ray, const glm::vec3& min,
                                         const glm::vec3& max);

    static CollisionResult intersectTriangle(const RayData& ray, const TriangleData& triangle);
    static CollisionResult intersectTriangleStraightDown(const RayData& ray,
                                                         const TriangleData& tri);
};