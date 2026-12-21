#include "ShadowMapGenerator.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "CameraConstants.hpp"
#include "CameraController.hpp"
#include "rendering/InstanceCulling.hpp"
#include "components/rendering/AnimationState.hpp"
#include "components/rendering/ViewModel.hpp"
#include "components/rendering/ViewState.hpp"
#include "components/rendering/ChunkRenderable.hpp"
#include "components/rendering/CloseUpTree.hpp"
#include "components/rendering/InstanceLOD.hpp"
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
    for (int i = 1; i <= shadowCascadeCount; i++) {
        float p = (float)i / shadowCascadeCount;
        float logSplit = nearPlane * std::pow(farPlane / nearPlane, p);
        float uniSplit = nearPlane + (farPlane - nearPlane) * p;
        splits[i] = lambda * logSplit + (1 - lambda) * uniSplit;
    }

    return splits;
}

// What each cascade's map was last drawn for; a zero radius means it holds nothing yet.
struct DrawnCascade {
    glm::vec3 center{0.0f};
    glm::vec3 lightDir{0.0f};
    float radius = 0.0f;
    bool redraw = false;  // whether this frame draws it again
};
std::array<DrawnCascade, CascadeData::maxCascades> drawnCascades;

// Trees shadow only the near cascades; the last one is left to the distant hills.
int treeCascadeCount() { return std::max(1, ShadowState::shadowCascadeCount - 1); }

bool castsInstancedShadow(RenderLayer layer) {
    return layer != RenderLayer::Weather && layer != RenderLayer::TreeImposters;
}

// A model that can cast shadows, placed once a frame for every light that draws it.
struct ModelCaster {
    entt::entity entity;
    Model* model;
    glm::mat4 transform;
    int skinSlot;
    bool bounded;  // false when the model's bounds are unknown, so it's never culled
    glm::vec3 center, halfExtent;  // local bounds

    void draw(ShaderProgram* shader) const {
        shader->setMat4("model", transform);
        shader->setInt("skinSlot", skinSlot);
        model->render(shader, 0, /*bindTextures=*/false);
    }
};

std::vector<ModelCaster> collectModelCasters() {
    std::vector<ModelCaster> casters;
    for (auto [entity, renderable] : Registry.view<Renderable>().each()) {
        if (renderable.layer == RenderLayer::Skybox || renderable.layer == RenderLayer::Sun)
            continue;
        // It floats at the camera, where it would block the headlamp.
        if (Registry.all_of<ViewModel>(entity)) continue;
        glm::vec3 localMin = renderable.model->getMinCoordinates();
        glm::vec3 localMax = renderable.model->getMaxCoordinates();
        bool bounded = true;
        for (int axis = 0; axis < 3; axis++) {
            bounded = bounded && std::isfinite(localMin[axis]) && std::isfinite(localMax[axis]);
        }
        auto* animation = Registry.try_get<AnimationState>(entity);
        casters.push_back({entity, renderable.model, UniformUpdater::calculateModelMatrix(entity),
                           animation ? animation->skinSlot : -1, bounded,
                           0.5f * (localMin + localMax), 0.5f * (localMax - localMin)});
    }
    return casters;
}

void drawTerrain(ShaderProgram* shader, const std::function<bool(const ChunkSlot&)>& keep) {
    shader->setMat4("model", glm::mat4(1.0f));
    shader->setInt("skinSlot", -1);
    for (auto [entity, renderable] : Registry.view<ChunkRenderable>().each()) {
        renderable.model->render(shader, 0, /*ignoreCulling=*/true, /*bindTextures=*/false,
                                 GL_TRIANGLES, keep);
    }
}

// Whether a box (center, half extents, in toClip's input space) can shadow the cascade.
bool boxReachesCascade(const glm::mat4& toClip, const glm::vec3& center,
                       const glm::vec3& halfExtent) {
    glm::vec3 clip(toClip * glm::vec4(center, 1.0f));
    glm::vec3 reach(0.0f);
    for (int axis = 0; axis < 3; axis++) {
        reach += glm::abs(glm::vec3(toClip[axis])) * halfExtent[axis];
    }
    // No near limit: depth clamping keeps casters far toward the sun.
    return std::abs(clip.x) <= 1.0f + reach.x && std::abs(clip.y) <= 1.0f + reach.y &&
           clip.z - reach.z <= 1.0f;
}

