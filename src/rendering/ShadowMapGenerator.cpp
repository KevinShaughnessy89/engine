#include "ShadowMapGenerator.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "CameraConstants.hpp"
#include "CameraController.hpp"
#include "rendering/InstanceCulling.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/ViewState.hpp"
#include "components/rendering/ChunkRenderable.hpp"
#include "components/rendering/InstancedRenderable.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/ShadowImposter.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "environment/TerrainConfig.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/Model.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/ShadowState.hpp"
#include "rendering/Texture.hpp"
#include "rendering/UniformUpdater.hpp"
#include "rendering/sky/SunHelper.hpp"

namespace {

std::vector<float> computeCascadeSplits(int shadowCascadeCount, float nearPlane, float farPlane,
                                        float lambda) {
    std::vector<float> splits(shadowCascadeCount + 1);

    splits[0] = nearPlane;
    for (int i = 0; i <= shadowCascadeCount; i++) {
        float p = (float)i / shadowCascadeCount;
        float logSplit = nearPlane * std::pow(farPlane / nearPlane, p);
        float uniSplit = nearPlane + (farPlane - nearPlane) * p;
        splits[i] = lambda * logSplit + (1 - lambda) * uniSplit;
    }

    return splits;
}

// Trees shadow only the near cascades; the last one is left to the distant hills.
int treeCascadeCount() { return std::max(1, ShadowState::shadowCascadeCount - 1); }

// One instanced model's shadow casters this frame.
struct InstancedCaster {
    InstancedModel* model = nullptr;
    const ShadowImposter* imposter = nullptr;
    // The quad buffer holds the full-detail trees' quads first, then the distant trees'.
    GLuint firstDistantQuad = 0;
};

// Finds every instance whose shadow can land in the shadowed area, whether or not the camera sees
// it, and uploads the full-detail and quad lists.
std::vector<InstancedCaster> collectInstancedCasters() {
    ZoneScoped;
    std::vector<InstancedCaster> casters;

    // The outermost tree cascade's box contains the nearer ones.
    const glm::mat4& coverage = ShadowMapGenerator::lightSpaceMatrices[treeCascadeCount() - 1];
    // Clip units per world unit along each light axis.
    glm::mat3 rows = glm::transpose(glm::mat3(coverage));
    const glm::vec3 clipScale(glm::length(rows[0]), glm::length(rows[1]), glm::length(rows[2]));
    const glm::vec3 cameraPosition = Registry.get<ViewState>(CameraController::activeCamera).position;
    const float lodDistance = TerrainConfig::treeShadowLODDistance;

    // The box's X/Z footprint, stretched a box depth sunward for casters past its near side.
    GroundRect footprint{glm::vec2(std::numeric_limits<float>::max()),
                         glm::vec2(std::numeric_limits<float>::lowest())};
    const glm::mat4 toWorld = glm::inverse(coverage);
    for (float x : {-1.0f, 1.0f}) {
        for (float y : {-1.0f, 1.0f}) {
            for (float z : {-3.0f, 1.0f}) {
                glm::vec4 corner = toWorld * glm::vec4(x, y, z, 1.0f);
                glm::vec2 groundCorner = glm::vec2(corner.x, corner.z) / corner.w;
                footprint.min = glm::min(footprint.min, groundCorner);
                footprint.max = glm::max(footprint.max, groundCorner);
            }
        }
    }

    static std::vector<InstancedMeshVertex> nearby, distant;  // reused to avoid reallocating

    for (auto [entity, renderable] : Registry.view<InstancedRenderable>().each()) {
        if (renderable.layer == RenderLayer::Weather ||
            renderable.layer == RenderLayer::TreeImposters)
            continue;

        InstancedModel* model = renderable.model;
        const auto* imposter = Registry.try_get<ShadowImposter>(entity);

        nearby.clear();
        distant.clear();
        restrictInstances(entity, *model, footprint,
                          [&](const InstancedMeshVertex& instance, const InstanceSphere& sphere) {
                              glm::vec3 clip = glm::vec3(coverage * glm::vec4(sphere.center, 1.0f));
                              glm::vec3 limit = 1.0f + sphere.radius * clipScale;
                              // No near limit: depth clamping keeps casters far toward the sun.
                              if (std::abs(clip.x) > limit.x || std::abs(clip.y) > limit.y ||
                                  clip.z > limit.z)
                                  return;
                              bool isNear =
                                  !imposter ||
                                  glm::distance(cameraPosition, instance.position) < lodDistance;
                              (isNear ? nearby : distant).push_back(instance);
                          });

        InstancedCaster caster{model, imposter, static_cast<GLuint>(nearby.size())};
        model->updateVisibleInstances(nearby);
        if (imposter) {
            nearby.insert(nearby.end(), distant.begin(), distant.end());
            imposter->quad->updateVisibleInstances(nearby);
        }
        casters.push_back(caster);
    }
    return casters;
}

void drawFullGeometry(const InstancedCaster& caster, const glm::mat4& lightSpaceMatrix) {
    TracyGpuZone("shadow: full trees");
    ShaderProgram* shader = Display.getInstancedShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);

