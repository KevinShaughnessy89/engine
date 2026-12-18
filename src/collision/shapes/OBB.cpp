#include "collision/shapes/OBB.hpp"

#include "collision/ContactManifold.hpp"
#include "collision/ContactResolver.hpp"
#include "collision/shapes/AABB.hpp"
#include "collision/shapes/ConvexHull.hpp"
#include "collision/shapes/Plane.hpp"
#include "collision/shapes/Ray.hpp"
#include "collision/shapes/Triangle.hpp"
#include "collision/shapes/contact/OBBContactDetails.hpp"
#include "collision/shapes/geometry/BoxGeometry.hpp"
#include "collision/shapes/geometry/OBBGeometry.hpp"
#include "core/PrecompiledHeader.hpp"
#include "rendering/Model.hpp"

//     6----7
//    /|   /|
//   2----3 |
//   | 4--|-5
//   |/   |/
//   0----1

void OBB::defineBoundingVolume(OBBData& obb, const GeometricData& geoData) {
    obb.max = geoData.max;
    obb.min = geoData.min;

    obb.initialAxes = {
        glm::normalize(glm::vec3(obb.max.x - obb.min.x, 0.0f, 0.0f)),
        glm::normalize(glm::vec3(0.0f, obb.max.y - obb.min.y, 0.0f)),
        glm::normalize(glm::vec3(0.0f, 0.0f, obb.max.z - obb.min.z)),
    };

    obb.initialAxes[1] = glm::cross(obb.initialAxes[2], obb.initialAxes[0]);

    for (auto& axis : obb.initialAxes) {
        axis = glm::normalize(axis);
    }

    float rangeX = obb.max.x - obb.min.x;
    float rangeY = obb.max.y - obb.min.y;
    float rangeZ = obb.max.z - obb.min.z;

    glm::vec3 initialCenter =
        glm::vec3((obb.max.x + obb.min.x) / 2.0f, (obb.max.y + obb.min.y) / 2.0f,
                  (obb.max.z + obb.min.z) / 2.0f);

    obb.currentCenter = initialCenter;
    // obb.initialCenter = initialCenter; -> why was this included, bug fix?

    obb.halfExtents = glm::vec3(rangeX / 2.0f, rangeY / 2.0f, rangeZ / 2.0f);

    obb.initialCorners.resize(8);
    obb.initialCorners[0] = glm::vec3(-obb.halfExtents.x, -obb.halfExtents.y, -obb.halfExtents.z);
    obb.initialCorners[1] = glm::vec3(obb.halfExtents.x, -obb.halfExtents.y, -obb.halfExtents.z);
    obb.initialCorners[2] = glm::vec3(-obb.halfExtents.x, obb.halfExtents.y, -obb.halfExtents.z);
    obb.initialCorners[3] = glm::vec3(obb.halfExtents.x, obb.halfExtents.y, -obb.halfExtents.z);
    obb.initialCorners[4] = glm::vec3(-obb.halfExtents.x, -obb.halfExtents.y, obb.halfExtents.z);
    obb.initialCorners[5] = glm::vec3(obb.halfExtents.x, -obb.halfExtents.y, obb.halfExtents.z);
    obb.initialCorners[6] = glm::vec3(-obb.halfExtents.x, obb.halfExtents.y, obb.halfExtents.z);
    obb.initialCorners[7] = glm::vec3(obb.halfExtents.x, obb.halfExtents.y, obb.halfExtents.z);

    obb.currentCorners = obb.initialCorners;
}

void OBB::update(OBBData& obb, const Position& position, const Orientation& orientation) {
    obb.previousCenter = obb.currentCenter;

    // initialCorners/initialCenter are in local (assimp) space; no scale is
    // ever applied, so translate-by-position * rotate is the full
    // local-to-world transform.
    obb.currentCorners = obb.initialCorners;
    for (auto& corner : obb.currentCorners) {
        corner = position.current + orientation.rotationMatrix * corner;
    }

    obb.currentCenter = position.current + orientation.rotationMatrix * obb.initialCenter;

    obb.min = obb.currentCenter - obb.halfExtents;
    obb.max = obb.currentCenter + obb.halfExtents;

    obb.currentAxes[0] = orientation.rotationMatrix[0];
    obb.currentAxes[1] = orientation.rotationMatrix[1];
    obb.currentAxes[2] = orientation.rotationMatrix[2];
}

