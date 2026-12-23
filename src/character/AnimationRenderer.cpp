#include "character/AnimationRenderer.hpp"

#include <algorithm>
#include <tracy/Tracy.hpp>

#include "character/HeadLookCorrector.hpp"
#include "character/IKFootCorrector.hpp"
#include "character/PoseUtils.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/FootIKRig.hpp"
#include "components/rendering/FootIKState.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "rendering/UniformUpdater.hpp"
#include "vehicle/VehicleManager.hpp"

namespace AnimationRenderer {

std::unordered_map<std::string, AnimationRegistry> registry;

}  // namespace AnimationRenderer

namespace {

bool isValidClip(const std::vector<AnimationClip>& clips, int clipID) {
    return clipID >= 0 && clipID < (int)clips.size();
}

// Wraps a looping clip's time; a one-shot holds just short of its last frame.
float advanceClipTime(const AnimationClip& clip, float rawTime) {
    return clip.loops ? fmod(rawTime, clip.duration) : std::min(rawTime, clip.duration - 1e-4f);
}

// Smoothstep so the crossfade eases in and out instead of changing pose velocity abruptly.
float blendFactor(const AnimationState& animationState) {
    if (!animationState.isBlending || animationState.blendDuration <= 0.0f) return 1.0f;
    return glm::smoothstep(0.0f, 1.0f, animationState.blendElapsed / animationState.blendDuration);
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
// Which axes become root motion vs. stay as cosmetic pose sway is per-clip (allowRootMotionX/Z).
glm::vec3 advanceRootStream(glm::vec3 current, bool looped, bool reseed, glm::vec3& previous,
                            glm::vec3& previousDelta, bool allowX, bool allowZ) {
    ZoneScoped;
    if (reseed) {
        previous = current;
        previousDelta = glm::vec3(0.0f);
        return glm::vec3(0.0f);
    }

    glm::vec3 delta = looped ? previousDelta
                             : glm::vec3(allowX ? current.x - previous.x : 0.0f, 0.0f,
                                         allowZ ? current.z - previous.z : 0.0f);
    previous = current;
    previousDelta = delta;
    return delta;
}

// The root translation left in the pose once the axes this clip turns into body motion are removed.
glm::vec3 withoutRootMotion(glm::vec3 translation, const AnimationClip& clip) {
    if (clip.allowRootMotionX) translation.x = 0.0f;
    if (clip.allowRootMotionZ) translation.z = 0.0f;
    return translation;
}

// Pipeline: sample localPose -> extract root motion -> FK -> foot IK -> skin matrices.
void computeSkinMatrices(SkeletonComponent& skeleton, const FootIKRig* footIKRig,
                         FootIKState* footIKState, const HeadLook* headLook,
                         const AnimationState& animationState,
                         bool activeLooped, bool fromLooped, std::span<glm::mat4> skinMatrices,
                         const glm::mat4& modelMatrix, bool isGrounded, float horizontalSpeed,
                         float deltaTime) {
    ZoneScoped;
    const int numBones = skeleton.bones.size();

    std::vector<glm::mat4>& localPose = skeleton.localPose;

    for (int i = 0; i < numBones; i++) {
        const BoneInfo& bone = skeleton.bones[i];

        // expensive, in the future map to channel indices instead of searching by name each frame
        localPose[i] = sampleBlendedChannels(animationState, bone.name, bone.localBindTransform);
    }

    // Root motion: move the character's body by whichever root-bone axes the active clip allows
    // (AnimationClip::allowRootMotionX/Z), consumed by KinematicController::updateBody. Y (hip
    // bob) and any disallowed axis stay in the pose, so they move the mesh but not the body the
    // camera follows.
    const int rootID = skeleton.rootBoneID;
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

        const AnimationClip& activeClip = animationState.clips[animationState.activeClipID];
        glm::vec3 activeTranslation =
            sampleRootTranslation(animationState, animationState.activeClipID, rootName, rootBind,
                                  animationState.currentTime);
        glm::vec3 delta =
            advanceRootStream(activeTranslation, activeLooped, transitionStarted,
                              skeleton.previousRootTranslation, skeleton.previousRootDeltaPos,
                              activeClip.allowRootMotionX, activeClip.allowRootMotionZ);
        glm::vec3 poseTranslation = withoutRootMotion(activeTranslation, activeClip);

        if (animationState.isBlending) {
            const AnimationClip& fromClip = animationState.clips[animationState.fromClipID];
            glm::vec3 fromTranslation =
                sampleRootTranslation(animationState, animationState.fromClipID, rootName, rootBind,
                                      animationState.fromTime);
            glm::vec3 fromDelta = advanceRootStream(
                fromTranslation, fromLooped, false, skeleton.previousFromRootTranslation,
                skeleton.previousFromRootDeltaPos, fromClip.allowRootMotionX,
                fromClip.allowRootMotionZ);
            delta = glm::mix(fromDelta, delta, blendFactor(animationState));
            poseTranslation = glm::mix(withoutRootMotion(fromTranslation, fromClip),
                                       poseTranslation, blendFactor(animationState));
        }

        skeleton.pendingRootMotion += delta;
        skeleton.previousRootClipID = animationState.activeClipID;

        // Each clip drops its own axes before blending: using the active clip's alone would bring
        // back the outgoing clip's travel (e.g. Strafe's X under Idle) as a sideways pop.
        localPose[rootID][3].x = poseTranslation.x;
        localPose[rootID][3].z = poseTranslation.z;
    }

    PoseUtils::forwardKinematics(skeleton);

    if (footIKRig && footIKState) {
        IKFootCorrector::IKFootCorrect(skeleton, *footIKRig, *footIKState, modelMatrix, isGrounded,
                                       horizontalSpeed, deltaTime);
    }

    // After foot IK, which reruns forward kinematics from localPose, so the turn survives it.
    if (headLook) HeadLookCorrector::applyHeadLook(skeleton, *headLook);

    // The offset (inverse bind) matrix takes a vertex into bone space; modelPose takes it back out.
    for (int i = 0; i < numBones; i++) {
        skinMatrices[i] = skeleton.modelPose[i] * skeleton.bones[i].offsetMatrix;
    }
}

}  // namespace

