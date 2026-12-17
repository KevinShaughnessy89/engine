#include "ShadowMapGenerator.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "CameraConstants.hpp"
#include "CameraController.hpp"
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

    // The last cascade's box contains all the others.
    const glm::mat4& coverage = ShadowMapGenerator::lightSpaceMatrices.back();
    const float clipUnitsPerWorldUnit = 1.0f / ShadowState::shadowFarPlane;
    const glm::vec3 cameraPosition = Registry.get<ViewState>(CameraController::activeCamera).position;
    const float lodDistance = TerrainConfig::treeShadowLODDistance;

    static std::vector<InstancedMeshVertex> nearby, distant;  // reused to avoid reallocating

    for (auto [entity, renderable] : Registry.view<InstancedRenderable>().each()) {
        if (renderable.layer == RenderLayer::Weather ||
            renderable.layer == RenderLayer::TreeImposters)
            continue;

        InstancedModel* model = renderable.model;
        const auto* imposter = Registry.try_get<ShadowImposter>(entity);
        glm::vec3 center = imposter ? imposter->centerOffset : glm::vec3(0.0f);
        float radius = imposter ? imposter->boundingRadius
                                : glm::length(glm::max(glm::abs(model->getMinCoordinates()),
                                                       glm::abs(model->getMaxCoordinates())));
        // The quad's corners reach sqrt(2) * radius from its center.
        float limit = 1.0f + 1.5f * radius * clipUnitsPerWorldUnit;

        nearby.clear();
        distant.clear();
        for (const InstancedMeshVertex& instance : model->allInstances) {
            glm::vec3 clip = glm::vec3(coverage * glm::vec4(instance.position + center, 1.0f));
            if (std::abs(clip.x) > limit || std::abs(clip.y) > limit || std::abs(clip.z) > limit)
                continue;

            bool isNear = !imposter || glm::distance(cameraPosition, instance.position) < lodDistance;
            (isNear ? nearby : distant).push_back(instance);
        }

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

}  // namespace

namespace ShadowMapGenerator {

void init() {
    initializeShadowMap();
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
    count = std::clamp(count, 1, 4);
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
    auto splits = computeCascadeSplits(ShadowState::shadowCascadeCount, DisplayState::nearPlane,
                                       ShadowState::shadowFarPlane, 0.3f);

    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        glm::vec3 cameraPosition = view.position;

        // Fixed radius (this cascade's far split distance), independent of camera
        // orientation/FOV/aspect -- reconstructing it by inverting cascadeProj*viewMatrix
        // (the camera's own, poorly-conditioned near/far-ratio projection) reintroduced the
        // exact numerical instability the original single-shadow-map version deliberately
        // avoided, and made the shadow coverage jitter/resize as the camera rotated instead of
        // staying a stable box around the camera.
        float radius = splits[i + 1];

        float shadowOrthoHalfExtent = radius;

        float worldUnitsPerTexel = (2 * shadowOrthoHalfExtent) / ShadowState::shadowMapSize;

        SunState& sunState = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
        glm::vec3 lightDir = glm::normalize(sunState.position);

        glm::vec3 sceneCenter = cameraPosition;  // center the shadow map on the camera's current
                                                 // position, not the frustum's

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
        ShadowState::cascadeData.cascadeBiases[i] =
            (2.0f * worldUnitsPerTexel) / (shadowFarPlaneDynamic - shadowNearPlaneDynamic);
    }

    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        ShadowState::cascadeData.lightSpaceMatrices[i] = lightSpaceMatrices[i];
        ShadowState::cascadeData.cascadeSplits[i] = splits[i + 1];
    }
    // The shader's cascade-selection loop always checks all 4 UBO slots; when running with fewer
    // cascades the unused slots would otherwise keep whatever matrices/splits the previous count
    // last wrote (frozen at an old camera position -> everything projects to the border -> no
    // shadows). Park the splits at FLT_MAX so selection can never land past the live cascades,
    // and mirror the last live matrix/bias in case of FP edge cases.
    for (int i = ShadowState::shadowCascadeCount; i < 4; i++) {
        ShadowState::cascadeData.lightSpaceMatrices[i] =
            lightSpaceMatrices[ShadowState::shadowCascadeCount - 1];
        ShadowState::cascadeData.cascadeSplits[i] = std::numeric_limits<float>::max();
        ShadowState::cascadeData.cascadeBiases[i] =
            ShadowState::cascadeData.cascadeBiases[ShadowState::shadowCascadeCount - 1];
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

        // Nearest cascade: full geometry up close, quads beyond. Other cascades: quads only.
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

}  // namespace ShadowMapGenerator
