#pragma once

#include "collision/CollisionResult.hpp"
#include "collision/ContactManifold.hpp"
#include "components/collision/ShapeData.hpp"
#include "geometry/BoxGeometry.hpp"
#include "geometry/GeometryObject.hpp"

class Capsule {
   public:
    static void defineBoundingVolume(CapsuleData& capsuleData, const GeometricData& geometricData) {
        capsuleData.min = geometricData.min;
        capsuleData.max = geometricData.max;
        capsuleData.currentCenter = (geometricData.max + geometricData.min) * 0.5f;
        capsuleData.initialCenter = (geometricData.max + geometricData.min) * 0.5f;
        capsuleData.radius = (geometricData.max.x - geometricData.min.x) * 0.5f;
        capsuleData.height = geometricData.max.y - geometricData.min.y;
    }

    // From the center to where the rounded ends begin. height includes those ends.
    static float halfSegment(const CapsuleData& capsule) {
        return std::max(0.5f * capsule.height - capsule.radius, 0.001f);
    }

    static CollisionResult intersectWithSphere(const CapsuleData& capsule,
                                               const SphereData& sphere) {
        glm::vec3 segment = capsule.axis * halfSegment(capsule);
        glm::vec3 closest = GeometryObject::closestPointOnLine(
            sphere.currentCenter, capsule.currentCenter + segment, capsule.currentCenter - segment);

        glm::vec3 delta = sphere.currentCenter - closest;
        float distanceSq = glm::dot(delta, delta);
        float radiusSum = sphere.radius + capsule.radius;

        if (distanceSq >= radiusSum * radiusSum) {
            return CollisionResult();
        }

        float distance = std::sqrt(distanceSq);

        CollisionResult result;
        // Degenerate case: sphere center lands exactly on the segment (dist == 0).
        // Pick an arbitrary normal perpendicular to the capsule axis to avoid NaN.
        if (distance < 1e-6f) {
            glm::vec3 arbitrary =
                (std::abs(capsule.axis.y) < 0.99f) ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
            result.contactPoint.normal = glm::normalize(glm::cross(capsule.axis, arbitrary));
            distance = 0.0f;
        } else {
            result.contactPoint.normal = delta / distance;
        }

        result.collided = true;
        result.contactPoint.penetrationDepth = radiusSum - distance;
        result.contactPoint.position = closest + result.contactPoint.normal * capsule.radius;

        return result;
    }

    static CollisionResult intersectWithOBB(const CapsuleData& capsule, const OBBData& obb) {
        CollisionResult result;
        glm::vec3 onAxis = capsule.currentCenter + capsule.axis * nearestToBox(capsule, obb);
        glm::vec3 onBox = BoxGeometry::getClosestPointOnOBB(obb, onAxis);
        result.collided = glm::distance2(onAxis, onBox) < capsule.radius * capsule.radius;
        return result;
    }

    // The point on the capsule's axis nearest to the box, as a distance along it from the center.
    // Moving along the axis, the distance to the box only falls and then rises, so a ternary
    // search finds the lowest point.
    static float nearestToBox(const CapsuleData& capsule, const OBBData& obb) {
        auto distanceAt = [&](float t) {
            glm::vec3 point = capsule.currentCenter + capsule.axis * t;
            return glm::distance2(point, BoxGeometry::getClosestPointOnOBB(obb, point));
        };
        float high = halfSegment(capsule);
        float low = -high;
        for (int i = 0; i < 24; i++) {
            float third = (high - low) / 3.0f;
            if (distanceAt(low + third) < distanceAt(high - third)) {
                high -= third;
            } else {
                low += third;
            }
        }
        return 0.5f * (low + high);
    }

    static void populateContactManifoldWithSphere(const CapsuleData& capsule,
                                                  const SphereData& sphere,
                                                  ContactManifold& manifold,
                                                  const CollisionResult& result) {
        manifold.addContactPoint(result.contactPoint.position, result.contactPoint.normal,
                                 result.contactPoint.penetrationDepth);
    }

    static void populateContactManifoldWithOBB(const CapsuleData& capsule, const OBBData& obb,
                                               ContactManifold& manifold,
                                               const CollisionResult& result) {
        // Besides the nearest point, try both ends of the stretch beside the box, so that a side
        // lying flat against the capsule is held in two places and doesn't swivel.
        float reach = BoxGeometry::extentAlong(obb, capsule.axis);
        float boxCenter = glm::dot(obb.currentCenter - capsule.currentCenter, capsule.axis);
        float limit = halfSegment(capsule);
        for (float t : {nearestToBox(capsule, obb), boxCenter - reach, boxCenter + reach}) {
            glm::vec3 onAxis = capsule.currentCenter + capsule.axis * glm::clamp(t, -limit, limit);
            glm::vec3 onBox = BoxGeometry::getClosestPointOnOBB(obb, onAxis);
            glm::vec3 offset = onBox - onAxis;
            float distance = glm::length(offset);
            if (distance >= capsule.radius) continue;

            // With the axis inside the box there's no direction to read, so push the centers apart
            // sideways.
            if (distance < 1e-5f) {
                glm::vec3 between = obb.currentCenter - onAxis;
                between -= glm::dot(between, capsule.axis) * capsule.axis;
                float length = glm::length(between);
                offset = length > 1e-5f ? between / length : glm::vec3(1.0f, 0.0f, 0.0f);
                manifold.addContactPoint(onAxis, offset, capsule.radius);
                continue;
            }
            manifold.addContactPoint(onBox, offset / distance, capsule.radius - distance);
        }
    }

    static float getExtentAlongDirection(const CapsuleData& capsule, const glm::vec3& direction) {
        // Project the capsule's axis onto the direction vector
        return capsule.radius +
               halfSegment(capsule) * std::abs(glm::dot(capsule.axis, direction));
    }
};