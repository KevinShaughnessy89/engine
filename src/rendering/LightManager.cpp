#include "rendering/LightManager.hpp"

#include <tracy/Tracy.hpp>

#include "character/AnimationRenderer.hpp"
#include "components/rendering/BoneAttachment.hpp"
#include "components/rendering/PointLightSource.hpp"
#include "components/rendering/SpotLightSource.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "rendering/CameraController.hpp"

namespace {
// std140 layout, mirrored by the SpotLight struct in pbr.glsl.
struct GpuSpotLight {
    glm::vec4 positionRange;    // xyz position, w range
    glm::vec4 direction;        // xyz unit direction the light points, w shadow map layer or -1
    glm::vec4 intensity;        // rgb color * intensity, w squared radius of the source
    glm::vec4 cone;             // cos(inner), cos(outer), 1 / (cos(inner) - cos(outer)), falloff
};

struct GpuSpotLightBlock {
    int count = 0;
    int padding[3] = {};
    GpuSpotLight lights[LightManager::maxSpotLights];
};

static_assert(sizeof(GpuSpotLight) == 64);
static_assert(sizeof(GpuSpotLightBlock) == 16 + 64 * LightManager::maxSpotLights);
}  // namespace

void LightManager::init() {
    ZoneScoped;
    GpuSpotLightBlock empty;
    glGenBuffers(1, &spotLightUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, spotLightUBO);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(empty), &empty, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, bindingPoint, spotLightUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void LightManager::update() {
    ZoneScoped;
    // Runs after the animation update, so a light on a bone matches the pose that gets drawn.
    auto attached = Registry.view<SpotLightSource, BoneAttachment>();
    for (auto [entity, light, attachment] : attached.each()) {
        auto bone = AnimationRenderer::getBoneWorldTransform(attachment.owner, attachment.boneID);
        if (!bone) continue;
        light.position = glm::vec3(*bone * glm::vec4(attachment.localPosition, 1.0f));
        light.direction = glm::normalize(glm::mat3(*bone) * attachment.localDirection);
    }

    struct Candidate {
        float distanceSq;
        entt::entity entity;
        const SpotLightSource* light;  // null for a point light
        const PointLightSource* point;
        int shadowIndex = -1;
    };
    std::vector<Candidate> candidates;

    const glm::vec3 eye = Registry.get<ViewState>(CameraController::activeCamera).position;
    for (auto [entity, light] : Registry.view<SpotLightSource>().each()) {
        if (!light.enabled) continue;
        glm::vec3 offset = light.position - eye;
        candidates.push_back({glm::dot(offset, offset), entity, &light, nullptr});
    }
    for (auto [entity, point] : Registry.view<PointLightSource>().each()) {
        if (!point.enabled) continue;
        glm::vec3 offset = point.position - eye;
        candidates.push_back({glm::dot(offset, offset), entity, nullptr, &point});
    }

    // Nearest the camera first: those win past the cap, and grass is lit by only the first few.
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.distanceSq < b.distanceSq;
    });
    if (candidates.size() > maxSpotLights) candidates.resize(maxSpotLights);

    // Past the shadow cap, the casting lights nearest the camera win.
    std::vector<Candidate*> casting;
    for (Candidate& candidate : candidates) {
        if (candidate.light && candidate.light->castsShadow) casting.push_back(&candidate);
    }
    std::sort(casting.begin(), casting.end(), [](const Candidate* a, const Candidate* b) {
        return a->distanceSq < b->distanceSq;
    });
    if (casting.size() > SpotShadowData::maxShadows) casting.resize(SpotShadowData::maxShadows);

    shadowCasterList.clear();
    for (Candidate* candidate : casting) {
        candidate->shadowIndex = static_cast<int>(shadowCasterList.size());
        const SpotLightSource& light = *candidate->light;
        // A light on a bone is part of that character, which would otherwise block its own beam.
        const auto* attachment = Registry.try_get<BoneAttachment>(candidate->entity);
        shadowCasterList.push_back({light.position, light.direction, light.outerAngle, light.range,
                                    attachment ? attachment->owner : entt::null});
    }

    GpuSpotLightBlock block;
    block.count = static_cast<int>(candidates.size());
    for (int i = 0; i < block.count; i++) {
        if (const PointLightSource* point = candidates[i].point) {
            block.lights[i].positionRange = glm::vec4(point->position, point->range);
            block.lights[i].direction = glm::vec4(0.0f, -1.0f, 0.0f, -1.0f);
            block.lights[i].intensity = glm::vec4(point->color * point->intensity,
                                                  point->sourceRadius * point->sourceRadius);
            // A cone whose outer cosine no direction can reach, so every direction is fully lit.
            block.lights[i].cone = glm::vec4(-1.0f, -2.0f, 1.0f, 1.0f);
            continue;
        }
        const SpotLightSource& light = *candidates[i].light;
        block.lights[i].positionRange = glm::vec4(light.position, light.range);
        block.lights[i].direction = glm::vec4(glm::normalize(light.direction),
                                              static_cast<float>(candidates[i].shadowIndex));
        block.lights[i].intensity = glm::vec4(light.color * light.intensity, 0.0f);
        float cosInner = std::cos(light.innerAngle);
        float cosOuter = std::cos(light.outerAngle);
        block.lights[i].cone = glm::vec4(cosInner, cosOuter, 1.0f / std::max(cosInner - cosOuter, 1e-4f),
                                         light.coneFalloff);
    }

    size_t usedBytes = offsetof(GpuSpotLightBlock, lights) + block.count * sizeof(GpuSpotLight);
    glBindBuffer(GL_UNIFORM_BUFFER, spotLightUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, usedBytes, &block);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}
