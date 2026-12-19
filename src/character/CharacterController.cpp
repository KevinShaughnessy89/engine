#include "CharacterController.hpp"

#include <glm/gtc/random.hpp>

#include "audio/AudioController.hpp"
#include "character/Vitals.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/FootIKRig.hpp"
#include "components/rendering/HeadLook.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/ViewState.hpp"
#include "rendering/CameraConstants.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/TextureManager.hpp"
#include "rendering/UniformUpdater.hpp"

entt::entity CharacterController::activeCharacter = entt::null;

void CharacterController::setActiveCharacter(entt::entity character) {
    activeCharacter = character;
}
// body.speed is tuned as a units/second value for KinematicResolver's collision step clamping
// (see KinematicResolver.cpp), not as an animation multiplier -- baseWalkSpeed converts it into a
// playbackSpeed ratio so 1.0 corresponds to the Walk clip's natural (default) speed.
constexpr float baseWalkSpeed = 4000.0f;

namespace {
bool isJumpClip(const AnimationState& animationState, int clipID) {
    return clipID >= 0 && clipID < (int)animationState.clips.size() &&
           animationState.clips[clipID].name.starts_with("Jump-");
}
}  // namespace

void CharacterController::update(float deltaTime) {
    auto [body, animationState] = Registry.get<KinematicBody, AnimationState>(activeCharacter);

    const int idleID = animationState.nameToID["Idle"];
    int nextClipID = idleID;

    // Leaves the ground carrying whatever sideways speed the body had; the clip depends on whether
    // it was moving, and on the run/walk toggle.
    int takeoffClipID = -1;
    if (body.jumpRequested && body.isGrounded) {
        body.verticalVelocity =
            std::sqrt(2.0f * -CameraConstants::gravity * CameraConstants::jumpHeight *
                      SnowTrail::wadingSpeed);
        body.airVelocity = glm::vec3(body.velocity.x, 0.0f, body.velocity.z);
        body.isGrounded = false;
        body.wasGrounded = false;
        const char* jumpClip = body.moveInput == glm::ivec2(0) ? "Jump-Idle"
                               : body.movementState == MovementState::RUN        ? "Jump-Run"
                                                                                  : "Jump-Walk";
        takeoffClipID = animationState.nameToID[jumpClip];
    }
    body.jumpRequested = false;

    // There are no diagonal clips, so the body turns and the forward or backward clip carries it.
    if (body.isGrounded) {
        body.travelYawTarget = glm::radians(-45.0f * body.moveInput.x * body.moveInput.y);
    }

    if (!body.isGrounded) {
        // Keeps the clip it took off with; a fall with no jump gets the standing one.
        nextClipID = takeoffClipID != -1                                ? takeoffClipID
                     : isJumpClip(animationState, animationState.clipID) ? animationState.clipID
                                                                         : animationState.nameToID["Jump-Idle"];
        animationState.playbackSpeed = 1.0f;
    } else if (body.moveInput != glm::ivec2(0)) {
        std::string clipName;
        if (body.moveInput.y == 0) {
            clipName = body.moveInput.x < 0 ? "Strafe-Left" : "Strafe-Right";
        } else {
            clipName = body.movementState == MovementState::RUN ? "Run-" : "Walk-";
            clipName += body.moveInput.y > 0 ? "Forwards" : "Backwards";
        }
        nextClipID = animationState.nameToID[clipName];
        animationState.playbackSpeed = body.speed / baseWalkSpeed * SnowTrail::wadingSpeed;
    } else {
        animationState.playbackSpeed = 1.0f;
    }

    // Locomotion swaps share a stride and phase-match, so they need far less crossfade than
    // easing in or out of Idle, where the whole body pose changes.
    animationState.blendDurationRequest =
        (isJumpClip(animationState, animationState.clipID) || isJumpClip(animationState, nextClipID))
            ? 0.12f
            : (animationState.clipID == idleID || nextClipID == idleID) ? 0.2f : 0.08f;
    animationState.clipID = nextClipID;
    animationState.looping = true;

    if (auto* headLook = Registry.try_get<HeadLook>(activeCharacter)) {
        // The turn of the camera relative to the body, re-expressed in the mesh's own axes.
        glm::quat meshOffset(1.0f, 0.0f, 0.0f, 0.0f);
        if (auto* renderable = Registry.try_get<Renderable>(activeCharacter)) {
            meshOffset = glm::angleAxis(glm::radians(renderable->forwardOffsetDegrees),
                                        CameraConstants::WORLD_UP_AXIS);
        }
        const glm::quat& camera = Registry.get<ViewState>(CameraController::activeCamera).orientation;
        headLook->rotation = glm::inverse(meshOffset) * glm::inverse(body.orientation) * camera *
                             meshOffset;
    }
}

