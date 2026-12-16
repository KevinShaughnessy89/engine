#pragma once
#include <span>

#include "character/AnimationModelLoader.hpp"
#include "core/PrecompiledHeader.hpp"

// Cyclic coordinate descent over an arbitrary bone chain. Nothing here knows about legs: a chain is
// any ordered run of joints plus an effector, so an arm is the same call with different bones.
namespace CCDSolverIK {

inline glm::vec3 perpendicularComponent(const glm::vec3& v, const glm::vec3& unitAxis) {
    return v - glm::dot(v, unitAxis) * unitAxis;
}

// Minimal swing taking one unit direction onto another; identity when they are already colinear.
inline glm::mat3 rotationBetween(const glm::vec3& from, const glm::vec3& to) {
    glm::vec3 axis = glm::cross(from, to);
    float axisLength = glm::length(axis);
    if (axisLength < 1e-6f) return glm::mat3(1.f);
    return glm::mat3(
        glm::rotate(glm::mat4(1.f), std::atan2(axisLength, glm::dot(from, to)), axis / axisLength));
}

// Signed bend from an incoming segment to an outgoing one, measured about a hinge axis.
inline float hingeAngle(const glm::vec3& incoming, const glm::vec3& outgoing,
                        const glm::vec3& axis) {
    glm::vec3 a = perpendicularComponent(incoming, axis);
    glm::vec3 b = perpendicularComponent(outgoing, axis);
    if (glm::length(a) < 1e-5f || glm::length(b) < 1e-5f) return 0.f;
    a = glm::normalize(a);
    b = glm::normalize(b);
    return std::atan2(glm::dot(glm::cross(a, b), axis), glm::dot(a, b));
}

inline bool isInSubtree(const std::vector<BoneInfo>& bones, int boneID, int ancestorID) {
    for (int id = boneID; id != -1; id = bones[id].parentID) {
        if (id == ancestorID) return true;
    }
    return false;
}

inline void rotateSubtree(std::span<glm::mat4> skinMatrices, const std::vector<BoneInfo>& bones,
                          int rootBoneID, const glm::mat3& rotation, const glm::vec3& pivot) {
    for (int i = 0; i < (int)bones.size(); i++) {
        if (!isInSubtree(bones, i, rootBoneID)) continue;
        glm::mat4& bone = skinMatrices[i];
        glm::vec3 pivotOffset = glm::vec3(bone[3]) - pivot;
        bone = glm::mat4(rotation * glm::mat3(bone));
        bone[3] = glm::vec4(pivot + rotation * pivotOffset, 1.f);
    }
}

inline glm::mat4 bindGlobalTransform(const std::vector<BoneInfo>& bones, int boneID) {
    glm::mat4 transform(1.f);
    for (int id = boneID; id != -1; id = bones[id].parentID) {
        transform = bones[id].localBindTransform * transform;
    }
    return transform;
}

// A hinge pins the bone to one axis, which is what stops a knee or elbow inverting -- a
// hinge-limited joint physically cannot bend the wrong way, so no pole vector is needed.
struct Joint {
    int boneID = -1;
    bool isHinge = false;
    glm::vec3 localHingeAxis{0.f};
    float minAngle = -glm::radians(180.f);
    float maxAngle = glm::radians(180.f);
};

struct Chain {
    std::vector<Joint> joints;  // root-most first
    int effectorID = -1;
};

// Clamps a hinge back into range after it moves, measuring against the segment feeding into it.
inline void applyHingeLimit(std::span<glm::mat4> skinMatrices, const std::vector<BoneInfo>& bones,
                            const Chain& chain, int index) {
    const Joint& joint = chain.joints[index];
    int parentID = bones[joint.boneID].parentID;
    if (parentID == -1) return;

    int childID = index + 1 < (int)chain.joints.size() ? chain.joints[index + 1].boneID
                                                       : chain.effectorID;
    glm::vec3 pivot = glm::vec3(skinMatrices[joint.boneID][3]);
    glm::vec3 axis = glm::normalize(glm::mat3(skinMatrices[joint.boneID]) * joint.localHingeAxis);
    glm::vec3 incoming = pivot - glm::vec3(skinMatrices[parentID][3]);
    glm::vec3 outgoing = glm::vec3(skinMatrices[childID][3]) - pivot;

    float angle = hingeAngle(incoming, outgoing, axis);
    float clamped = glm::clamp(angle, joint.minAngle, joint.maxAngle);
    if (std::abs(clamped - angle) < 1e-6f) return;
    rotateSubtree(skinMatrices, bones, joint.boneID,
                  glm::mat3(glm::rotate(glm::mat4(1.f), clamped - angle, axis)), pivot);
}

// Sweeps tip to root repeatedly, each joint swinging the effector at the target and the next one up
// correcting whatever it left behind. Returns the distance still separating effector and target.
inline float solve(std::span<glm::mat4> skinMatrices, const std::vector<BoneInfo>& bones,
                   const Chain& chain, const glm::vec3& target, int maxIterations,
                   float tolerance) {
    if (chain.joints.empty() || chain.effectorID < 0) return 0.f;

    auto effectorPosition = [&]() { return glm::vec3(skinMatrices[chain.effectorID][3]); };

    float error = glm::length(target - effectorPosition());
    for (int iteration = 0; iteration < maxIterations && error > tolerance; iteration++) {
        for (int i = (int)chain.joints.size() - 1; i >= 0; i--) {
            const Joint& joint = chain.joints[i];
            glm::vec3 pivot = glm::vec3(skinMatrices[joint.boneID][3]);
            glm::vec3 toEffector = effectorPosition() - pivot;
            glm::vec3 toTarget = target - pivot;
            if (glm::length(toEffector) < 1e-5f || glm::length(toTarget) < 1e-5f) continue;

            if (joint.isHinge) {
                glm::vec3 axis =
                    glm::normalize(glm::mat3(skinMatrices[joint.boneID]) * joint.localHingeAxis);
                float angle = hingeAngle(toEffector, toTarget, axis);
                rotateSubtree(skinMatrices, bones, joint.boneID,
                              glm::mat3(glm::rotate(glm::mat4(1.f), angle, axis)), pivot);
                applyHingeLimit(skinMatrices, bones, chain, i);
            } else {
                glm::mat3 rotation = rotationBetween(glm::normalize(toEffector),
                                                     glm::normalize(toTarget));
                rotateSubtree(skinMatrices, bones, joint.boneID, rotation, pivot);
            }
        }
        error = glm::length(target - effectorPosition());
    }
    return error;
}

}  // namespace CCDSolverIK
