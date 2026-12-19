#pragma once

#include "character/AnimationModelLoader.hpp"

// Built with PoseUtils::makeSkeleton(), which sizes the poses and the evaluation order.
struct SkeletonComponent {
    std::vector<BoneInfo> bones;
    std::vector<glm::mat4> localPose;  // each bone relative to its parent, sampled from the clips
    std::vector<glm::mat4> modelPose;  // each bone in the character model's space, built by FK
    std::vector<int> evaluationOrder;  // bone IDs ordered so every parent precedes its children
    int rootBoneID = -1;
    glm::mat4 rootTransform{1.0f};  // the file's nodes above the root bone, carried into modelPose
    glm::vec3 pendingRootMotion{0.0f};
    glm::vec3 previousRootTranslation{0.0f};
    glm::vec3 previousRootDeltaPos{0.0f};
    glm::vec3 previousFromRootTranslation{0.0f};  // same baselines for the clip being blended out
    glm::vec3 previousFromRootDeltaPos{0.0f};
    int previousRootClipID = -1;
};
