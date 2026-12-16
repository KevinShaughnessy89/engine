#include "character/AnimationRenderer.hpp"

#include <algorithm>

#include "IKFootCorrector.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "rendering/UniformUpdater.hpp"

namespace AnimationRenderer {

int MAX_BONES_PER_SKELETON = 100;
int MAX_ANIMATED_ENTITIES = 64;

std::unordered_map<std::string, AnimationRegistry> registry;

}  // namespace AnimationRenderer

namespace {

bool isValidClip(const std::vector<AnimationClip>& clips, int clipID) {
    return clipID >= 0 && clipID < (int)clips.size();
}

// Smoothstep so the crossfade eases in and out instead of changing pose velocity abruptly.
float blendFactor(const AnimationState& animationState) {
    if (!animationState.isBlending || animationState.blendDuration <= 0.0f) return 1.0f;
    return glm::smoothstep(0.0f, 1.0f,
                           animationState.blendElapsed / animationState.blendDuration);
}

glm::vec3 interpolatePosition(const std::vector<Vec3Key>& keys, float time) {
    if (keys.size() == 1) return keys[0].value;

    int nextIndex = 0;
    for (int i = 0; i < (int)keys.size(); i++) {
        if (time < keys[i].time) {
            nextIndex = i;
            break;
        }
        nextIndex = (int)keys.size() - 1;
    }

    int prevIndex = std::max(0, nextIndex - 1);

    if (prevIndex == nextIndex)
        return keys[prevIndex].value;  // t before first key, or only one usable key

    float t0 = keys[prevIndex].time;
    float t1 = keys[nextIndex].time;

    float factor = (time - t0) / (t1 - t0);
    factor = std::clamp(factor, 0.0f, 1.0f);
    return glm::mix(keys[prevIndex].value, keys[nextIndex].value, factor);
}

glm::quat interpolateRotation(const std::vector<QuatKey>& keys, float time) {
    if (keys.size() == 1) return keys[0].value;

    int nextIndex = 0;
    for (int i = 0; i < (int)keys.size(); i++) {
        if (time < keys[i].time) {
            nextIndex = i;
            break;
        }
        nextIndex = (int)keys.size() - 1;
    }
    int prevIndex = std::max(nextIndex - 1, 0);

    if (prevIndex == nextIndex) return keys[prevIndex].value;

    float t0 = keys[prevIndex].time;
    float t1 = keys[nextIndex].time;
    float factor = glm::clamp((time - t0) / (t1 - t0), 0.0f, 1.0f);

    return glm::slerp(keys[prevIndex].value, keys[nextIndex].value, factor);
}

glm::vec3 interpolateScale(const std::vector<ScaleKey>& keys, float time) {
    if (keys.size() == 1) return keys[0].value;

    int nextIndex = 0;
    for (int i = 0; i < (int)keys.size(); i++) {
        if (time < keys[i].time) {
            nextIndex = i;
            break;
        }
        nextIndex = (int)keys.size() - 1;
    }
    int prevIndex = std::max(nextIndex - 1, 0);

    if (prevIndex == nextIndex) return keys[prevIndex].value;

    float t0 = keys[prevIndex].time;
    float t1 = keys[nextIndex].time;
    float factor = glm::clamp((time - t0) / (t1 - t0), 0.0f, 1.0f);

    return glm::mix(keys[prevIndex].value, keys[nextIndex].value, factor);
}

glm::mat4 sampleChannel(const AnimationChannel& channel, float time) {
    glm::vec3 pos = interpolatePosition(channel.positionKeys, time);  // lerp
    glm::quat rot = interpolateRotation(channel.rotationKeys, time);  // slerp
    glm::vec3 scale = interpolateScale(channel.scaleKeys, time);      // lerp

    glm::mat4 T = glm::translate(glm::mat4(1.0f), pos);
    glm::mat4 R = glm::mat4_cast(rot);
    glm::mat4 S = glm::scale(glm::mat4(1.0f), scale);

    return T * R * S;
}

glm::mat4 sampleBlendedChannels(const AnimationState& animationState, const std::string& boneName,
                                const glm::mat4& localBindTransform) {
    const std::vector<AnimationClip>& clips = animationState.clips;
    auto channelFor = [&](int clipID) -> const AnimationChannel* {
        if (!isValidClip(clips, clipID)) return nullptr;
        auto channelIt = clips[clipID].channels.find(boneName);
        return channelIt != clips[clipID].channels.end() ? &channelIt->second : nullptr;
    };

    const AnimationChannel* to = channelFor(animationState.activeClipID);
    if (!animationState.isBlending)
        return to ? sampleChannel(*to, animationState.currentTime) : localBindTransform;

    const AnimationChannel* from = channelFor(animationState.fromClipID);
    if (!from && !to) return localBindTransform;
    if (!from) return sampleChannel(*to, animationState.currentTime);
    if (!to) return sampleChannel(*from, animationState.fromTime);

    const float fromTime = animationState.fromTime;
    const float toTime = animationState.currentTime;
    const float factor = blendFactor(animationState);

    glm::vec3 position = glm::mix(interpolatePosition(from->positionKeys, fromTime),
                                  interpolatePosition(to->positionKeys, toTime), factor);
    glm::quat rotation = glm::slerp(interpolateRotation(from->rotationKeys, fromTime),
                                    interpolateRotation(to->rotationKeys, toTime), factor);
    glm::vec3 scale = glm::mix(interpolateScale(from->scaleKeys, fromTime),
                               interpolateScale(to->scaleKeys, toTime), factor);

    return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) *
           glm::scale(glm::mat4(1.0f), scale);
}

