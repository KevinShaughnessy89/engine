#pragma once

#include <numeric>

#include "components/rendering/SkeletonComponent.hpp"
#include "core/PrecompiledHeader.hpp"

// localPose: bones relative to their parent. modelPose: bones in the character model's space.
// IK reads joint positions from modelPose, writes corrections into localPose, then reruns FK.
namespace PoseUtils {

// Bone IDs sorted by depth, so a bone's parent is always evaluated before the bone itself.
inline std::vector<int> buildEvaluationOrder(const std::vector<BoneInfo>& bones) {
    std::vector<int> depth(bones.size(), 0);
    for (int i = 0; i < (int)bones.size(); i++) {
        for (int id = bones[i].parentID; id != -1; id = bones[id].parentID) depth[i]++;
    }
    std::vector<int> order(bones.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return depth[a] < depth[b]; });
    return order;
}

inline SkeletonComponent makeSkeleton(std::vector<BoneInfo> bones) {
    SkeletonComponent skeleton;
    skeleton.localPose.assign(bones.size(), glm::mat4(1.f));
    skeleton.modelPose.assign(bones.size(), glm::mat4(1.f));
    skeleton.evaluationOrder = buildEvaluationOrder(bones);
    for (const BoneInfo& bone : bones) {
        if (bone.parentID == -1) {
            skeleton.rootBoneID = bone.ID;
            break;
        }
    }
    skeleton.bones = std::move(bones);
    return skeleton;
}

// Forward kinematics: rebuilds every bone's modelPose from its parent's modelPose and its localPose.
inline void forwardKinematics(SkeletonComponent& skeleton) {
    for (int id : skeleton.evaluationOrder) {
        int parentID = skeleton.bones[id].parentID;
        skeleton.modelPose[id] = parentID == -1
                                     ? skeleton.rootTransform * skeleton.localPose[id]
                                     : skeleton.modelPose[parentID] * skeleton.localPose[id];
    }
}

inline glm::vec3 jointPosition(const SkeletonComponent& skeleton, int boneID) {
    return glm::vec3(skeleton.modelPose[boneID][3]);
}

// Stores a new model-space transform for one joint as the equivalent parent-relative transform.
inline void setJointModelTransform(SkeletonComponent& skeleton, int boneID,
                                   const glm::mat4& modelTransform) {
    int parentID = skeleton.bones[boneID].parentID;
    skeleton.localPose[boneID] = parentID == -1
                                     ? glm::inverse(skeleton.rootTransform) * modelTransform
                                     : glm::inverse(skeleton.modelPose[parentID]) * modelTransform;
}

// Rotates a joint about its own position; its children follow on the next forwardKinematics().
inline void rotateJoint(SkeletonComponent& skeleton, int boneID, const glm::quat& rotation) {
    glm::mat4 rotated = glm::mat4(glm::mat3_cast(rotation) * glm::mat3(skeleton.modelPose[boneID]));
    rotated[3] = skeleton.modelPose[boneID][3];
    setJointModelTransform(skeleton, boneID, rotated);
}

// Moves a joint by a model-space offset; its children follow on the next forwardKinematics().
inline void translateJoint(SkeletonComponent& skeleton, int boneID, const glm::vec3& offset) {
    glm::mat4 moved = skeleton.modelPose[boneID];
    moved[3] += glm::vec4(offset, 0.f);
    setJointModelTransform(skeleton, boneID, moved);
}

}  // namespace PoseUtils