CollisionResult OBB::collideWithPlane(const OBBData& obb, const PlaneData& planeData) {
    CollisionResult result;

    float rProj = std::abs(planeData.normal.x) * obb.halfExtents.x +
                  std::abs(planeData.normal.y) * obb.halfExtents.y +
                  std::abs(planeData.normal.z) * obb.halfExtents.z;

    float distance = glm::dot(planeData.normal, obb.currentCenter) - planeData.offset;

    result.collided = std::abs(distance) <= rProj;
    return result;
}

// CollisionResult OBB::collideWithAABB(const OBBData& obb, const AABBData& aabbData) {
//     CollisionResult result;

//     if (std::abs(aabbData.currentCenter.x - obb.currentCenter.x) >
//         (aabbData.halfExtents.x + obb.halfExtents.x))
//         return result;

//     if (std::abs(aabbData.currentCenter.y - obb.currentCenter.y) >
//         (aabbData.halfExtents.y + obb.halfExtents.y))
//         return result;

//     if (std::abs(aabbData.currentCenter.z - obb.currentCenter.z) >
//         (aabbData.halfExtents.z + obb.halfExtents.z))
//         return result;

//     result.collided = true;
//     return result;
// }

CollisionResult OBB::collideWithTriangle(const OBBData& obb, const TriangleData& tri) {
    CollisionResult result;

    std::vector<glm::vec3> axes;

    std::array<glm::vec3, 3> obbAxes = {
        glm::normalize(obb.currentCorners[1] - obb.currentCorners[0]),
        glm::normalize(obb.currentCorners[2] - obb.currentCorners[0]),
        glm::normalize(obb.currentCorners[4] - obb.currentCorners[0])};

    axes.insert(axes.end(), obbAxes.begin(), obbAxes.end());
    axes.push_back(tri.normal);

    std::array<glm::vec3, 3> triEdges = {tri.vertices[1] - tri.vertices[0],
                                         tri.vertices[2] - tri.vertices[1],
                                         tri.vertices[0] - tri.vertices[2]};

    for (const auto& obbAxis : obbAxes) {
        for (const auto& triEdge : triEdges) {
            glm::vec3 crossProduct = glm::cross(obbAxis, triEdge);
            float length = glm::length(crossProduct);
            if (length > 1e-6f) {
                axes.push_back(crossProduct / length);
            }
        }
    }

    for (const auto& axis : axes) {
        if (!OBBGeometry::testAxisSeparation(obb, axis,
                                             {tri.vertices[0], tri.vertices[1], tri.vertices[2]})) {
            return result;
        }
    }

    result.collided = true;
    return result;
}

CollisionResult OBB::intersectRay(const OBBData& obb, const RayData& rayData) {
    CollisionResult result;

    float tmin = 0.0f;
    float tmax = 100.0f;

    for (int i = 0; i < 3; i++) {
        if (std::abs(rayData.direction[i]) < Config::EPSILON) {
            if (rayData.origin[i] < obb.min[i] || rayData.origin[i] > obb.max[i]) return result;
        }

        float ood = 1.0f / rayData.direction[i];
        float t1 = (obb.min[i] - rayData.origin[i]) * ood;
        float t2 = (obb.max[i] - rayData.origin[i]) * ood;

        if (t1 > t2) std::swap(t1, t2);

        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;

        if (tmin > tmax) return result;
    }

    result.collided = true;
    result.contactPoint.position = rayData.origin + rayData.direction * tmin;
    return result;
}