// Root motion is derived per clip and then blended, since the delta of a crossfaded root
// translation would be contaminated by the crossfade itself rather than by the clip's own motion.
glm::vec3 sampleRootTranslation(const AnimationState& animationState, int clipID,
                                const std::string& boneName, const glm::mat4& localBindTransform,
                                float time) {
    if (isValidClip(animationState.clips, clipID)) {
        const auto& channels = animationState.clips[clipID].channels;
        auto channelIt = channels.find(boneName);
        if (channelIt != channels.end())
            return interpolatePosition(channelIt->second.positionKeys, time);
    }
    return glm::vec3(localBindTransform[3]);
}

// A wrapped clip has no meaningful key-to-key delta, so reuse the last one; a reseeding stream
// (the frame a transition starts) emits nothing and just re-baselines.
glm::vec3 advanceRootStream(glm::vec3 current, bool looped, bool reseed, glm::vec3& previous,
                            glm::vec3& previousDelta) {
    if (reseed) {
        previous = current;
        previousDelta = glm::vec3(0.0f);
        return glm::vec3(0.0f);
    }

    glm::vec3 delta = looped ? previousDelta
                             : glm::vec3(current.x - previous.x, 0.0f, current.z - previous.z);
    previous = current;
    previousDelta = delta;
    return delta;
}

