#pragma once

#include "components/rendering/AnimationClip.hpp"
#include "core/Core.hpp"
#include "entt-main/src/entt/entt.hpp"

struct AnimationState;
struct AnimationRegistry {
    std::vector<AnimationClip> clips;
    std::unordered_map<std::string, int> nameToID;
};

namespace AnimationRenderer {

extern int MAX_BONES_PER_SKELETON;
extern int MAX_ANIMATED_ENTITIES;

extern std::unordered_map<std::string, AnimationRegistry> registry;

void updateAnimationState(float deltaTime, GLuint ssbo);
void startClipTransition(AnimationState& animationState, int nextClipID);

// Bone ID by name (as stored in the skeleton, without the Mixamo prefix), or -1 if there's none.
int findBone(entt::entity entity, const std::string& name);
// The bone's pose from the last animation update, in world space; empty without a skeleton.
std::optional<glm::mat4> getBoneWorldTransform(entt::entity entity, int boneID);

}  // namespace AnimationRenderer
