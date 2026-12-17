#pragma once

#include "character/PoseUtils.hpp"
#include "components/rendering/FootIKRig.hpp"

// Analytic two-joint IK after Daniel Holden, "Simple Two Joint IK" (theorangeduck.com).
// Hip, knee and ankle form a triangle with fixed thigh and shin sides, so the law of cosines gives
// the joint angles for any hip-to-ankle distance. The knee bends in the plane the animation already
// bends it in, so it can't flip backwards or splay sideways.
namespace TwoBoneIK {

using PoseUtils::forwardKinematics;
using PoseUtils::jointPosition;
using PoseUtils::rotateJoint;

inline constexpr float epsilon = 1e-5f;

inline float angleBetween(const glm::vec3& u, const glm::vec3& v) {
    return std::acos(glm::clamp(glm::dot(glm::normalize(u), glm::normalize(v)), -1.f, 1.f));
}

// Law of cosines: a triangle's angle between sides a and b, given side c opposite it.
inline float angleFromSides(float a, float b, float c) {
    return std::acos(glm::clamp((a * a + b * b - c * c) / (2.f * a * b), -1.f, 1.f));
}

// Shortest rotation turning direction `from` onto direction `to`.
inline glm::quat rotationBetween(const glm::vec3& from, const glm::vec3& to) {
    glm::vec3 axis = glm::cross(from, to);
    float axisLength = glm::length(axis);
    if (axisLength < epsilon) return glm::quat(1.f, 0.f, 0.f, 0.f);
    return glm::angleAxis(std::atan2(axisLength, glm::dot(from, to)), axis / axisLength);
}

// Normal of the plane the leg bends in, taken from where the animation put the knee.
// A nearly straight leg has no knee offset to read, so it eases over to the toe direction instead.
inline glm::vec3 bendAxis(const SkeletonComponent& skeleton, const LegBones& leg) {
    glm::vec3 hip = jointPosition(skeleton, leg.hip);
    glm::vec3 knee = jointPosition(skeleton, leg.knee);
    glm::vec3 ankle = jointPosition(skeleton, leg.ankle);
    glm::vec3 hipToAnkle = glm::normalize(ankle - hip);

    glm::vec3 kneeAxis = glm::cross(hipToAnkle, glm::normalize(knee - hip));
    float kneeOffset = glm::length(kneeAxis);  // sine of the hip angle; 0 when the leg is straight

    glm::vec3 toeAxis(0.f);
    if (leg.toe != -1) {
        toeAxis = glm::cross(hipToAnkle, jointPosition(skeleton, leg.toe) - ankle);
        if (glm::length(toeAxis) > epsilon) toeAxis = glm::normalize(toeAxis);
    }

    float trustKnee = glm::smoothstep(0.f, 0.05f, kneeOffset);
    glm::vec3 kneeDirection = kneeOffset > epsilon ? kneeAxis / kneeOffset : glm::vec3(0.f);
    glm::vec3 axis = glm::mix(toeAxis, kneeDirection, trustKnee);
    float axisLength = glm::length(axis);
    return axisLength > epsilon ? axis / axisLength : glm::vec3(0.f);
}

// Rotates the hip and knee so the ankle lands on `target` (model space), then reruns FK.
inline void solve(SkeletonComponent& skeleton, const LegBones& leg, const glm::vec3& target) {
    glm::vec3 hip = jointPosition(skeleton, leg.hip);
    glm::vec3 knee = jointPosition(skeleton, leg.knee);
    glm::vec3 ankle = jointPosition(skeleton, leg.ankle);
    float thigh = glm::length(knee - hip);
    float shin = glm::length(ankle - knee);
    if (thigh < epsilon || shin < epsilon) return;

    // Out-of-reach targets are aimed at from the nearest distance the leg can actually span.
    float reach = glm::clamp(glm::length(target - hip), std::abs(thigh - shin) + epsilon,
                             (thigh + shin) * (1.f - 1e-3f));

    // Stage 1, bend: set the hip and knee angles of a triangle whose third side is `reach`.
    glm::vec3 axis = bendAxis(skeleton, leg);
    if (axis != glm::vec3(0.f)) {
        float hipAngle = angleBetween(ankle - hip, knee - hip);
        float kneeAngle = angleBetween(hip - knee, ankle - knee);
        float targetHipAngle = angleFromSides(thigh, reach, shin);
        float targetKneeAngle = angleFromSides(thigh, shin, reach);
        // Both rotations share one axis, so both can be applied before rerunning FK.
        rotateJoint(skeleton, leg.hip, glm::angleAxis(targetHipAngle - hipAngle, axis));
        rotateJoint(skeleton, leg.knee, glm::angleAxis(targetKneeAngle - kneeAngle, axis));
        forwardKinematics(skeleton);
    }

    // Stage 2, swing: turn the whole leg about the hip so the ankle points at the target.
    ankle = jointPosition(skeleton, leg.ankle);
    rotateJoint(skeleton, leg.hip, rotationBetween(ankle - hip, target - hip));
    forwardKinematics(skeleton);
}

}  // namespace TwoBoneIK