// A cascade's world-to-clip matrix, with its clip units per world unit along each light axis.
struct CascadeBox {
    glm::mat4 toClip;
    glm::vec3 clipScale;

    explicit CascadeBox(const glm::mat4& matrix) : toClip(matrix) {
        glm::mat3 rows = glm::transpose(glm::mat3(matrix));
        clipScale = glm::vec3(glm::length(rows[0]), glm::length(rows[1]), glm::length(rows[2]));
    }

    bool reaches(const InstanceSphere& sphere) const {
        glm::vec3 clip(toClip * glm::vec4(sphere.center, 1.0f));
        glm::vec3 limit = 1.0f + sphere.radius * clipScale;
        return std::abs(clip.x) <= limit.x && std::abs(clip.y) <= limit.y && clip.z <= limit.z;
    }
};

// One instanced model's shadow casters this frame; each cascade draws a prefix of each list.
struct InstancedCaster {
    InstancedModel* model = nullptr;
    const ShadowImposter* imposter = nullptr;
    GLuint fullCount[CascadeData::maxCascades] = {};  // full-detail instances each cascade draws
    GLuint quadCount[CascadeData::maxCascades] = {};  // quads each cascade draws
};

// Uploads instances whose shadows can land in a tree cascade, ordered by first cascade reached.
std::vector<InstancedCaster> collectInstancedCasters() {
    ZoneScoped;
    std::vector<InstancedCaster> casters;

    // Nothing past the last cascade being redrawn needs instances this frame.
    int cascadeCount = treeCascadeCount();
    while (cascadeCount > 1 && !drawnCascades[cascadeCount - 1].redraw) cascadeCount--;
    std::vector<CascadeBox> boxes;
    for (int i = 0; i < cascadeCount; i++) {
        boxes.emplace_back(ShadowMapGenerator::lightSpaceMatrices[i]);
    }
    const glm::vec3 cameraPosition = Registry.get<ViewState>(CameraController::activeCamera).position;
    const float lodDistance = TerrainConfig::treeShadowLODDistance;

    // The boxes' X/Z footprint, stretched a box depth sunward for casters past their near side.
    GroundRect footprint{glm::vec2(std::numeric_limits<float>::max()),
                         glm::vec2(std::numeric_limits<float>::lowest())};
    for (const CascadeBox& box : boxes) {
        const glm::mat4 toWorld = glm::inverse(box.toClip);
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
    }

    // Indexed by the first cascade an instance reaches; reused to avoid reallocating.
    static std::vector<InstancedMeshVertex> nearby[CascadeData::maxCascades];
    static std::vector<InstancedMeshVertex> distant[CascadeData::maxCascades];
    static std::vector<InstancedMeshVertex> fullList, quadList;

    for (auto [entity, renderable] : Registry.view<InstancedRenderable>().each()) {
        if (!castsInstancedShadow(renderable.layer)) continue;
        if (Registry.all_of<CloseUpTree>(entity)) continue;  // its plainer model casts for it

        InstancedModel* model = renderable.model;
        const auto* imposter = Registry.try_get<ShadowImposter>(entity);
        // Ground cover isn't drawn past its range, so its shadow shouldn't be either.
        const auto* lod = Registry.try_get<InstanceLOD>(entity);
        const float casterRange = lod && !imposter ? lod->switchDistance
                                                   : std::numeric_limits<float>::infinity();

        for (int i = 0; i < cascadeCount; i++) {
            nearby[i].clear();
            distant[i].clear();
        }
        restrictInstances(entity, *model, footprint,
                          [&](const InstancedMeshVertex& instance, const InstanceSphere& sphere) {
                              float distance = glm::distance(cameraPosition, instance.position);
                              if (distance >= casterRange) return;
                              int first = 0;
                              while (first < cascadeCount && !boxes[first].reaches(sphere)) first++;
                              if (first == cascadeCount) return;
                              bool isNear = !imposter || distance < lodDistance;
                              (isNear ? nearby : distant)[first].push_back(instance);
                          });

        // Cascade boxes nest, so cascade i draws every instance first reached at i or nearer.
        InstancedCaster caster{model, imposter};
        fullList.clear();
        for (int i = 0; i < cascadeCount; i++) {
            fullList.insert(fullList.end(), nearby[i].begin(), nearby[i].end());
            caster.fullCount[i] = static_cast<GLuint>(fullList.size());
        }
        model->updateVisibleInstances(fullList);

        if (imposter) {
            // Cascade 0 draws only distant trees as quads, so its own lead the list.
            quadList.assign(distant[0].begin(), distant[0].end());
            caster.quadCount[0] = static_cast<GLuint>(quadList.size());
            quadList.insert(quadList.end(), nearby[0].begin(), nearby[0].end());
            for (int i = 1; i < cascadeCount; i++) {
                quadList.insert(quadList.end(), nearby[i].begin(), nearby[i].end());
                quadList.insert(quadList.end(), distant[i].begin(), distant[i].end());
                caster.quadCount[i] = static_cast<GLuint>(quadList.size());
            }
            imposter->quad->updateVisibleInstances(quadList);
        }
        casters.push_back(caster);
    }
    return casters;
}

