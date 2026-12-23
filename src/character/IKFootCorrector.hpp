#pragma once

#include <optional>

#include "character/PoseUtils.hpp"
#include "character/TwoBoneIK.hpp"
#include "collision/MeshCollider.hpp"
#include "components/rendering/FootIKRig.hpp"
#include "components/rendering/FootIKState.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"

// Keeps feet on the terrain by editing the pose: pelvis drop, leg IK, foot tilt.
namespace IKFootCorrector {

using PoseUtils::forwardKinematics;
using PoseUtils::jointPosition;
using PoseUtils::rotateJoint;
using PoseUtils::translateJoint;

// Speeds, in leg lengths per second, bounding the fade from a fully planted stance down to
// penetration-only correction. Idle shifting must stay under the first, locomotion over the second.
inline const float stationarySpeed = 0.5f;
inline const float locomotionSpeed = 1.5f;
// Time constant, in seconds, for easing the foot weights and pelvis offset toward new values.
inline const float smoothingTime = 0.1f;
// Below this a foot's weight counts as off, so its leg is left as animated.
inline const float minWeight = 1e-3f;

// Exponential ease of `current` toward `target`; covers the same ground at any frame rate.
inline float smoothToward(float current, float target, float deltaTime) {
    return current + (target - current) * (1.f - std::exp(-deltaTime / smoothingTime));
}

inline int findBone(const std::vector<BoneInfo>& bones, const std::string& name) {
    for (const BoneInfo& bone : bones) {
        if (bone.name == name) return bone.ID;
    }
    return -1;
}

inline int firstChildBone(const std::vector<BoneInfo>& bones, int parentID) {
    for (const BoneInfo& bone : bones) {
        if (bone.parentID == parentID) return bone.ID;
    }
    return -1;
}

inline glm::mat4 bindModelTransform(const std::vector<BoneInfo>& bones, int boneID) {
    glm::mat4 transform(1.f);
    for (int id = boneID; id != -1; id = bones[id].parentID) {
        transform = bones[id].localBindTransform * transform;
    }
    return transform;
}

inline bool isDescendant(const std::vector<BoneInfo>& bones, int boneID, int ancestorID) {
    for (int id = boneID; id != -1; id = bones[id].parentID) {
        if (id == ancestorID) return true;
    }
    return false;
}

// Height of the ankle joint above the lowest bone beneath it (the toe end) in the bind pose.
inline float bindAnkleHeight(const std::vector<BoneInfo>& bones, int ankleID) {
    float ankleY = bindModelTransform(bones, ankleID)[3].y;
    float lowestY = ankleY;
    for (const BoneInfo& bone : bones) {
        if (!isDescendant(bones, bone.ID, ankleID)) continue;
        lowestY = glm::min(lowestY, bindModelTransform(bones, bone.ID)[3].y);
    }
    return ankleY - lowestY;
}

// Mixamo leg bones: <Side>UpLeg (hip), <Side>Leg (knee), <Side>Foot (ankle), then the toe.
inline LegBones findLeg(const std::vector<BoneInfo>& bones, const std::string& side) {
    LegBones leg;
    leg.hip = findBone(bones, side + "UpLeg");
    leg.knee = findBone(bones, side + "Leg");
    leg.ankle = findBone(bones, side + "Foot");
    if (leg.ankle != -1) leg.toe = firstChildBone(bones, leg.ankle);
    return leg;
}

// Returns nothing when the skeleton lacks the bones foot IK needs.
inline std::optional<FootIKRig> buildFootIKRig(const std::vector<BoneInfo>& bones) {
    FootIKRig rig;
    rig.left = findLeg(bones, "Left");
    rig.right = findLeg(bones, "Right");
    for (const LegBones& leg : {rig.left, rig.right}) {
        if (leg.hip == -1 || leg.knee == -1 || leg.ankle == -1) return std::nullopt;
    }
    rig.pelvis = bones[rig.left.hip].parentID;
    if (rig.pelvis == -1 || rig.pelvis != bones[rig.right.hip].parentID) return std::nullopt;
    rig.leftAnkleHeight = bindAnkleHeight(bones, rig.left.ankle);
    rig.rightAnkleHeight = bindAnkleHeight(bones, rig.right.ankle);
    return rig;
}

inline float legLength(const SkeletonComponent& skeleton, const LegBones& leg) {
    glm::vec3 hip = jointPosition(skeleton, leg.hip);
    glm::vec3 knee = jointPosition(skeleton, leg.knee);
    glm::vec3 ankle = jointPosition(skeleton, leg.ankle);
    return glm::length(knee - hip) + glm::length(ankle - knee);
}

inline void alignFootToNormal(SkeletonComponent& skeleton, int ankleID,
                              const glm::vec3& terrainNormalModel, float weight) {
    glm::vec3 up(0.f, 1.f, 0.f);
    float slope = weight * std::acos(glm::clamp(glm::dot(up, terrainNormalModel), -1.f, 1.f));
    if (slope < 1e-5f) return;

    glm::vec3 axis = glm::cross(up, terrainNormalModel);
    float axisLength = glm::length(axis);
    if (axisLength < 1e-6f) return;

    rotateJoint(skeleton, ankleID, glm::angleAxis(slope, axis / axisLength));
}

// Expects skeleton.modelPose to be current; leaves both poses updated with the correction.
inline void IKFootCorrect(SkeletonComponent& skeleton, const FootIKRig& rig, FootIKState& state,
                          const glm::mat4& modelMatrix, bool isGrounded, float horizontalSpeed,
                          float deltaTime) {
    float leftLegLength = legLength(skeleton, rig.left);
    float rightLegLength = legLength(skeleton, rig.right);

    // A standing pose is the one the animator posed deliberately, so hold both feet to the ground;
    // once the character is moving, only penetration justifies touching a foot.
    float modelScale = glm::length(glm::vec3(modelMatrix[0]));
    float worldLegLength = modelScale * glm::min(leftLegLength, rightLegLength);
    float legLengthsPerSecond =
        worldLegLength > 1e-5f ? horizontalSpeed / worldLegLength : locomotionSpeed;
    float stationaryWeight =
        1.f - glm::smoothstep(stationarySpeed, locomotionSpeed, legLengthsPerSecond);

    glm::mat4 invModel = glm::inverse(modelMatrix);
    glm::mat3 invModelRotation = glm::mat3(invModel);

    glm::vec3 leftFootWorld =
        glm::vec3(modelMatrix * glm::vec4(jointPosition(skeleton, rig.left.ankle), 1.f));
    glm::vec3 rightFootWorld =
        glm::vec3(modelMatrix * glm::vec4(jointPosition(skeleton, rig.right.ankle), 1.f));

    float leftTerrainHeightWorld = 0.f;
    float rightTerrainHeightWorld = 0.f;
    if (!Chunks.sampleBakedHeight(leftFootWorld.x, leftFootWorld.z, leftTerrainHeightWorld) ||
        !Chunks.sampleBakedHeight(rightFootWorld.x, rightFootWorld.z, rightTerrainHeightWorld)) {
        state = FootIKState{};  // no terrain loaded under the feet; nothing to correct against
        return;
    }

    glm::vec3 leftNormalModel = glm::normalize(
        invModelRotation * Chunks.sampleBakedNormal(leftFootWorld.x, leftFootWorld.z));
    glm::vec3 rightNormalModel = glm::normalize(
        invModelRotation * Chunks.sampleBakedNormal(rightFootWorld.x, rightFootWorld.z));

    // A building's floor counts as the ground when it lies higher.
    for (bool isLeft : {true, false}) {
        const glm::vec3& foot = isLeft ? leftFootWorld : rightFootWorld;
        float& ground = isLeft ? leftTerrainHeightWorld : rightTerrainHeightWorld;
        float floor;
        if (!MeshCollider::findFloor(foot, foot.y - 0.5f, foot.y + MeshCollider::stepHeight,
                                     floor) ||
            floor <= ground)
            continue;
        ground = floor;
        (isLeft ? leftNormalModel : rightNormalModel) =
            glm::normalize(invModelRotation * glm::vec3(0.f, 1.f, 0.f));
    }

    float leftAnkleTargetWorld = leftTerrainHeightWorld + modelScale * rig.leftAnkleHeight;
    float rightAnkleTargetWorld = rightTerrainHeightWorld + modelScale * rig.rightAnkleHeight;

    // Positive means the ankle sits below its terrain-derived target, i.e. the foot has penetrated.
    float leftPenetration = leftAnkleTargetWorld - leftFootWorld.y;
    float rightPenetration = rightAnkleTargetWorld - rightFootWorld.y;
    // Penetration overrides the speed fade; a floating foot is only pulled down when standing.
    float leftTargetWeight = !isGrounded ? 0.f : (leftPenetration > 0.f ? 1.f : stationaryWeight);
    float rightTargetWeight = !isGrounded ? 0.f : (rightPenetration > 0.f ? 1.f : stationaryWeight);

    // Ease toward those weights so the correction fades in and out rather than switching.
    state.leftWeight = smoothToward(state.leftWeight, leftTargetWeight, deltaTime);
    state.rightWeight = smoothToward(state.rightWeight, rightTargetWeight, deltaTime);
    float leftWeight = state.leftWeight;
    float rightWeight = state.rightWeight;
    if (leftWeight < minWeight && rightWeight < minWeight) {
        state.pelvisOffset = 0.f;
        return;
    }

    // Tilt ramps in over ankle depth, since snapping an angle on contact would pop the foot.
    float ankleDepth =
        glm::max(modelScale * glm::min(rig.leftAnkleHeight, rig.rightAnkleHeight), 1e-5f);
    float leftDepthRamp = glm::clamp(leftPenetration / ankleDepth, 0.f, 1.f);
    float rightDepthRamp = glm::clamp(rightPenetration / ankleDepth, 0.f, 1.f);
    float leftTiltWeight = leftWeight * glm::max(stationaryWeight, leftDepthRamp);
    float rightTiltWeight = rightWeight * glm::max(stationaryWeight, rightDepthRamp);

    // Partial weight blends the target back toward where the animation already put the foot.
    glm::vec3 leftTargetWorld(leftFootWorld.x, leftFootWorld.y + leftWeight * leftPenetration,
                              leftFootWorld.z);
    glm::vec3 rightTargetWorld(rightFootWorld.x, rightFootWorld.y + rightWeight * rightPenetration,
                               rightFootWorld.z);
    glm::vec3 leftTargetModel = glm::vec3(invModel * glm::vec4(leftTargetWorld, 1.f));
    glm::vec3 rightTargetModel = glm::vec3(invModel * glm::vec4(rightTargetWorld, 1.f));

    bool leftActive = leftWeight >= minWeight;
    bool rightActive = rightWeight >= minWeight;
    float leftOffset = leftTargetModel.y - jointPosition(skeleton, rig.left.ankle).y;
    float rightOffset = rightTargetModel.y - jointPosition(skeleton, rig.right.ankle).y;
    // The pelvis absorbs the shallowest correction; the legs bend off whatever difference is left.
    float pelvisOffset = leftActive && rightActive ? std::min(leftOffset, rightOffset)
                                                   : (leftActive ? leftOffset : rightOffset);

    // Range of pelvis heights from which a leg can still reach its target.
    auto reachInterval = [&](const LegBones& leg, float length, const glm::vec3& targetModel,
                             float& low, float& high) {
        glm::vec3 toTarget = targetModel - jointPosition(skeleton, leg.hip);
        float reach = length - 1e-3f;
        float horizontal = glm::length(glm::vec2(toTarget.x, toTarget.z));
        if (horizontal >= reach) return false;
        float span = std::sqrt(reach * reach - horizontal * horizontal);
        low = toTarget.y - span;
        high = toTarget.y + span;
        return true;
    };

    float lowestAllowed = std::numeric_limits<float>::lowest();
    float highestAllowed = std::numeric_limits<float>::max();
    float low = 0.f;
    float high = 0.f;
    if (leftActive && reachInterval(rig.left, leftLegLength, leftTargetModel, low, high)) {
        lowestAllowed = glm::max(lowestAllowed, low);
        highestAllowed = glm::min(highestAllowed, high);
    }
    if (rightActive && reachInterval(rig.right, rightLegLength, rightTargetModel, low, high)) {
        lowestAllowed = glm::max(lowestAllowed, low);
        highestAllowed = glm::min(highestAllowed, high);
    }
    if (lowestAllowed > highestAllowed) {
        float compromise = 0.5f * (lowestAllowed + highestAllowed);
        lowestAllowed = compromise;
        highestAllowed = compromise;
    }
    pelvisOffset = glm::clamp(pelvisOffset, lowestAllowed, highestAllowed);

    // Eased like the weights, so a change in which constraint wins doesn't jump the whole body.
    state.pelvisOffset = smoothToward(state.pelvisOffset, pelvisOffset, deltaTime);
    translateJoint(skeleton, rig.pelvis, glm::vec3(0.f, state.pelvisOffset, 0.f));
    forwardKinematics(skeleton);

    if (leftActive) TwoBoneIK::solve(skeleton, rig.left, leftTargetModel);
    if (rightActive) TwoBoneIK::solve(skeleton, rig.right, rightTargetModel);

    if (leftActive) alignFootToNormal(skeleton, rig.left.ankle, leftNormalModel, leftTiltWeight);
    if (rightActive)
        alignFootToNormal(skeleton, rig.right.ankle, rightNormalModel, rightTiltWeight);
    forwardKinematics(skeleton);
}

}  // namespace IKFootCorrector