    // Leaves with a separate alpha map stay solid: that leaf texture is only 20% opaque, so cutting
    // it out at shadow map resolution leaves almost no canopy shadow, and the quads' atlas was
    // baked from solid cards.
    for (auto& mesh : caster.model->meshes) {
        shader->setBool("isAlphaCutout", mesh.isAlphaCutout);
        if (mesh.isAlphaCutout) {
            for (Texture* texture : mesh.textures) {
                if (texture->uniform == "textureDiffuse") texture->bindTexture(shader, 0);
            }
        }
        mesh.render(shader, 0, /*bindTextures=*/false);
    }
}

void drawQuads(const InstancedCaster& caster, const glm::mat4& lightSpaceMatrix,
               const glm::vec3& sunDirection, GLuint firstInstance) {
    TracyGpuZone("shadow: tree quads");
    const ShadowImposter& imposter = *caster.imposter;

    // The atlas only looks up views with z >= 0. An outline seen from behind is the same outline
    // mirrored, and placing it with the opposite view's own axes does that mirroring.
    glm::vec3 viewDirection = sunDirection.z < 0.0f ? -sunDirection : sunDirection;
    glm::vec2 oct = glm::vec2(viewDirection) / (std::abs(viewDirection.x) +
                                                std::abs(viewDirection.y) + viewDirection.z);
    float gridRes = static_cast<float>(imposter.gridRes);
    glm::vec2 tile = glm::clamp(glm::floor((oct * 0.5f + 0.5f) * gridRes), 0.0f, gridRes - 1.0f);

    // Rebuild the camera axes ImposterBaker::captureView used for that tile.
    glm::vec2 tileCenter = (tile + 0.5f) / gridRes * 2.0f - 1.0f;
    glm::vec3 bakedDirection = glm::normalize(glm::vec3(
        tileCenter, 1.0f - std::abs(tileCenter.x) - std::abs(tileCenter.y)));
    glm::vec3 bakedUp =
        std::abs(bakedDirection.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    glm::vec3 right = glm::normalize(glm::cross(bakedUp, bakedDirection));

    ShaderProgram* shader = Display.getImposterShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);
    shader->setVec3("centerOffset", imposter.centerOffset);
    shader->setVec3("quadRight", right);
    shader->setVec3("quadUp", glm::cross(bakedDirection, right));
    shader->setVec2("atlasTile", tile);
    shader->setFloat("gridRes", gridRes);

    for (auto& mesh : imposter.quad->meshes) {
        mesh.render(shader, 0, /*bindTextures=*/true, firstInstance);
    }
}

// Whether a model's bounding sphere reaches the light's range; unknown bounds always do.
bool withinReach(const glm::mat4& transform, Model& model,
                 const ShadowMapGenerator::SpotShadowCaster& caster) {
    glm::vec3 localMin = model.getMinCoordinates();
    glm::vec3 localMax = model.getMaxCoordinates();
    for (int i = 0; i < 3; i++) {
        if (!std::isfinite(localMin[i]) || !std::isfinite(localMax[i])) return true;
    }

    glm::vec3 center = glm::vec3(transform * glm::vec4(0.5f * (localMin + localMax), 1.0f));
    glm::mat3 axes(transform);
    float scale = std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])});
    float reach = caster.range + 0.5f * glm::length(localMax - localMin) * scale;
    glm::vec3 offset = center - caster.position;
    return glm::dot(offset, offset) <= reach * reach;
}