void drawFullGeometry(InstancedModel& model, const glm::mat4& lightSpaceMatrix, GLuint count) {
    if (count == 0) return;
    TracyGpuZone("shadow: full trees");
    ShaderProgram* shader = Display.getInstancedShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);

    // Alpha-mapped leaves stay solid: cut out at shadow resolution they'd leave almost no canopy.
    for (auto& mesh : model.meshes) {
        shader->setBool("isAlphaCutout", mesh.isAlphaCutout);
        if (mesh.isAlphaCutout) {
            for (Texture* texture : mesh.textures) {
                if (texture->uniform == "textureDiffuse") texture->bindTexture(shader, 0);
            }
        }
        GLuint indexLimit = std::numeric_limits<GLuint>::max();
        float maxShare = 1.0f;
        if (mesh.leafCards > 0) {
            maxShare = std::min(
                1.0f, static_cast<float>(InstancedMesh::shadowLeafCards) / mesh.leafCards);
            indexLimit = mesh.leafIndexCount(maxShare);
        }
        UniformUpdater::updateLeafThinningUniforms(shader, mesh, maxShare);
        mesh.render(shader, 0, /*bindTextures=*/false, 0, count, indexLimit);
    }
}

void drawQuads(const InstancedCaster& caster, const glm::mat4& lightSpaceMatrix,
               const glm::vec3& sunDirection, GLuint count) {
    if (count == 0) return;
    TracyGpuZone("shadow: tree quads");
    const ShadowImposter& imposter = *caster.imposter;

    // The shader picks each tree's baked view from the sun direction in that tree's own frame.
    ShaderProgram* shader = Display.getImposterShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);
    shader->setVec3("centerOffset", imposter.centerOffset);
    shader->setVec3("sunDirection", sunDirection);
    shader->setFloat("gridRes", static_cast<float>(imposter.gridRes));

    for (auto& mesh : imposter.quad->meshes) {
        mesh.render(shader, 0, /*bindTextures=*/true, 0, count);
    }
}

// A spot light's shadow cone, out to its shadow range: only what's inside it can block the light.
struct SpotCone {
    glm::vec3 position;
    glm::vec3 direction;  // unit
    float range;
    float sinHalfAngle;
    float cosHalfAngle;

    bool reaches(const glm::vec3& center, float radius) const {
        glm::vec3 offset = center - position;
        float distanceSq = glm::dot(offset, offset);
        float reach = range + radius;
        if (distanceSq > reach * reach) return false;
        float along = glm::dot(offset, direction);
        float across = std::sqrt(std::max(distanceSq - along * along, 0.0f));
        // Distance past the cone's side; behind the apex it underestimates, so never culls wrongly.
        return cosHalfAngle * across - sinHalfAngle * along <= radius;
    }
};