void OBB::populateContactManifoldWithPlane(const OBBData& obb, const PlaneData& plane,
                                           ContactManifold& manifold,
                                           const CollisionResult& result) {
    int maxContact = 4;

    for (const auto& vertex : obb.currentCorners) {
        if (maxContact > 0) {
            float distance = glm::dot(plane.normal, vertex) - plane.offset;

            if (glm::epsilonEqual(distance, 0.0f, Config::EPSILON)) {
                manifold.addContactPoint(vertex, plane.normal, 0.0f);
                maxContact--;
            } else if (distance < 0) {
                manifold.addContactPoint(vertex, plane.normal, -distance);
                maxContact--;
            }
        }
    }
}

void OBB::populateContactManifoldWithConvexHull(const ShapeData& obb, const ShapeData& convexHull,
                                                ContactManifold& manifold,
                                                const CollisionResult& result) {
    // Implementation
}

void OBB::populateContactManifoldWithTriangle(const OBBData& obb, const TriangleData& triangle,
                                              ContactManifold& manifold,
                                              const CollisionResult& result) {
    std::cout << "Populating contact manifold for OBB-Triangle collision" << std::endl;

    glm::vec3 edge1 = triangle.vertices[1] - triangle.vertices[0];
    glm::vec3 edge2 = triangle.vertices[2] - triangle.vertices[0];
    glm::vec3 triangleNormal = glm::normalize(glm::cross(edge1, edge2));

    std::vector<glm::vec3> testAxes;

    testAxes.push_back(obb.currentAxes[0]);
    testAxes.push_back(obb.currentAxes[1]);
    testAxes.push_back(obb.currentAxes[2]);
    testAxes.push_back(triangleNormal);

    glm::vec3 triangleEdges[3] = {edge1, edge2, triangle.vertices[0] - triangle.vertices[2]};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            glm::vec3 crossProduct = glm::cross(obb.currentAxes[i], triangleEdges[j]);
            if (glm::length(crossProduct) > 1e-6f) {
                testAxes.push_back(glm::normalize(crossProduct));
            }
        }
    }

    float minOverlap = std::numeric_limits<float>::max();
    glm::vec3 separatingAxis;
    bool separated = false;

    for (const glm::vec3& axis : testAxes) {
        float obbMin, obbMax, triMin, triMax, overlap;

        BoxGeometry::projectOBBOntoAxis(obb, axis, obbMin, obbMax);
        BoxGeometry::projectTriangleOntoAxis(triangle.vertices[0], triangle.vertices[1],
                                             triangle.vertices[2], axis, triMin, triMax);

        if (!BoxGeometry::projectionsOverlap(obbMin, obbMax, triMin, triMax, overlap)) {
            separated = true;
            break;
        }

        if (overlap < minOverlap) {
            minOverlap = overlap;
            separatingAxis = axis;

            glm::vec3 triangleCenter =
                (triangle.vertices[0] + triangle.vertices[1] + triangle.vertices[2]) / 3.0f;
            if (glm::dot(separatingAxis, triangleCenter - obb.currentCenter) < 0) {
                separatingAxis = -separatingAxis;
            }
        }
    }

    if (separated) return;

    // 1. Triangle vertices inside OBB
    for (int i = 0; i < 3; i++) {
        if (BoxGeometry::isPointInside(obb, triangle.vertices[i])) {
            glm::vec3 normal;
            float penetration;
            BoxGeometry::getPointPenetration(obb, triangle.vertices[i], normal, penetration);
            std::cout << "added triangle vertex to contact manifold" << std::endl;
            manifold.addContactPoint(triangle.vertices[i], normal, penetration);
        }
    }

    // 2. OBB vertices inside triangle
    for (int i = 0; i < 8; i++) {
        glm::vec3 v = obb.currentCorners[i];
        glm::vec3 v0v1 = triangle.vertices[1] - triangle.vertices[0];
        glm::vec3 v0v2 = triangle.vertices[2] - triangle.vertices[0];
        glm::vec3 v0v = v - triangle.vertices[0];

        float dot00 = glm::dot(v0v2, v0v2);
        float dot01 = glm::dot(v0v2, v0v1);
        float dot02 = glm::dot(v0v2, v0v);
        float dot11 = glm::dot(v0v1, v0v1);
        float dot12 = glm::dot(v0v1, v0v);

        float invDenom = 1.0f / (dot00 * dot11 - dot01 * dot01);
        float u = (dot11 * dot02 - dot01 * dot12) * invDenom;
        float w = (dot00 * dot12 - dot01 * dot02) * invDenom;

        if (u >= 0 && w >= 0 && u + w <= 1) {
            std::cout << "barycentric test passed" << std::endl;
            float distanceToPlane = glm::dot(v - triangle.vertices[0], triangleNormal);
            if (std::abs(distanceToPlane) < minOverlap) {
                std::cout << "Added OBB vertex to contact manifold" << std::endl;
                manifold.addContactPoint(v, triangleNormal, std::abs(distanceToPlane));
            }
        }
    }

    // 3. Edge-edge fallback
    if (manifold.contacts.size() < 2) {
        glm::vec3 closestOnTriangle = triangle.vertices[0];
        float minDistSq = glm::dot(triangle.vertices[0] - obb.currentCenter,
                                   triangle.vertices[0] - obb.currentCenter);

        float dist1 = glm::dot(triangle.vertices[1] - obb.currentCenter,
                               triangle.vertices[1] - obb.currentCenter);
        float dist2 = glm::dot(triangle.vertices[2] - obb.currentCenter,
                               triangle.vertices[2] - obb.currentCenter);

        if (dist1 < minDistSq) {
            closestOnTriangle = triangle.vertices[1];
            minDistSq = dist1;
        }
        if (dist2 < minDistSq) {
            closestOnTriangle = triangle.vertices[2];
            minDistSq = dist2;
        }

        glm::vec3 edges[3] = {triangle.vertices[1] - triangle.vertices[0],
                              triangle.vertices[2] - triangle.vertices[1],
                              triangle.vertices[0] - triangle.vertices[2]};
        glm::vec3 edgeStarts[3] = {triangle.vertices[0], triangle.vertices[1],
                                   triangle.vertices[2]};

        for (int i = 0; i < 3; i++) {
            float t = glm::dot(obb.currentCenter - edgeStarts[i], edges[i]) /
                      glm::dot(edges[i], edges[i]);
            t = std::max(0.0f, std::min(1.0f, t));
            glm::vec3 pointOnEdge = edgeStarts[i] + edges[i] * t;
            float distSq =
                glm::dot(pointOnEdge - obb.currentCenter, pointOnEdge - obb.currentCenter);
            if (distSq < minDistSq) {
                closestOnTriangle = pointOnEdge;
                minDistSq = distSq;
            }
        }

        glm::vec3 closestOnOBB = BoxGeometry::getClosestPointOnOBB(obb, closestOnTriangle);
        glm::vec3 contactVector = closestOnTriangle - closestOnOBB;
        float contactDistance = glm::length(contactVector);

        if (contactDistance > 1e-6f && contactDistance < minOverlap && manifold.contacts.empty()) {
            std::cout << "Added edge-edge contact to manifold" << std::endl;
            manifold.addContactPoint((closestOnOBB + closestOnTriangle) * 0.5f,
                                     glm::normalize(contactVector), contactDistance);
        }
    }

    if (manifold.contacts.size() > 4) {
        std::sort(manifold.contacts.begin(), manifold.contacts.end(),
                  [](const ContactPoint a, const ContactPoint b) {
                      return a.penetrationDepth > b.penetrationDepth;
                  });
        manifold.contacts.resize(4);
    }
}