void computeSkinMatrices(SkeletonComponent& skeleton, const AnimationState& animationState,
                         bool activeLooped, bool fromLooped, std::span<glm::mat4> skinMatrices,
                         const glm::mat4& modelMatrix, bool isGrounded, float horizontalSpeed) {
    const int numBones = skeleton.bones.size();

    std::vector<glm::mat4>& M_anim = skeleton.animatedTransforms;

    for (int i = 0; i < numBones; i++) {
        const BoneInfo& bone = skeleton.bones[i];

        // expensive, in the future map to channel indices instead of searching by name each frame
        M_anim[i] = sampleBlendedChannels(animationState, bone.name, bone.localBindTransform);
    }

    // Root motion: fold the root bone's clip-space XZ translation into a world-space delta
    // (consumed by KinematicController::updateBody) instead of letting it move the mesh in
    // place, so the character's position, not just its skin, tracks the clip. Y is left
    // untouched in the skin -- it's the rig's hip height/bob, not horizontal motion, and vertical
    // position is already owned by gravity/grounding in KinematicController.
    const int rootID = skeleton.parentBoneID;
    if (rootID != -1) {
        const std::string& rootName = skeleton.bones[rootID].name;
        const glm::mat4& rootBind = skeleton.bones[rootID].localBindTransform;

        // The outgoing clip's baseline is whatever the active stream held last frame, so handing
        // it over keeps its delta continuous across the swap instead of differencing two clips.
        bool transitionStarted = skeleton.previousRootClipID != animationState.activeClipID;
        if (transitionStarted) {
            skeleton.previousFromRootTranslation = skeleton.previousRootTranslation;
            skeleton.previousFromRootDeltaPos = skeleton.previousRootDeltaPos;
        }

        glm::vec3 activeTranslation = sampleRootTranslation(
            animationState, animationState.activeClipID, rootName, rootBind,
            animationState.currentTime);
        glm::vec3 delta =
            advanceRootStream(activeTranslation, activeLooped, transitionStarted,
                              skeleton.previousRootTranslation, skeleton.previousRootDeltaPos);

        if (animationState.isBlending) {
            glm::vec3 fromTranslation =
                sampleRootTranslation(animationState, animationState.fromClipID, rootName, rootBind,
                                      animationState.fromTime);
            glm::vec3 fromDelta = advanceRootStream(fromTranslation, fromLooped, false,
                                                    skeleton.previousFromRootTranslation,
                                                    skeleton.previousFromRootDeltaPos);
            delta = glm::mix(fromDelta, delta, blendFactor(animationState));
        }

        skeleton.pendingRootMotion += delta;
        skeleton.previousRootClipID = animationState.activeClipID;

        // Zero only the horizontal translation so it isn't baked into the skin a second time.
        M_anim[rootID][3].x = 0.0f;
        M_anim[rootID][3].z = 0.0f;
    }

    // skinMatrices doubles as scratch space for the global animated transforms (G_anim)
    // before being turned into the final skin matrices in the second pass below.
    int leftFootIdx = -1, rightFootIdx = -1, leftKneeIdx = -1, rightKneeIdx = -1, leftHipIdx = -1,
        rightHipIdx = -1;
    for (int i = 0; i < numBones; i++) {
        const BoneInfo& bone = skeleton.bones[i];
        if (bone.name == "LeftFoot") leftFootIdx = i;
        if (bone.name == "RightFoot") rightFootIdx = i;
        if (bone.name == "LeftLeg") leftKneeIdx = i;
        if (bone.name == "RightLeg") rightKneeIdx = i;
        if (bone.name == "LeftUpLeg") leftHipIdx = i;
        if (bone.name == "RightUpLeg") rightHipIdx = i;
        skinMatrices[i] = bone.parentID == -1 ? M_anim[i] : skinMatrices[bone.parentID] * M_anim[i];
    }

    IKFootCorrector::IKFootCorrect(skinMatrices, skeleton.bones, leftFootIdx, rightFootIdx,
                                   leftKneeIdx, rightKneeIdx, leftHipIdx, rightHipIdx, modelMatrix,
                                   isGrounded, horizontalSpeed);

    for (int i = 0; i < numBones; i++) {
        skinMatrices[i] = skinMatrices[i] * skeleton.bones[i].offsetMatrix;
    }
}

}  // namespace