// Everything in a spot light's cone that can block it, drawn into the bound depth map.
void drawSpotCasters(const ShadowMapGenerator::SpotShadowCaster& caster, const SpotCone& cone,
                     const std::vector<ModelCaster>& models, const glm::mat4& lightSpaceMatrix) {
    ShaderProgram* shader = Display.getShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);

    drawTerrain(shader, [&](const ChunkSlot& slot) {
        return cone.reaches(0.5f * (slot.aabbMin + slot.aabbMax),
                            0.5f * glm::length(slot.aabbMax - slot.aabbMin));
    });

    for (const ModelCaster& model : models) {
        if (model.entity == caster.ignored) continue;
        if (model.bounded) {
            glm::mat3 axes(model.transform);
            float scale =
                std::max({glm::length(axes[0]), glm::length(axes[1]), glm::length(axes[2])});
            glm::vec3 center(model.transform * glm::vec4(model.center, 1.0f));
            if (!cone.reaches(center, glm::length(model.halfExtent) * scale)) continue;
        }
        model.draw(shader);
    }

    // Full geometry only: the sun's distant-tree quads are baked for the sun's direction.
    glm::vec2 lamp(caster.position.x, caster.position.z);
    GroundRect reach{lamp - caster.range, lamp + caster.range};
    static std::vector<InstancedMeshVertex> instances;  // reused to avoid reallocating
    for (auto [entity, renderable] : Registry.view<InstancedRenderable>().each()) {
        if (!castsInstancedShadow(renderable.layer)) continue;
        if (Registry.all_of<CloseUpTree>(entity)) continue;

        instances.clear();
        restrictInstances(entity, *renderable.model, reach,
                          [&](const InstancedMeshVertex& instance, const InstanceSphere& sphere) {
                              if (cone.reaches(sphere.center, sphere.radius))
                                  instances.push_back(instance);
                          });
        if (instances.empty()) continue;

        renderable.model->updateVisibleInstances(instances);
        drawFullGeometry(*renderable.model, lightSpaceMatrix,
                         static_cast<GLuint>(instances.size()));
    }
}

}  // namespace