void OBB::populateContactManifoldWithSphere(const OBBData& obb, const SphereData& sphere,
                                            ContactManifold& manifold,
                                            const CollisionResult& result) {
    // Implementation
}

glm::vec3 OBB::calculateContactNormal(const OBBData& obb, const glm::vec3& intersectionPoint) {
    return glm::vec3(0.0f);
}

float OBB::getExtentAlongDirection(const OBBData& obb, const glm::vec3& direction) {
    float min, max;
    BoxGeometry::projectOBBOntoAxis(obb, direction, min, max);
    return (max - min) * 0.5f;
}

std::vector<int> OBB::getFurthestVertices(const OBBData& obb, const glm::vec3& point) {
    return std::vector<int>();
}

glm::vec3 OBB::getVertexAtIndex(const OBBData& obb, int index) {
    return glm::vec3(0.0f);
}

glm::vec3 OBB::getOppositeEdgeCenter(const OBBData& obb,
                                     const std::pair<glm::vec3, glm::vec3>& edge,
                                     const glm::vec3& normal) {
    return glm::vec3(0.0f);
}

// Separating axis test: two boxes are apart if some axis shows a gap between them. The only axes
// worth trying are their face normals and the cross products of their edges. If none does, the
// axis with the least overlap is the shortest way to push them apart.
CollisionResult OBB::collideWithOBB(const OBBData& a, const OBBData& b) {
    CollisionResult result;
    glm::vec3 offset = b.currentCenter - a.currentCenter;

    float leastOverlap = std::numeric_limits<float>::max();
    glm::vec3 normal(0.0f);

    // Returns false if the axis separates the boxes.
    auto testAxis = [&](const glm::vec3& axis, bool isEdgeAxis) {
        float reach = 0.0f;
        for (int i = 0; i < 3; i++) {
            reach += a.halfExtents[i] * std::abs(glm::dot(a.currentAxes[i], axis)) +
                     b.halfExtents[i] * std::abs(glm::dot(b.currentAxes[i], axis));
        }
        float distance = glm::dot(offset, axis);
        float overlap = reach - std::abs(distance);
        if (overlap < 0.0f) return false;

        // Edges have to win clearly. Near ties would flip between one contact and four, and resting
        // boxes would jitter.
        float score = isEdgeAxis ? overlap * 1.05f + 0.01f : overlap;
        if (score < leastOverlap) {
            leastOverlap = score;
            normal = distance < 0.0f ? -axis : axis;
            result.contactPoint.penetrationDepth = overlap;
        }
        return true;
    };

    for (int i = 0; i < 3; i++) {
        if (!testAxis(a.currentAxes[i], false) || !testAxis(b.currentAxes[i], false)) return result;
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            glm::vec3 axis = glm::cross(a.currentAxes[i], b.currentAxes[j]);
            float length = glm::length(axis);
            if (length < 1e-3f) continue;  // parallel edges add nothing the faces didn't cover
            if (!testAxis(axis / length, true)) return result;
        }
    }

    result.collided = true;
    result.contactPoint.normal = normal;  // from a to b
    return result;
}