namespace AnimationRenderer {

void startClipTransition(AnimationState& animationState, int nextClipID) {
    const std::vector<AnimationClip>& clips = animationState.clips;
    if (!isValidClip(clips, nextClipID)) return;

    const int previousClipID = animationState.activeClipID;
    const float previousTime = animationState.currentTime;

    animationState.activeClipID = nextClipID;
    animationState.blendDuration = animationState.blendDurationRequest;

    // Nothing to crossfade from on the very first clip, so start it cold at its own frame zero.
    if (!isValidClip(clips, previousClipID) || animationState.blendDuration <= 0.0f) {
        animationState.fromClipID = -1;
        animationState.isBlending = false;
        animationState.currentTime = 0.0f;
        return;
    }

    animationState.fromClipID = previousClipID;
    animationState.fromTime = previousTime;
    animationState.blendElapsed = 0.0f;
    animationState.isBlending = true;

    // Enter the new clip at the same normalized phase, so a planted foot stays planted across a
    // locomotion swap instead of crossfading into the opposite stride.
    const float previousDuration = clips[previousClipID].duration;
    animationState.currentTime =
        previousDuration > 0.0f ? previousTime / previousDuration * clips[nextClipID].duration
                                : 0.0f;
}

void updateAnimationState(float deltaTime, GLuint ssbo) {
    auto view = Registry.view<AnimationState, SkeletonComponent>();

    std::vector<glm::mat4> allSkinMatrices(
        AnimationRenderer::MAX_BONES_PER_SKELETON * AnimationRenderer::MAX_ANIMATED_ENTITIES,
        glm::mat4(1.0f));

    int entityIndex = 0;
    for (auto entity : view) {
        auto& animationState = view.get<AnimationState>(entity);
        auto& skeleton = view.get<SkeletonComponent>(entity);

        // The controller writes clipID as a request; a change means crossfade, not a snap.
        if (animationState.clipID != animationState.activeClipID)
            startClipTransition(animationState, animationState.clipID);
        if (!isValidClip(animationState.clips, animationState.activeClipID)) continue;

        const float step = deltaTime * animationState.playbackSpeed;
        const AnimationClip& activeClip = animationState.clips[animationState.activeClipID];
        float rawTime = animationState.currentTime + step;
        animationState.currentTime = fmod(rawTime, activeClip.duration);
        bool activeLooped = rawTime >= activeClip.duration;

        // The outgoing clip has to keep playing at the same rate, or its half of the crossfade
        // freezes mid-stride and trades the pop for a stutter.
        bool fromLooped = false;
        if (animationState.isBlending) {
            const AnimationClip& fromClip = animationState.clips[animationState.fromClipID];
            float rawFromTime = animationState.fromTime + step;
            animationState.fromTime = fmod(rawFromTime, fromClip.duration);
            fromLooped = rawFromTime >= fromClip.duration;
        }

        animationState.skinSlot = entityIndex;

        glm::mat4* slice =
            allSkinMatrices.data() + entityIndex * AnimationRenderer::MAX_BONES_PER_SKELETON;
        std::span<glm::mat4> skinMatricesSpan(slice, skeleton.bones.size());
        glm::mat4 modelMatrix = UniformUpdater::calculateModelMatrix(entity);

        // Without a body there's no motion to read, so leave the solver on its penetration fallback.
        bool isGrounded = true;
        float horizontalSpeed = std::numeric_limits<float>::max();
        if (const auto* body = Registry.try_get<KinematicBody>(entity)) {
            isGrounded = body->isGrounded;
            horizontalSpeed = glm::length(glm::vec2(body->velocity.x, body->velocity.z));
        }

        computeSkinMatrices(skeleton, animationState, activeLooped, fromLooped, skinMatricesSpan,
                            modelMatrix, isGrounded, horizontalSpeed);

        // Advanced after sampling so the first blended frame lands at factor 0, matching the pose
        // the previous frame already rendered.
        if (animationState.isBlending) {
            animationState.blendElapsed += deltaTime;
            if (animationState.blendElapsed >= animationState.blendDuration) {
                animationState.isBlending = false;
                animationState.fromClipID = -1;
            }
        }

        entityIndex++;
    }

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, allSkinMatrices.size() * sizeof(glm::mat4),
                    allSkinMatrices.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

}  // namespace AnimationRenderer