// Everything within a spot light's range that can block it, drawn into the bound depth map.
void drawSpotCasters(const ShadowMapGenerator::SpotShadowCaster& caster,
                     const glm::mat4& lightSpaceMatrix) {
    ShaderProgram* shader = Display.getShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);

    const glm::vec4 rangeSphere(caster.position, caster.range);
    for (auto entity : Registry.view<ChunkRenderable>()) {
        auto& renderable = Registry.get<ChunkRenderable>(entity);
        shader->setMat4("model", glm::mat4(1.0f));
        shader->setInt("skinSlot", -1);
        renderable.model->render(shader, 0, /*ignoreCulling=*/true, /*bindTextures=*/false,
                                 GL_TRIANGLES, rangeSphere);
    }

    for (auto entity : Registry.view<Renderable>()) {
        auto& renderable = Registry.get<Renderable>(entity);
        if (entity == caster.ignored) continue;
        if (renderable.layer == RenderLayer::Skybox || renderable.layer == RenderLayer::Sun) continue;

        glm::mat4 model = UniformUpdater::calculateModelMatrix(entity);
        if (!withinReach(model, *renderable.model, caster)) continue;

        shader->setMat4("model", model);
        auto* animation = Registry.try_get<AnimationState>(entity);
        shader->setInt("skinSlot", animation ? animation->skinSlot : -1);
        renderable.model->render(shader, 0, /*bindTextures=*/false);
    }

    // Full geometry only: the sun's distant-tree quads are baked for the sun's direction.
    glm::vec2 lamp(caster.position.x, caster.position.z);
    GroundRect reach{lamp - caster.range, lamp + caster.range};
    static std::vector<InstancedMeshVertex> inRange;  // reused to avoid reallocating
    for (auto [entity, renderable] : Registry.view<InstancedRenderable>().each()) {
        if (renderable.layer == RenderLayer::Weather ||
            renderable.layer == RenderLayer::TreeImposters)
            continue;

        inRange.clear();
        restrictInstances(entity, *renderable.model, reach,
                          [&](const InstancedMeshVertex& instance, const InstanceSphere& sphere) {
                              float limit = caster.range + sphere.radius;
                              glm::vec3 offset = sphere.center - caster.position;
                              if (glm::dot(offset, offset) <= limit * limit)
                                  inRange.push_back(instance);
                          });
        if (inRange.empty()) continue;

        renderable.model->updateVisibleInstances(inRange);
        drawFullGeometry(
            InstancedCaster{renderable.model, Registry.try_get<ShadowImposter>(entity), 0},
            lightSpaceMatrix);
    }
}

}  // namespace

namespace ShadowMapGenerator {

void init() {
    initializeShadowMap();
    initSpotShadows();
}

void initializeShadowMap() {
    glGenFramebuffers(1, &ShadowState::shadowMapFBO);

    glGenTextures(1, &ShadowState::shadowTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::shadowTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, ShadowState::shadowMapSize,
                 ShadowState::shadowMapSize, ShadowState::shadowCascadeCount, 0, GL_DEPTH_COMPONENT,
                 GL_FLOAT, nullptr);

    // NEAREST + manual PCF below (rather than GL_LINEAR) -- the shadow shader already averages a
    // 3x3 neighborhood of raw depth compares itself, so linear-filtering the depth values first
    // would double up the blending.
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    // Outside the shadow map's covered area reads as max depth, i.e. "not in shadow", rather
    // than wrapping/repeating whatever happens to be at the opposite edge.
    float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, borderColor);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // Sanity-check completeness against cascade layer 0 -- renderShadowPass() re-targets this
    // same attachment to each cascade's layer via glFramebufferTextureLayer every frame.
    glBindFramebuffer(GL_FRAMEBUFFER, ShadowState::shadowMapFBO);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, ShadowState::shadowTextureArray,
                              0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::cout << "Shadow map framebuffer incomplete: " << std::hex << status << std::endl;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGenBuffers(1, &ShadowState::cascadeUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, ShadowState::cascadeUBO);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(ShadowState::cascadeData), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // bind this buffer to binding point 0 (arbitrary, but must match shader)
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ShadowState::cascadeUBO);
}