namespace AnimationRenderer {

void startClipTransition(AnimationState& animationState, int nextClipID) {
    ZoneScoped;
    const std::vector<AnimationClip>& clips = animationState.clips;
    if (!isValidClip(clips, nextClipID)) return;

    const int previousClipID = animationState.activeClipID;
    const float previousTime = animationState.currentTime;

    animationState.activeClipID = nextClipID;
    animationState.blendDuration = animationState.blendDurationRequest;

    // The outgoing clip keeps advancing at full speed through the whole blend window (see the
    // comment in updateAnimationState), which is unnoticeable for a multi-second Walk/Run clip
    // but on a short clip (e.g. Strafe) can play through a big chunk of its own cycle during the
    // fade -- cap the blend so it never eats more than a quarter of either clip's duration.
    if (isValidClip(clips, previousClipID)) {
        float shorterDuration =
            std::min(clips[previousClipID].duration, clips[nextClipID].duration);
        animationState.blendDuration =
            std::min(animationState.blendDuration, shorterDuration * 0.25f);
    }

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
    // locomotion swap instead of crossfading into the opposite stride. Idle has no stride to
    // match against, so phase-remapping into/out of it just lands at an arbitrary point in the
    // other clip's loop -- skip it and start that clip at its own frame zero instead.
    // A one-shot has no phase to match either, so a clip entering or leaving one starts at zero.
    bool touchesIdle = clips[previousClipID].name == "Idle" || clips[nextClipID].name == "Idle" ||
                       !clips[previousClipID].loops || !clips[nextClipID].loops;
    const float previousDuration = clips[previousClipID].duration;
    animationState.currentTime = (!touchesIdle && previousDuration > 0.0f)
                                     ? previousTime / previousDuration * clips[nextClipID].duration
                                     : 0.0f;
}

void updateAnimationState(float deltaTime, GLuint ssbo) {
    ZoneScoped;
    auto view = Registry.view<AnimationState, SkeletonComponent>();

    // Skeletons are packed back to back, so neither bones nor entities have a fixed limit.
    std::vector<glm::mat4> allSkinMatrices;

    for (auto entity : view) {
        auto& animationState = view.get<AnimationState>(entity);
        auto& skeleton = view.get<SkeletonComponent>(entity);

        // The controller writes clipID as a request; a change means crossfade, not a snap.
        if (animationState.clipID != animationState.activeClipID)
            startClipTransition(animationState, animationState.clipID);
        if (!isValidClip(animationState.clips, animationState.activeClipID)) {
            animationState.skinSlot = -1;
            continue;
        }

        const float step = deltaTime * animationState.playbackSpeed;
        const AnimationClip& activeClip = animationState.clips[animationState.activeClipID];
        float rawTime = animationState.currentTime + step;
        animationState.currentTime = advanceClipTime(activeClip, rawTime);
        bool activeLooped = activeClip.loops && rawTime >= activeClip.duration;

        // The outgoing clip has to keep playing at the same rate, or its half of the crossfade
        // freezes mid-stride and trades the pop for a stutter.
        bool fromLooped = false;
        if (animationState.isBlending) {
            const AnimationClip& fromClip = animationState.clips[animationState.fromClipID];
            float rawFromTime = animationState.fromTime + step;
            animationState.fromTime = advanceClipTime(fromClip, rawFromTime);
            fromLooped = fromClip.loops && rawFromTime >= fromClip.duration;
        }

        animationState.skinSlot = static_cast<int>(allSkinMatrices.size());
        allSkinMatrices.resize(allSkinMatrices.size() + skeleton.bones.size(), glm::mat4(1.0f));
        std::span<glm::mat4> skinMatricesSpan(allSkinMatrices.data() + animationState.skinSlot,
                                              skeleton.bones.size());
        glm::mat4 modelMatrix = UniformUpdater::calculateModelMatrix(entity);

        // Without a body there's no motion to read, so leave the solver on its penetration
        // fallback.
        bool isGrounded = true;
        float horizontalSpeed = std::numeric_limits<float>::max();
        if (const auto* body = Registry.try_get<KinematicBody>(entity)) {
            isGrounded = body->isGrounded;
            horizontalSpeed = glm::length(glm::vec2(body->velocity.x, body->velocity.z));
        }

        // A rider's feet aren't on the ground, so they shouldn't reach for it.
        const FootIKRig* footIKRig =
            Vehicles.isRider(entity) ? nullptr : Registry.try_get<FootIKRig>(entity);
        computeSkinMatrices(skeleton, footIKRig,
                            Registry.try_get<FootIKState>(entity), Registry.try_get<HeadLook>(entity),
                            animationState, activeLooped,
                            fromLooped, skinMatricesSpan, modelMatrix, isGrounded, horizontalSpeed,
                            deltaTime);

        // Advanced after sampling so the first blended frame lands at factor 0, matching the pose
        // the previous frame already rendered.
        if (animationState.isBlending) {
            animationState.blendElapsed += deltaTime;
            if (animationState.blendElapsed >= animationState.blendDuration) {
                animationState.isBlending = false;
                animationState.fromClipID = -1;
            }
        }
    }

    if (allSkinMatrices.empty()) return;

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
    glBufferData(GL_SHADER_STORAGE_BUFFER, allSkinMatrices.size() * sizeof(glm::mat4),
                 allSkinMatrices.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

int findBone(entt::entity entity, const std::string& name) {
    const auto* skeleton = Registry.try_get<SkeletonComponent>(entity);
    if (!skeleton) return -1;
    for (const BoneInfo& bone : skeleton->bones) {
        if (bone.name == name) return bone.ID;
    }
    return -1;
}

std::optional<glm::mat4> getBoneWorldTransform(entt::entity entity, int boneID) {
    const auto* skeleton = Registry.try_get<SkeletonComponent>(entity);
    if (!skeleton || boneID < 0 || boneID >= (int)skeleton->modelPose.size()) return std::nullopt;
    return UniformUpdater::calculateModelMatrix(entity) * skeleton->modelPose[boneID];
}

}  // namespace AnimationRenderer
