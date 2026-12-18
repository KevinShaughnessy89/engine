#pragma once

#include <optional>

#include "character/IKFootCorrector.hpp"
#include "character/PoseUtils.hpp"
#include "components/rendering/HeadLook.hpp"
#include "components/rendering/SkeletonComponent.hpp"

// Replaces the head's animated orientation with the one HeadLook asks for.
namespace HeadLookCorrector {

inline std::optional<HeadLook> buildHeadLook(const std::vector<BoneInfo>& bones) {
    for (const BoneInfo& bone : bones) {
        if (bone.name != "Head") continue;
        HeadLook look;
        look.headBone = bone.ID;
        look.bindRotation = glm::mat3(IKFootCorrector::bindModelTransform(bones, bone.ID));
        return look;
    }
    return std::nullopt;
}

// The head keeps the position the spine animation gives it; its children follow the new turn.
inline void applyHeadLook(SkeletonComponent& skeleton, const HeadLook& look) {
    glm::mat4 head(glm::mat3_cast(look.rotation) * look.bindRotation);
    head[3] = skeleton.modelPose[look.headBone][3];
    PoseUtils::setJointModelTransform(skeleton, look.headBone, head);
    PoseUtils::forwardKinematics(skeleton);
}

}  // namespace HeadLookCorrector