void setCascadeCount(int count) {
    count = std::clamp(count, 1, CascadeData::maxCascades);
    if (count == ShadowState::shadowCascadeCount) return;

    ShadowState::shadowCascadeCount = count;

    glDeleteFramebuffers(1, &ShadowState::shadowMapFBO);
    glDeleteTextures(1, &ShadowState::shadowTextureArray);
    glDeleteBuffers(1, &ShadowState::cascadeUBO);

    initializeShadowMap();
}

void computeLightSpaceMatrices() {
    // Recomputed from scratch every frame -- without clearing first these grow unbounded and
    // renderShadowPass()/the UBO copy (which only ever read index [0, shadowCascadeCount)) would
    // keep reading back frame 1's stale matrices forever.
    lightSpaceMatrices.clear();
    lightProjections.clear();

    ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    // The last cascade is set aside for distant hills, so it doesn't coarsen the near ones.
    int nearCount = std::max(1, ShadowState::shadowCascadeCount - 1);
    auto splits =
        computeCascadeSplits(nearCount, DisplayState::nearPlane, ShadowState::shadowFarPlane, 0.3f);
    if (ShadowState::shadowCascadeCount > nearCount) splits.push_back(ShadowState::distantShadowEnd);

    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        // Bound this slice of the view with a sphere, whose size doesn't change as the camera turns.
        float sliceNear = splits[i];
        float sliceFar = splits[i + 1];
        float tanHalfFov = std::tan(glm::radians(DisplayState::perspectiveFOV) * 0.5f);
        // Squared distance from the view axis to a frustum corner, per unit of depth.
        float cornerSlope =
            tanHalfFov * tanHalfFov * (1.0f + DisplayState::aspect * DisplayState::aspect);
        float centerDepth =
            std::min(sliceFar, 0.5f * (sliceNear + sliceFar) * (1.0f + cornerSlope));
        float radius = std::sqrt((sliceFar - centerDepth) * (sliceFar - centerDepth) +
                                 sliceFar * sliceFar * cornerSlope);

        float shadowOrthoHalfExtent = radius;

        float worldUnitsPerTexel = (2 * shadowOrthoHalfExtent) / ShadowState::shadowMapSize;

        SunState& sunState = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
        glm::vec3 lightDir = glm::normalize(sunState.position);

        glm::vec3 sceneCenter = view.position + glm::normalize(view.forward) * centerDepth;

        float lightDistance = radius + 10.0f;

        glm::vec3 eye = lightDir * lightDistance;

        // use a fixed-space reference matrix for lightView
        glm::mat4 lightView = glm::lookAt(eye, glm::vec3(0.f), CameraConstants::WORLD_UP_AXIS);

        glm::vec4 lightSpaceSceneCenter = lightView * glm::vec4(sceneCenter, 1.f);

        lightSpaceSceneCenter.x =
            std::floor(lightSpaceSceneCenter.x / worldUnitsPerTexel) * worldUnitsPerTexel;
        lightSpaceSceneCenter.y =
            std::floor(lightSpaceSceneCenter.y / worldUnitsPerTexel) * worldUnitsPerTexel;

        glm::vec4 snappedToGridSceneCenter = glm::inverse(lightView) * lightSpaceSceneCenter;

        glm::mat4 lightViewSnapped =
            glm::lookAt(glm::vec3(snappedToGridSceneCenter) + lightDir * lightDistance,
                        glm::vec3(snappedToGridSceneCenter), CameraConstants::WORLD_UP_AXIS);

        // eye sits `lightDistance` from center, and every corner is within `radius` of center, so
        // the closest/farthest a corner can be from eye is lightDistance -/+ radius -- symmetric
        // regardless of camera facing direction.
        float shadowNearPlaneDynamic = std::max(0.1f, lightDistance - radius);
        float shadowFarPlaneDynamic = lightDistance + radius + 10.0f;  // margin for safety

        glm::mat4 lightProjection =
            glm::ortho(-shadowOrthoHalfExtent, shadowOrthoHalfExtent, -shadowOrthoHalfExtent,
                       shadowOrthoHalfExtent, shadowNearPlaneDynamic, shadowFarPlaneDynamic);

        lightSpaceMatrices.push_back(lightProjection * lightViewSnapped);
        lightProjections.push_back(lightProjection);

        // Depth-compare bias for this cascade, expressed in the [0,1] depth range the shadow map
        // stores: ~2 texels' worth of world-space slop, normalized by the cascade's depth span.
        // A flat NDC constant (the old 0.005..0.05) is worth *meters* over these ranges and
        // erased all terrain self-shadowing.
        ShadowState::cascadeData.cascadeBiases[i / 4][i % 4] =
            (2.0f * worldUnitsPerTexel) / (shadowFarPlaneDynamic - shadowNearPlaneDynamic);
    }

    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        ShadowState::cascadeData.lightSpaceMatrices[i] = lightSpaceMatrices[i];
        ShadowState::cascadeData.cascadeSplits[i / 4][i % 4] = splits[i + 1];
    }
    // The shader's cascade-selection loop always checks every UBO slot; when running with fewer
    // cascades the unused slots would otherwise keep whatever matrices/splits the previous count
    // last wrote (frozen at an old camera position -> everything projects to the border -> no
    // shadows). Park the splits at FLT_MAX so selection can never land past the live cascades,
    // and mirror the last live matrix/bias in case of FP edge cases.
    int last = ShadowState::shadowCascadeCount - 1;
    for (int i = ShadowState::shadowCascadeCount; i < CascadeData::maxCascades; i++) {
        ShadowState::cascadeData.lightSpaceMatrices[i] =
            lightSpaceMatrices[last];
        ShadowState::cascadeData.cascadeSplits[i / 4][i % 4] = std::numeric_limits<float>::max();
        ShadowState::cascadeData.cascadeBiases[i / 4][i % 4] =
            ShadowState::cascadeData.cascadeBiases[last / 4][last % 4];
    }
}