// The box's face whose outward normal is closest to direction, as corners in order around it.
static std::vector<glm::vec3> faceToward(const OBBData& box, const glm::vec3& direction,
                                         int& faceAxis, float& faceSign) {
    faceAxis = 0;
    for (int i = 1; i < 3; i++) {
        if (std::abs(glm::dot(box.currentAxes[i], direction)) >
            std::abs(glm::dot(box.currentAxes[faceAxis], direction))) {
            faceAxis = i;
        }
    }
    faceSign = glm::dot(box.currentAxes[faceAxis], direction) < 0.0f ? -1.0f : 1.0f;

    int u = (faceAxis + 1) % 3, v = (faceAxis + 2) % 3;
    glm::vec3 center =
        box.currentCenter + faceSign * box.halfExtents[faceAxis] * box.currentAxes[faceAxis];
    glm::vec3 sideU = box.halfExtents[u] * box.currentAxes[u];
    glm::vec3 sideV = box.halfExtents[v] * box.currentAxes[v];
    return {center + sideU + sideV, center - sideU + sideV, center - sideU - sideV,
            center + sideU - sideV};
}

// Cuts off the part of a polygon where dot(normal, point) > limit.
static std::vector<glm::vec3> clipPolygon(const std::vector<glm::vec3>& polygon,
                                          const glm::vec3& normal, float limit) {
    std::vector<glm::vec3> clipped;
    for (size_t i = 0; i < polygon.size(); i++) {
        const glm::vec3& current = polygon[i];
        const glm::vec3& next = polygon[(i + 1) % polygon.size()];
        float currentDistance = glm::dot(normal, current) - limit;
        float nextDistance = glm::dot(normal, next) - limit;
        if (currentDistance <= 0.0f) clipped.push_back(current);
        if (currentDistance * nextDistance < 0.0f) {
            clipped.push_back(current + (next - current) * currentDistance /
                                            (currentDistance - nextDistance));
        }
    }
    return clipped;
}

