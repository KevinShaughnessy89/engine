#include "CharacterController.hpp"

#include <glm/gtc/random.hpp>

#include "audio/AudioController.hpp"
#include "character/Vitals.hpp"
#include "collision/MeshCollider.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/FootIKRig.hpp"
#include "components/rendering/HeadLook.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/SunState.hpp"
#include "components/rendering/ViewState.hpp"
#include "rendering/CameraConstants.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/Lodge.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "items/Campfire.hpp"
#include "items/Inventory.hpp"
#include "items/ItemManager.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/TextureManager.hpp"
#include "rendering/UniformUpdater.hpp"
#include "rendering/sky/SunHelper.hpp"
#include "vehicle/VehicleManager.hpp"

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
    if (Vehicles.isRiding()) return;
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
        float floor;
        const bool isOnFloor =
            MeshCollider::findFloor(foot, foot.y - 0.5f, foot.y + MeshCollider::stepHeight,
                                    floor) &&
            floor > ground;
        if (isOnFloor) ground = floor;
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
        if (Weather::wetness > 0.0f && levelGround > 0.0f && snowDepth < 0.02f && !isOnFloor) {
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
            // Scree starts at about that slope; floors borrow its sound for want of a wooden one.
            const bool isStony = normal.y < 0.81f || aboveSea < 1.0f || isOnFloor;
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
    auto& vitals = Registry.get<Vitals>(activeCharacter);
    if (Vitals::hungerEnabled) {
        if (vitals.hunger >= Vitals::maxHunger) {
            vitals.health =
                std::max(0.0f, vitals.health - Vitals::starvationDamage / 60.0f * deltaTime);
        }
        const float hungerRate = Vitals::maxHunger / Vitals::hungerFillTime;
        vitals.hunger = std::min(Vitals::maxHunger, vitals.hunger + hungerRate * deltaTime);
    }
    if (!Vitals::coldEnabled) return;

    const auto& body = Registry.get<KinematicBody>(activeCharacter);
    const glm::vec3 feet = body.position;
    const bool isIndoors = Lodge::contains(feet + CameraConstants::WORLD_UP_AXIS);
    const bool isRiding = Vehicles.isRiding();

    float fireNearness = 0.0f;  // 1 right beside a good fire
    float fireFlux = 0.0f;      // W/m2 reaching the player
    for (auto entity : Registry.view<Campfire>()) {
        const auto& fire = Registry.get<Campfire>(entity);
        if (fire.isHearth && !isIndoors) continue;  // the walls keep its heat in
        const float distance = glm::distance(Registry.get<Position>(entity).current, feet);
        const float strength = fire.strength();
        const float nearness = 1.0f - glm::smoothstep(1.5f, Campfire::dryingRadius, distance);
        fireNearness = std::max(fireNearness, nearness * strength);
        const float reach = std::max(distance, 1.0f);
        fireFlux += Campfire::radiantPower * strength / (4.0f * glm::pi<float>() * reach * reach);
    }
    float coatInsulation = 0.0f;
    for (const ItemStack& slot : Registry.get<Inventory>(activeCharacter).slots) {
        if (slot.count > 0) coatInsulation = std::max(coatInsulation, slot.item->insulation);
    }
    const float insulation = Vitals::baseInsulation + coatInsulation;

    // Wading soaks in 2 s, heavy rain in about a minute and snow slowly; a fire dries fastest.
    if (DebugState::showWater && feet.y < DebugState::seaLevel - 0.3f) {
        vitals.soaked += 0.5f * deltaTime;
    } else {
        if (!isIndoors) {
            vitals.soaked += (Weather::rain + 0.2f * Weather::snow) / 50.0f * deltaTime;
        }
        vitals.soaked -= (1.0f / 240.0f + fireNearness / 25.0f) * deltaTime;
    }
    vitals.soaked = glm::clamp(vitals.soaked, 0.0f, 1.0f);

    // Smoothed, or every bump underfoot would count as climbing. The caps ignore teleports.
    const glm::vec2 travel(body.velocity.x, body.velocity.z);
    const float smoothing = 1.0f - std::exp(-deltaTime / 2.0f);
    const float pace = isRiding ? 0.0f : std::min(glm::length(travel), 6.0f);
    const float climb =
        isRiding || !body.isGrounded ? 0.0f : glm::clamp(body.velocity.y, -1.0f, 1.0f);
    vitals.pace += (pace - vitals.pace) * smoothing;
    vitals.climb += (climb - vitals.climb) * smoothing;

    // Heat in W, from the ACSM walking and running equations for 75 kg, less the 736 N it lifts.
    constexpr float restingPower = 91.0f;
    const bool isRunning = vitals.pace > 2.2f;  // where people break into a run
    const float uphill = std::max(vitals.climb, 0.0f);
    const float snowEffort =
        isIndoors ? 1.0f
                  : glm::mix(1.0f, 1.3f + 8.2f * Weather::snowDepth, Weather::snowCover);
    const float movementHeat =
        std::min(snowEffort * (isRunning ? 313.0f : 157.0f) * vitals.pace +
                     ((isRunning ? 1410.0f : 2820.0f) - 736.0f) * uphill,
                 Vitals::maxMovementHeat);

    // Shivering gives way to exercise, runs out of fuel past 50% hunger and fails in deep cold.
    const float food =
        Vitals::hungerEnabled ? glm::clamp((100.0f - vitals.hunger) / 50.0f, 0.0f, 1.0f) : 1.0f;
    const float core = vitals.coreTemperature;
    const float shivering =
        std::max(0.0f, Vitals::shiverPower * food *
                               glm::clamp(Vitals::healthyTemperature - core, 0.0f, 1.0f) *
                               glm::clamp((core - 30.0f) / 2.0f, 0.0f, 1.0f) -
                           movementHeat);

    // Warmest at 15:00. Clouds even out day and night.
    const float hourAngle = glm::two_pi<float>() * (SunHelper::timeOfDay - 0.625f);
    const float outdoorTemperature =
        Vitals::meanAirTemperature +
        Vitals::dailySwing * (1.0f - 0.5f * Weather::overcast) * std::cos(hourAngle) -
        Vitals::snowfallChill * Weather::overcast * Weather::snowShare -
        0.0065f * (feet.y - DebugState::seaLevel);
    const float airTemperature = isIndoors ? Vitals::lodgeTemperature : outdoorTemperature;

    // Direct sunlight in W/m2, weaker the more air a low sun crosses.
    const auto& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    const float sunHeight = glm::normalize(sun.position).y;  // sun.elevation only sets colors
    float sunFlux = 0.0f;
    if (sunHeight > 0.0f && !isIndoors) {
        sunFlux = 1353.0f * std::pow(0.7f, std::pow(1.0f / sunHeight, 0.678f)) * sun.cloudDimming;
    }

    constexpr float skinArea = 1.9f;  // m2
    const glm::vec2 wind =
        isIndoors ? glm::vec2(0.0f) : glm::vec2(Weather::rainVelocity.x, Weather::rainVelocity.z);
    const float airSpeed = std::max(glm::length(wind - travel), 0.1f);
    const float convection = 8.3f * std::pow(airSpeed, 0.6f);  // W/m2K
    const float surfaceTransfer = convection + 4.5f;           // with what radiates away

    // Each flux is scaled by how much of the body faces it and how much of it is absorbed.
    const float absorbed = 0.7f * 0.4f * sunFlux + 0.95f * 0.6f * fireFlux;
    const float feltTemperature = airTemperature + absorbed / (skinArea * surfaceTransfer);

    // Resistances in m2K/W; 0.11 is the body with its blood drawn in from the skin.
    const float clothing = 0.155f * insulation * (1.0f - 0.6f * vitals.soaked);
    const float dryLoss =
        skinArea * (core - feltTemperature) / (0.11f + clothing + 1.0f / surfaceTransfer);

    // The body pays for half of the evaporation; sun and fire pay for any drying they add.
    const float saturation =
        0.611f * std::exp(17.3f * airTemperature / (airTemperature + 237.3f));  // kPa
    const float dryness = 0.3f * saturation;  // at 70% humidity
    const float evaporation =
        0.5f * 16.5f * convection * skinArea * vitals.soaked * dryness;

    // Breathing carries off 15%.
    float netHeat = 0.85f * (restingPower + movementHeat + shivering) - dryLoss - evaporation;
    if (Items.getTorchTime() > 0.0f) netHeat += Vitals::torchPower;

    // Any heat beyond what holds 37 degrees is shed, so the body never overheats.
    constexpr float heatCapacity = 75.0f * 3490.0f;  // J/K
    vitals.coreTemperature =
        glm::clamp(core + netHeat * Vitals::thermalTimeScale / heatCapacity * deltaTime,
                   Vitals::lowestTemperature, Vitals::healthyTemperature);

    const float harm = glm::clamp(
        (Vitals::harmfulTemperature - vitals.coreTemperature) /
            (Vitals::harmfulTemperature - Vitals::lowestTemperature), 0.0f, 1.0f);
    vitals.health = std::max(0.0f, vitals.health - Vitals::freezingDamage * harm * deltaTime);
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