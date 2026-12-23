#include "environment/SnowTrail.hpp"

#include <tracy/Tracy.hpp>

#include "character/CharacterController.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/FootIKRig.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/Lodge.hpp"
#include "environment/Weather.hpp"
#include "items/Campfire.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/UniformUpdater.hpp"

namespace {
constexpr int texels = 2048;  // per side; a power of two, so wrapping is a bit mask
constexpr float texelSize = SnowTrail::windowSize / texels;
constexpr float unit = SnowTrail::range / 255.0f;  // metres per stored step

// Per texel: how far the snow is pressed down, and how much was pushed up onto it.
std::vector<glm::u8vec2> trail(texels * texels, glm::u8vec2(0));
GLuint trailTexture = 0;
glm::ivec2 windowMin{0};  // in world texels
bool hasTracks = false;
float fillOwed = 0.0f;  // steps of filling in not yet applied
int fillStep = 0;       // steps the current pass takes off
int fillRow = texels;   // next row of that pass
float untilMelting = 0.0f;  // seconds before fires next clear the snow around them
}  // namespace

namespace SnowTrail {

float fallenDepth(float x, float z, float groundHeight) {
    if (Lodge::covers(x, z)) return 0.0f;
    const float aboveSea =
        DebugState::showWater ? groundHeight - DebugState::seaLevel : groundHeight + 1.0e9f;
    return Weather::snowDepth * Weather::snowCover *
           glm::smoothstep(0.55f, 0.8f, Chunks.sampleBakedNormal(x, z).y) *
           glm::smoothstep(0.1f, 0.6f, aboveSea);
}

void update(float deltaTime) {
    ZoneScoped;
    glActiveTexture(GL_TEXTURE0 + textureUnit);
    if (trailTexture == 0) {
        glGenTextures(1, &trailTexture);
        glBindTexture(GL_TEXTURE_2D, trailTexture);
        glObjectLabel(GL_TEXTURE, trailTexture, -1, "snowTrail");
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, texels, texels, 0, GL_RG, GL_UNSIGNED_BYTE,
                     trail.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    glBindTexture(GL_TEXTURE_2D, trailTexture);

    auto texelAt = [](int x, int z) -> glm::u8vec2& {
        return trail[(z & (texels - 1)) * texels + (x & (texels - 1))];
    };
    // World texels wrap around the texture, so a rectangle can land in up to four pieces.
    auto upload = [&](glm::ivec2 min, glm::ivec2 size) {
        const glm::ivec2 start = min & (texels - 1);
        const glm::ivec2 first = glm::min(size, texels - start);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, texels);
        for (int piece = 0; piece < 4; piece++) {
            const glm::bvec2 wrapped(piece & 1, piece & 2);
            const glm::ivec2 from(wrapped.x ? 0 : start.x, wrapped.y ? 0 : start.y);
            const glm::ivec2 extent(wrapped.x ? size.x - first.x : first.x,
                                    wrapped.y ? size.y - first.y : first.y);
            if (extent.x <= 0 || extent.y <= 0) continue;
            glTexSubImage2D(GL_TEXTURE_2D, 0, from.x, from.y, extent.x, extent.y, GL_RG,
                            GL_UNSIGNED_BYTE, trail.data() + from.y * texels + from.x);
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    };
    auto clear = [&](glm::ivec2 min, glm::ivec2 size) {
        for (int z = min.y; z < min.y + size.y; z++) {
            for (int x = min.x; x < min.x + size.x; x++) texelAt(x, z) = glm::u8vec2(0);
        }
        upload(min, size);
    };

    const auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);

    // Follow the player in steps, wiping the strips that come into view on the far side.
    constexpr int stride = 32;
    const glm::ivec2 wantedMin =
        glm::ivec2(glm::floor(glm::vec2(body.position.x, body.position.z) / (texelSize * stride))) *
            stride - texels / 2;
    const glm::ivec2 shift = wantedMin - windowMin;
    const bool melted = Weather::snowDepth <= 0.0f;
    if (hasTracks) {
        if (melted || std::abs(shift.x) >= texels || std::abs(shift.y) >= texels) {
            clear(wantedMin, glm::ivec2(texels));
            hasTracks = false;
        } else {
            if (shift.x != 0) {
                clear(glm::ivec2(shift.x > 0 ? windowMin.x + texels : wantedMin.x, wantedMin.y),
                      glm::ivec2(std::abs(shift.x), texels));
            }
            if (shift.y != 0) {
                clear(glm::ivec2(wantedMin.x, shift.y > 0 ? windowMin.y + texels : wantedMin.y),
                      glm::ivec2(texels, std::abs(shift.y)));
            }
        }
    }
    windowMin = wantedMin;
    center = (glm::vec2(windowMin) + 0.5f * texels) * texelSize;

    // Falling and blown snow slowly fills tracks, and melting slumps them; a few rows per frame.
    if (hasTracks) {
        const float fillPerMinute = Weather::snow > 0.0f
                                        ? 0.6f * Weather::snow * Weather::snowfallRate
                                        : Weather::meltRate;
        fillOwed += fillPerMinute / 60.0f * deltaTime / unit;
        if (fillRow >= texels && fillOwed >= 1.0f) {
            fillStep = static_cast<int>(fillOwed);
            fillOwed -= static_cast<float>(fillStep);
            fillRow = 0;
        }
        if (fillRow < texels) {
            constexpr int rowsPerFrame = 32;
            for (int i = fillRow * texels; i < (fillRow + rowsPerFrame) * texels; i++) {
                trail[i] = glm::u8vec2(glm::max(glm::ivec2(trail[i]) - fillStep, 0));
            }
            upload(glm::ivec2(0, fillRow), glm::ivec2(texels, rowsPerFrame));
            fillRow += rowsPerFrame;
        }
    } else {
        fillOwed = 0.0f;
        fillRow = texels;
    }

    // Each foot presses the snow down to its own height: prints in thin snow, a trough in deep.
    for (auto entity : Registry.view<SkeletonComponent, FootIKRig>()) {
        if (melted) break;
        const auto& skeleton = Registry.get<SkeletonComponent>(entity);
        const auto& rig = Registry.get<FootIKRig>(entity);
        const glm::mat4 model = UniformUpdater::calculateModelMatrix(entity);
        const float scale = glm::length(glm::vec3(model[0]));

        for (bool isLeft : {true, false}) {
            const LegBones& leg = isLeft ? rig.left : rig.right;
            if (leg.ankle < 0) continue;
            const glm::vec3 ankle(model * skeleton.modelPose[leg.ankle][3]);
            const glm::vec3 toe =
                leg.toe < 0 ? ankle : glm::vec3(model * skeleton.modelPose[leg.toe][3]);
            const glm::vec2 heelXZ(ankle.x, ankle.z);
            const glm::vec2 footLine = glm::vec2(toe.x, toe.z) - heelXZ;
            const glm::vec2 fromCenter = glm::abs(heelXZ - center);
            if (std::max(fromCenter.x, fromCenter.y) > 0.5f * windowSize - 3.0f) continue;

            float ground = 0.0f;
            if (!Chunks.sampleBakedHeight(ankle.x, ankle.z, ground)) continue;
            const float ankleHeight = scale * (isLeft ? rig.leftAnkleHeight : rig.rightAnkleHeight);
            const float soleHeight = std::max(ankle.y - ankleHeight - ground, 0.0f);
            const float depth = fallenDepth(ankle.x, ankle.z, ground);
            constexpr float packedShare = 0.15f;  // what is left underfoot; as in snowCover.glsl
            const float press = std::min(depth - std::max(soleHeight, packedShare * depth), range);
            if (press < unit) continue;

            // Loose sides slump, so a deeper hole is wider at the top, with a bank beyond that.
            constexpr float footRadius = 0.1f;
            const float rimStart = footRadius + 0.04f + 0.5f * press;
            const float rimWidth = 0.1f + 0.3f * press;
            const float reach = rimStart + rimWidth;
            const glm::vec2 low = glm::min(heelXZ, heelXZ + footLine) - reach;
            const glm::vec2 high = glm::max(heelXZ, heelXZ + footLine) + reach;
            const glm::ivec2 min(glm::floor(low / texelSize));
            const glm::ivec2 size = glm::ivec2(glm::ceil(high / texelSize)) - min;
            bool changed = false;
            for (int z = min.y; z < min.y + size.y; z++) {
                for (int x = min.x; x < min.x + size.x; x++) {
                    const glm::vec2 point = (glm::vec2(x, z) + 0.5f) * texelSize - heelXZ;
                    const float along =
                        glm::clamp(glm::dot(point, footLine) /
                                       std::max(glm::dot(footLine, footLine), 1e-6f),
                                   0.0f, 1.0f);
                    const float distance = glm::length(point - along * footLine);
                    glm::u8vec2& texel = texelAt(x, z);
                    const glm::u8vec2 before = texel;

                    const float pressed =
                        press * (1.0f - glm::smoothstep(footRadius, rimStart, distance));
                    texel.x = std::max(texel.x, static_cast<uint8_t>(pressed / unit + 0.5f));
                    if (distance < rimStart) {
                        texel.y = static_cast<uint8_t>(
                            texel.y * glm::smoothstep(footRadius, rimStart, distance));
                    } else if (distance < reach) {
                        // Snow pushed into a hole that is already there mostly disappears into it.
                        const float bank =
                            0.22f * press *
                            std::sin(glm::pi<float>() * (distance - rimStart) / rimWidth) *
                            (1.0f - std::min(texel.x * unit / depth, 1.0f));
                        texel.y = std::max(texel.y, static_cast<uint8_t>(bank / unit + 0.5f));
                    }
                    changed |= texel != before;
                }
            }
            if (changed) {
                upload(min, size);
                hasTracks = true;
            }
        }
    }

    // Fires melt a bowl down to the ground, redone as more snow falls into it.
    untilMelting -= deltaTime;
    if (!melted && untilMelting <= 0.0f) {
        untilMelting = 0.25f;
        for (auto entity : Registry.view<Campfire>()) {
            const auto& fire = Registry.get<Campfire>(entity);
            if (fire.isHearth || fire.strength() <= 0.0f) continue;
            const glm::vec3 base = Registry.get<Position>(entity).current;
            const glm::vec2 middle(base.x, base.z);
            const glm::vec2 fromCenter = glm::abs(middle - center);
            if (std::max(fromCenter.x, fromCenter.y) > 0.5f * windowSize - 5.0f) continue;
            const float depth = std::min(fallenDepth(base.x, base.z, base.y), range);
            if (depth < unit) continue;

            const float slope = 0.25f + 1.2f * depth;
            const float reach = 1.12f * fire.meltRadius + slope;
            const glm::ivec2 min(glm::floor((middle - reach) / texelSize));
            const glm::ivec2 size = glm::ivec2(glm::ceil((middle + reach) / texelSize)) - min;
            bool changed = false;
            for (int z = min.y; z < min.y + size.y; z++) {
                for (int x = min.x; x < min.x + size.x; x++) {
                    const glm::vec2 point = (glm::vec2(x, z) + 0.5f) * texelSize - middle;
                    const float distance = glm::length(point);
                    if (distance > reach) continue;
                    // Wavers with direction, so the edge isn't a perfect circle.
                    const float angle = std::atan2(point.y, point.x);
                    const float bare =
                        fire.meltRadius * (1.0f + 0.07f * std::sin(3.0f * angle + base.x) +
                                           0.05f * std::sin(7.0f * angle + base.z));
                    const float snowLeft = glm::smoothstep(bare, bare + slope, distance);
                    // The full range means bare ground to snowMelted in snowCover.glsl.
                    const float pressed =
                        distance < bare ? range : 0.85f * depth * (1.0f - snowLeft);
                    glm::u8vec2& texel = texelAt(x, z);
                    const glm::u8vec2 before = texel;
                    texel.x = std::max(texel.x, static_cast<uint8_t>(pressed / unit + 0.5f));
                    texel.y = static_cast<uint8_t>(texel.y * snowLeft);
                    changed |= texel != before;
                }
            }
            if (changed) {
                upload(min, size);
                hasTracks = true;
            }
        }
    }
    glActiveTexture(GL_TEXTURE0);

    // Looks past the leading foot for what still has to be pushed through, so old trails are easy.
    const glm::vec2 velocity(body.velocity.x, body.velocity.z);
    const float speed = glm::length(velocity);
    float wantedSpeed = wadingSpeed;
    if (melted) {
        wantedSpeed = 1.0f;
    } else if (body.isGrounded && speed > 0.2f) {
        const glm::vec2 ahead =
            glm::vec2(body.position.x, body.position.z) + velocity / speed * 1.0f;
        float ground = 0.0f;
        if (Chunks.sampleBakedHeight(ahead.x, ahead.y, ground)) {
            const glm::ivec2 texel(glm::floor(ahead / texelSize));
            const float loose =
                fallenDepth(ahead.x, ahead.y, ground) - texelAt(texel.x, texel.y).x * unit;
            wantedSpeed = 1.0f - snowDrag * glm::smoothstep(0.06f, 0.45f, loose);
        }
    }
    wadingSpeed += (wantedSpeed - wadingSpeed) * (1.0f - std::exp(-4.0f * deltaTime));
}

}  // namespace SnowTrail