void CharacterController::checkFootStep() {
    const auto* rig = Registry.try_get<FootIKRig>(activeCharacter);
    if (!rig) return;
    const auto& skeleton = Registry.get<SkeletonComponent>(activeCharacter);
    auto& body = Registry.get<KinematicBody>(activeCharacter);
    const glm::mat4 model = UniformUpdater::calculateModelMatrix(activeCharacter);

    for (bool isLeft : {true, false}) {
        const LegBones& leg = isLeft ? rig->left : rig->right;
        if (leg.ankle < 0) continue;
        bool& contact = isLeft ? body.leftFootContact : body.rightFootContact;
        bool& contactPrevious =
            isLeft ? body.leftFootContactPrevious : body.rightFootContactPrevious;

        const glm::vec3 foot(model * skeleton.modelPose[leg.ankle][3]);
        float ground = 0.0f;
        if (!Chunks.sampleBakedHeight(foot.x, foot.z, ground)) continue;
        const float ankleHeight = glm::length(glm::vec3(model[0])) *
                                  (isLeft ? rig->leftAnkleHeight : rig->rightAnkleHeight);
        const float soleHeight = foot.y - ankleHeight - ground;

        // The gap between landing and lifting heights keeps a wobbling foot from stepping twice.
        contactPrevious = contact;
        contact = soleHeight < (contact ? 0.09f : 0.04f);
        if (!contact || contactPrevious) continue;

        const glm::vec3 normal = Chunks.sampleBakedNormal(foot.x, foot.z);
        const float aboveSea = DebugState::showWater ? ground - DebugState::seaLevel : 1.0e9f;
        const float snowDepth = SnowTrail::fallenDepth(foot.x, foot.z, ground);

        // Repeats terrain.frag's puddle formula, so change both together.
        float puddle = 0.0f;
        const float levelGround = glm::smoothstep(0.985f, 0.997f, normal.y);
        if (Weather::wetness > 0.0f && levelGround > 0.0f && snowDepth < 0.02f) {
            // The bump texture's fourth mip is about as blurred as the shader reads it up close.
            static int bumpSize = 0;
            static std::vector<uint8_t> bumps;
            if (bumps.empty()) {
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D,
                              Textures.getTexture("data_terrain_displacement")->textureID);
                glGetTexLevelParameteriv(GL_TEXTURE_2D, 3, GL_TEXTURE_WIDTH, &bumpSize);
                bumps.resize(bumpSize * bumpSize);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glGetTexImage(GL_TEXTURE_2D, 3, GL_RED, GL_UNSIGNED_BYTE, bumps.data());
            }
            const glm::vec2 xz(foot.x, foot.z);
            const glm::ivec2 texel(glm::fract(xz / 4.0f) * static_cast<float>(bumpSize));
            const float bump = bumps[std::min(texel.y, bumpSize - 1) * bumpSize +
                                     std::min(texel.x, bumpSize - 1)] / 255.0f - 0.372f;

            auto hash = [](glm::vec2 p) {
                p = glm::fract(p * glm::vec2(123.34f, 456.21f));
                p += glm::dot(p, p + 45.32f);
                return glm::fract(p.x * p.y);
            };
            auto valueNoise = [&hash](glm::vec2 p) {
                const glm::vec2 cell = glm::floor(p);
                const glm::vec2 f = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), p - cell);
                return glm::mix(
                    glm::mix(hash(cell), hash(cell + glm::vec2(1.0f, 0.0f)), f.x),
                    glm::mix(hash(cell + glm::vec2(0.0f, 1.0f)), hash(cell + 1.0f), f.x), f.y);
            };
            const float hollow =
                0.6f * valueNoise(xz / 7.0f) + 0.4f * valueNoise(xz / 2.3f) - 1.2f * bump;
            const float edge = glm::mix(1.2f, 0.6f, Weather::wetness);
            puddle = levelGround * glm::smoothstep(edge, edge + 0.08f, hollow);
        }

        const std::string side = isLeft ? "Left" : "Right";
        const float pitch = glm::linearRand(0.93f, 1.07f);
        const float volume = footstepVolume * glm::linearRand(0.85f, 1.0f);
        // The numbers even out how loud the recordings are.
        if (aboveSea < 0.0f) {
            AudioController::playSound("waterStep" + side, volume, pitch);
        } else if (snowDepth > 0.02f) {
            AudioController::playSound("snowStep" + side, 0.65f * volume, pitch, 70);
        } else if (puddle > 0.5f) {
            AudioController::playSound("puddleStep" + side, 0.75f * volume, pitch);
        } else {
            const bool isStony = normal.y < 0.81f || aboveSea < 1.0f;  // about where scree starts
            AudioController::playSound((isStony ? "gravelStep" : "grassStep") + side,
                                       (isStony ? 0.45f : 1.0f) * volume, pitch);
            // Soaked ground squelches a little under the same step.
            if (Weather::wetness > 0.1f) {
                AudioController::playSound("puddleStep" + side, 0.25f * Weather::wetness * volume,
                                           0.85f * pitch);
            }
        }
    }
}

void CharacterController::updateVitals(float deltaTime) {
    if (!Vitals::hungerEnabled) return;

    auto& vitals = Registry.get<Vitals>(activeCharacter);
    if (vitals.hunger >= Vitals::maxHunger) {
        vitals.health = std::max(0.0f, vitals.health - Vitals::starvationDamage * deltaTime);
    }
    const float hungerRate = Vitals::maxHunger / Vitals::hungerFillTime;
    vitals.hunger = std::min(Vitals::maxHunger, vitals.hunger + hungerRate * deltaTime);
}

void CharacterController::createNewCharacter(const std::string& name) {
    auto character = ModelRegistry.getEntity(name);  // model only
    Registry.emplace<KinematicBody>(character);
    if (activeCharacter == entt::null) {
        activeCharacter = character;
        Registry.get<CameraState>(CameraController::activeCamera).targetEntity = character;
    }
}

void CharacterController::init() {
    createNewCharacter("Character");
    Registry.emplace<Vitals>(activeCharacter);
    auto& kinematicBody = Registry.get<KinematicBody>(activeCharacter);
    kinematicBody.position = glm::vec3(0.0f, 10.0f, 0.0f);
}