namespace ShadowMapGenerator {

void init() {
    initializeShadowMap();
    initSpotShadows();
}

void initializeShadowMap() {
    drawnCascades = {};
    glGenFramebuffers(1, &ShadowState::shadowMapFBO);

    glGenTextures(1, &ShadowState::shadowTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::shadowTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, ShadowState::shadowMapSize,
                 ShadowState::shadowMapSize, ShadowState::shadowCascadeCount, 0, GL_DEPTH_COMPONENT,
                 GL_FLOAT, nullptr);

    // NEAREST, since the shader does its own 3x3 PCF over raw depth compares.
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    // Outside the covered area reads as max depth, i.e. not in shadow.
    float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, borderColor);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    // Checked against layer 0; renderShadowPass() retargets the attachment per cascade.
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
    // Starts from the current cascades, since it's only refilled when the shadow pass runs.
    glBufferData(GL_UNIFORM_BUFFER, sizeof(ShadowState::cascadeData), &ShadowState::cascadeData,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    // Binding point 0 must match the CascadeData block in shadows.glsl.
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
    CascadeData& data = ShadowState::cascadeData;
    auto packed = [](glm::vec4* values, int i) -> float& { return values[i / 4][i % 4]; };
    const int count = ShadowState::shadowCascadeCount;
    lightSpaceMatrices.resize(count);  // keeps the matrices of cascades that aren't redrawn

    // The nearest cascade is redrawn every frame; the others take turns, one a frame.
    static int frame = 0;
    const int cascadeTurn = 1 + frame++ % std::max(1, count - 1);

    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const SunState& sunState = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    // Turning the light shifts every texel against the world, so it follows the sun in steps.
    const glm::vec3 sunDirection = glm::normalize(sunState.position);
    if (glm::dot(sunDirection, ShadowState::shadowSunDirection) <
        std::cos(glm::radians(ShadowState::sunDirectionStepDegrees))) {
        ShadowState::shadowSunDirection = sunDirection;
    }
    const glm::vec3 lightDir = ShadowState::shadowSunDirection;
    // Fixed light axes, so cascade centers snap to a texel grid that doesn't move with them.
    const glm::mat4 lightAxes =
        glm::lookAt(lightDir, glm::vec3(0.0f), CameraConstants::WORLD_UP_AXIS);
    const glm::mat4 fromLightAxes = glm::inverse(lightAxes);

    // The last cascade is set aside for distant hills, so it doesn't coarsen the near ones.
    int nearCount = std::max(1, count - 1);
    auto splits = computeCascadeSplits(nearCount, DisplayState::nearPlane,
                                       ShadowState::shadowFarPlane, ShadowState::cascadeSplitLambda);
    if (count > nearCount) splits.push_back(ShadowState::distantShadowEnd);

    const float tanHalfFov = std::tan(glm::radians(DisplayState::perspectiveFOV) * 0.5f);
    // Squared distance from the view axis to a frustum corner, per unit of depth.
    const float cornerSlope =
        tanHalfFov * tanHalfFov * (1.0f + DisplayState::aspect * DisplayState::aspect);
    const float margin = 10.0f;  // room along the light past each cascade's bounding sphere

    for (int i = 0; i < count; i++) {
        // Bound this slice of the view with a sphere, whose size doesn't change as the camera turns.
        float sliceNear = splits[i];
        float sliceFar = splits[i + 1];
        float centerDepth =
            std::min(sliceFar, 0.5f * (sliceNear + sliceFar) * (1.0f + cornerSlope));
        float radius = std::sqrt((sliceFar - centerDepth) * (sliceFar - centerDepth) +
                                 sliceFar * sliceFar * cornerSlope);
        const float spare = i == 0 ? 0.0f : radius * ShadowState::cascadeReuseMargin;
        radius += spare;
        float texel = 2.0f * radius / ShadowState::shadowMapSize;

        // Snapping the center to whole texels across the light stops edges shimmering as you walk.
        glm::vec3 sceneCenter = view.position + glm::normalize(view.forward) * centerDepth;
        DrawnCascade& drawn = drawnCascades[i];
        // Redrawn early once the view leaves the area it covers, or the sun jumps.
        const bool stillCovers = drawn.radius == radius &&
                                 glm::distance(sceneCenter, drawn.center) <= spare &&
                                 glm::dot(lightDir, drawn.lightDir) > std::cos(glm::radians(1.0f));
        drawn.redraw = i == 0 || i == cascadeTurn || !stillCovers;
        if (drawn.redraw) {
            drawn.center = sceneCenter;
            drawn.lightDir = lightDir;
            drawn.radius = radius;
        }

        glm::vec4 center = lightAxes * glm::vec4(sceneCenter, 1.0f);
        center.x = std::floor(center.x / texel) * texel;
        center.y = std::floor(center.y / texel) * texel;
        glm::vec3 snapped(fromLightAxes * center);

        // Every corner is within radius of the center, so depth runs margin to 2 * radius + margin.
        float lightDistance = radius + margin;
        float depthSpan = 2.0f * radius + margin;
        glm::mat4 lightView = glm::lookAt(snapped + lightDir * lightDistance, snapped,
                                          CameraConstants::WORLD_UP_AXIS);
        glm::mat4 matrix =
            glm::ortho(-radius, radius, -radius, radius, margin, margin + depthSpan) * lightView;

        // A reused map must be read with the matrix it was drawn with.
        if (drawn.redraw) lightSpaceMatrices[i] = matrix;
        data.lightSpaceMatrices[i] = lightSpaceMatrices[i];
        packed(data.cascadeSplits, i) = sliceFar;
        // In [0,1] map depth, scaled to texels: a flat NDC bias here was worth metres of slop.
        packed(data.cascadeBiases, i) = ShadowState::cascadeBiasTexels * texel / depthSpan;
        packed(data.cascadeTexelSizes, i) = texel;
    }
    data.params = glm::vec4(ShadowState::cascadeBlendFraction, static_cast<float>(count),
                            ShadowState::normalOffsetTexels, 0.0f);

    // Unused slots: splits at FLT_MAX so the shader never selects them, the rest mirrors the last.
    const int last = count - 1;
    for (int i = count; i < CascadeData::maxCascades; i++) {
        data.lightSpaceMatrices[i] = data.lightSpaceMatrices[last];
        packed(data.cascadeSplits, i) = std::numeric_limits<float>::max();
        packed(data.cascadeBiases, i) = packed(data.cascadeBiases, last);
        packed(data.cascadeTexelSizes, i) = packed(data.cascadeTexelSizes, last);
    }

    // Uploaded once a frame here; every shader that reads the cascades shares this buffer.
    glBindBuffer(GL_UNIFORM_BUFFER, ShadowState::cascadeUBO);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(ShadowState::cascadeData),
                    &ShadowState::cascadeData);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void renderShadowPass() {
    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    // With the sun's light at zero (below the horizon) its shadows can't show, so skip them.
    const glm::vec3 sunLight = sun.sunColor * sun.lightStrength;
    if (std::max({sunLight.r, sunLight.g, sunLight.b}) <= 0.0f) return;

    computeLightSpaceMatrices();
    std::vector<InstancedCaster> instancedCasters = collectInstancedCasters();
    // The tree quads face the stepped direction the cascades were rendered from.
    const glm::vec3 sunDirection = ShadowState::shadowSunDirection;

    const std::vector<ModelCaster> modelCasters = collectModelCasters();
    ShaderProgram* shadowShader = Display.getShadowDepthShader();

    glViewport(0, 0, ShadowState::shadowMapSize, ShadowState::shadowMapSize);
    glBindFramebuffer(GL_FRAMEBUFFER, ShadowState::shadowMapFBO);
    // Earlier passes leave depth writes or testing off, and then this pass would store nothing.
    GLState::setDepthMask(true);
    GLState::setDepthTest(true);
    GLState::setCullFace(false);
    // Hills between the sun and the shadow box still block light when the sun is low.
    GLState::setDepthClamp(true);
    for (int i = 0; i < ShadowState::shadowCascadeCount; i++) {
        if (!drawnCascades[i].redraw) continue;
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  ShadowState::shadowTextureArray, 0, i);
        glClear(GL_DEPTH_BUFFER_BIT);  // clears only the attached layer, so once per cascade

        const glm::mat4& toClip = lightSpaceMatrices[i];
        shadowShader->use();
        shadowShader->setMat4("lightSpaceMatrix", toClip);

        drawTerrain(shadowShader, [&](const ChunkSlot& slot) {
            return boxReachesCascade(toClip, 0.5f * (slot.aabbMin + slot.aabbMax),
                                     0.5f * (slot.aabbMax - slot.aabbMin));
        });
        for (const ModelCaster& caster : modelCasters) {
            if (!caster.bounded ||
                boxReachesCascade(toClip * caster.transform, caster.center, caster.halfExtent))
                caster.draw(shadowShader);
        }

        // Nearest cascade: full geometry up close, quads beyond. Other near cascades: quads only.
        if (i >= treeCascadeCount()) continue;
        for (const InstancedCaster& caster : instancedCasters) {
            if (i == 0 || !caster.imposter) {
                drawFullGeometry(*caster.model, toClip, caster.fullCount[i]);
            }
            if (caster.imposter) drawQuads(caster, toClip, sunDirection, caster.quadCount[i]);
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
    const std::vector<ModelCaster> modelCasters = collectModelCasters();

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
        // Holds the whole lit cone, and any blocker lies between the light and what it lights.
        const SpotCone cone{caster.position, forward, caster.range, std::sin(0.5f * fov),
                            std::cos(0.5f * fov)};
        drawSpotCasters(caster, cone, modelCasters, viewProjection);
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