void OBB::populateContactManifoldWithOBB(const OBBData& a, const OBBData& b,
                                         ContactManifold& manifold,
                                         const CollisionResult& result) {
    const glm::vec3& normal = result.contactPoint.normal;
    manifold.maxContacts = 8;  // the most corners two overlapping rectangles can share

    auto faceAlignment = [&normal](const OBBData& box) {
        return std::max({std::abs(glm::dot(box.currentAxes[0], normal)),
                         std::abs(glm::dot(box.currentAxes[1], normal)),
                         std::abs(glm::dot(box.currentAxes[2], normal))});
    };
    float alignmentA = faceAlignment(a), alignmentB = faceAlignment(b);

    if (std::max(alignmentA, alignmentB) < 0.9999f) {
        // Edge against edge: a single contact, where the two edges pass closest.
        int edgeA = 0, edgeB = 0;
        float best = -1.0f;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                glm::vec3 axis = glm::cross(a.currentAxes[i], b.currentAxes[j]);
                float length = glm::length(axis);
                if (length < 1e-3f) continue;
                float match = std::abs(glm::dot(axis, normal)) / length;
                if (match > best) best = match, edgeA = i, edgeB = j;
            }
        }
        auto edgeCenter = [](const OBBData& box, int edge, const glm::vec3& direction) {
            glm::vec3 center = box.currentCenter;
            for (int i = 0; i < 3; i++) {
                if (i == edge) continue;
                float side = glm::dot(box.currentAxes[i], direction) < 0.0f ? -1.0f : 1.0f;
                center += side * box.halfExtents[i] * box.currentAxes[i];
            }
            return center;
        };
        glm::vec3 pointA = edgeCenter(a, edgeA, normal);
        glm::vec3 pointB = edgeCenter(b, edgeB, -normal);
        const glm::vec3& alongA = a.currentAxes[edgeA];
        const glm::vec3& alongB = b.currentAxes[edgeB];

        glm::vec3 between = pointB - pointA;
        float cosine = glm::dot(alongA, alongB);
        float scale = 1.0f / (1.0f - cosine * cosine);
        float towardA = glm::dot(between, alongA), towardB = glm::dot(between, alongB);
        pointA += alongA * (towardA - cosine * towardB) * scale;
        pointB += alongB * (cosine * towardA - towardB) * scale;
        manifold.addContactPoint(0.5f * (pointA + pointB), normal,
                                 result.contactPoint.penetrationDepth);
        return;
    }

    // Face contact: trim the other box's facing side to this face's outline. Whatever is left and
    // lies below the face is touching.
    bool faceIsOnA = alignmentA >= alignmentB;
    const OBBData& reference = faceIsOnA ? a : b;
    const OBBData& incident = faceIsOnA ? b : a;
    glm::vec3 outward = faceIsOnA ? normal : -normal;

    int axis;
    float sign;
    faceToward(reference, outward, axis, sign);
    glm::vec3 faceNormal = sign * reference.currentAxes[axis];
    float faceDistance =
        glm::dot(faceNormal, reference.currentCenter) + reference.halfExtents[axis];

    int incidentAxis;
    float incidentSign;
    std::vector<glm::vec3> polygon =
        faceToward(incident, -faceNormal, incidentAxis, incidentSign);
    for (int i = 1; i < 3; i++) {
        int side = (axis + i) % 3;
        const glm::vec3& sideNormal = reference.currentAxes[side];
        float center = glm::dot(sideNormal, reference.currentCenter);
        polygon = clipPolygon(polygon, sideNormal, center + reference.halfExtents[side]);
        polygon = clipPolygon(polygon, -sideNormal, -center + reference.halfExtents[side]);
    }
    for (const glm::vec3& point : polygon) {
        float depth = faceDistance - glm::dot(faceNormal, point);
        if (depth > 0.0f) {
            manifold.addContactPoint(point + 0.5f * depth * faceNormal, normal, depth);
        }
    }
}