void renderShadowPass() {
    computeLightSpaceMatrices();
    std::vector<InstancedCaster> instancedCasters = collectInstancedCasters();
    glm::vec3 sunDirection =
        glm::normalize(Registry.get<SunState>(ModelRegistry.getEntity("sun")).position);

    ShaderProgram* shadowShader = Display.getShadowDepthShader();

    glViewport(0, 0, ShadowState::shadowMapSize, ShadowState::shadowMapSize);
    glBindFramebuffer(GL_FRAMEBUFFER, ShadowState::shadowMapFBO);
    // The previous frame can leave depthMask=false, and both glClear and the depth-only
    // draws below silently no-op while the write mask is off -- without this the cascade
    // textures freeze at their frame-1 contents. combine() (last thing each frame) also leaves
    // GL_DEPTH_TEST disabled for its fullscreen quad, and depth writes only happen while depth
    // testing is enabled -- with it off, this whole pass rasterizes but stores nothing and the
    // maps stay at their cleared 1.0. Routed through the GLState setters so GLState::current stays
    // authoritative rather than being hand-updated alongside each raw gl call.
    GLState::setDepthMask(true);
    GLState::setDepthTest(true);
    GLState::setCullFace(false);
    // Hills between the sun and the shadow box still block light when the sun is low.
    GLState::setDepthClamp(true);
    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  ShadowState::shadowTextureArray, 0, i);
        // Clear per layer: glClear only touches the currently attached layer, so a single clear
        // before the loop would leave every other cascade accumulating stale min-depths forever.
        glClear(GL_DEPTH_BUFFER_BIT);

        shadowShader->use();
        shadowShader->setMat4("lightSpaceMatrix", lightSpaceMatrices[i]);

        auto chunkView = Registry.view<ChunkRenderable>();
        for (auto entity : chunkView) {
            auto& renderable = chunkView.get<ChunkRenderable>(entity);
            shadowShader->setMat4("model", glm::mat4(1.0f));
            shadowShader->setInt("skinSlot", -1);
            renderable.model->render(shadowShader, 0, /*ignoreCulling=*/true,
                                     /*bindTextures=*/false, GL_TRIANGLES);
        }

        auto renderableView = Registry.view<Renderable>();
        for (auto entity : renderableView) {
            auto& renderable = renderableView.get<Renderable>(entity);
            if (renderable.layer == RenderLayer::Skybox || renderable.layer == RenderLayer::Sun)
                continue;

            shadowShader->setMat4("model", UniformUpdater::calculateModelMatrix(entity));
            auto* animation = Registry.try_get<AnimationState>(entity);
            shadowShader->setInt("skinSlot", animation ? animation->skinSlot : -1);
            renderable.model->render(shadowShader, 0, /*bindTextures=*/false);
        }

        // Nearest cascade: full geometry up close, quads beyond. Other near cascades: quads only.
        if (i >= treeCascadeCount()) continue;
        for (const InstancedCaster& caster : instancedCasters) {
            if (i == 0 || !caster.imposter) drawFullGeometry(caster, lightSpaceMatrices[i]);
            if (caster.imposter) {
                GLuint firstQuad = i == 0 ? caster.firstDistantQuad : 0;
                drawQuads(caster, lightSpaceMatrices[i], sunDirection, firstQuad);
            }
        }
    }

    GLState::setDepthClamp(false);
    GLState::setCullFace(true);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void initSpotShadows() {
    glGenTextures(1, &ShadowState::spotShadowTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::spotShadowTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, ShadowState::spotShadowMapSize,
                 ShadowState::spotShadowMapSize, SpotShadowData::maxShadows, 0, GL_DEPTH_COMPONENT,
                 GL_FLOAT, nullptr);
    // NEAREST because the shader averages raw depth compares itself, like the sun's.
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    // Outside a light's cone reads as max depth, i.e. not in shadow.
    float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, borderColor);

    // Fixed unit, so the shader's sampler (bound by layout) always finds it.
    glActiveTexture(GL_TEXTURE0 + ShadowState::spotShadowTextureUnit);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::spotShadowTextureArray);
    glActiveTexture(GL_TEXTURE0);

    glGenFramebuffers(1, &ShadowState::spotShadowFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, ShadowState::spotShadowFBO);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                              ShadowState::spotShadowTextureArray, 0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::cout << "Spot shadow framebuffer incomplete: " << std::hex << status << std::endl;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glGenBuffers(1, &ShadowState::spotShadowUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, ShadowState::spotShadowUBO);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(SpotShadowData), nullptr, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, ShadowState::spotShadowBindingPoint,
                     ShadowState::spotShadowUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void renderSpotShadows(std::span<const SpotShadowCaster> casters) {
    ZoneScoped;
    if (casters.empty()) return;
    const int count = std::min<int>(static_cast<int>(casters.size()), SpotShadowData::maxShadows);

    SpotShadowData data{};
    const float nearPlane = ShadowState::spotShadowNearPlane;

    glViewport(0, 0, ShadowState::spotShadowMapSize, ShadowState::spotShadowMapSize);
    glBindFramebuffer(GL_FRAMEBUFFER, ShadowState::spotShadowFBO);
    GLState::setDepthMask(true);
    GLState::setDepthTest(true);
    GLState::setCullFace(false);
    GLState::setDepthClamp(false);

    for (int i = 0; i < count; i++) {
        SpotShadowCaster caster = casters[i];
        caster.range = std::min(caster.range, ShadowState::spotShadowMaxRange);

        // The frustum's inscribed circle is the cone, so the cone fits when fov >= 2 * outerAngle.
        float fov = std::min(2.0f * caster.outerAngle + 0.1f, glm::radians(170.0f));
        glm::vec3 forward = glm::normalize(caster.direction);
        // Looking straight up or down would make the usual up vector parallel to the view.
        glm::vec3 up = std::abs(forward.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f)
                                                   : CameraConstants::WORLD_UP_AXIS;
        glm::mat4 viewProjection = glm::perspective(fov, 1.0f, nearPlane, caster.range) *
                                   glm::lookAt(caster.position, caster.position + forward, up);

        data.matrices[i] = viewProjection;
        data.params[i] = glm::vec4(nearPlane, caster.range,
                                   2.0f * std::tan(0.5f * fov) / ShadowState::spotShadowMapSize,
                                   0.0f);

        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  ShadowState::spotShadowTextureArray, 0, i);
        glClear(GL_DEPTH_BUFFER_BIT);
        drawSpotCasters(caster, viewProjection);
    }

    glBindBuffer(GL_UNIFORM_BUFFER, ShadowState::spotShadowUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(data), &data);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // Another pass may have rebound this unit since init.
    glActiveTexture(GL_TEXTURE0 + ShadowState::spotShadowTextureUnit);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::spotShadowTextureArray);
    glActiveTexture(GL_TEXTURE0);

    GLState::setCullFace(true);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace ShadowMapGenerator
