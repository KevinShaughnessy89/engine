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
    ZoneScoped;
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

// What a map was last drawn for; a zero radius means it holds nothing yet.
struct DrawnMap {
    glm::vec3 center{0.0f};
    glm::vec3 lightDir{0.0f};
    float radius = 0.0f;
    glm::mat4 toClip{1.0f};
    bool redraw = false;  // whether this frame draws it again
};

// A cascade fades from its previous map to its current one, so the sun's steps don't show.
struct CascadeMaps {
    std::array<DrawnMap, 2> maps;
    int current = 0;
    float share = 1.0f;  // how much of the current one shows
    float fadeSeconds = 1.0f;
    double lastChange = 0.0;

    // Lasts about as long as the last map did, so one fade ends as the next begins.
    void startFade(double now) {
        fadeSeconds = std::clamp(0.95f * static_cast<float>(now - lastChange), 0.25f, 20.0f);
        lastChange = now;
        share = 0.0f;
    }
    // Hurries when the next map is already waiting.
    void advanceFade(float seconds, bool hurry) {
        const float length = hurry ? std::min(fadeSeconds, 0.5f) : fadeSeconds;
        share = std::min(1.0f, share + seconds / length);
    }
};
std::array<CascadeMaps, CascadeData::maxCascades> cascadeMaps;

// The nearest cascade's ground and trees, kept apart from the models that move over them.
struct StaticShadow {
    GLuint texture = 0;
    DrawnMap drawn;
    size_t signature = 0;  // of the ground and trees it was drawn from
};
// Two are faded between while the third is drawn a slice of the trees at a time.
std::array<StaticShadow, 3> staticShadows;
constexpr int staticSlices = 6;
int shownStatic = 0;
int previousStatic = 1;
int nextStatic = 2;
int nextSlice = -1;  // the next one's progress: -1 not begun, staticSlices finished and waiting
// The slices to draw this frame, and into which.
int targetStatic = 2;
int firstSlice = 0;
int endSlice = 0;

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
        ZoneScoped;
        shader->setMat4("model", transform);
        shader->setInt("skinSlot", skinSlot);
        model->render(shader, 0, /*bindTextures=*/false);
    }
};

std::vector<ModelCaster> collectModelCasters() {
    ZoneScoped;
    std::vector<ModelCaster> casters;
    const glm::vec3 eye = Registry.get<ViewState>(CameraController::activeCamera).position;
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
        const glm::mat4 transform = UniformUpdater::calculateModelMatrix(entity);
        if (glm::distance(eye, glm::vec3(transform[3])) > renderable.maxDistance) continue;
        casters.push_back({entity, renderable.model, transform,
                           animation ? animation->skinSlot : -1, bounded,
                           0.5f * (localMin + localMax), 0.5f * (localMax - localMin)});
    }
    return casters;
}

void drawTerrain(ShaderProgram* shader, const std::function<bool(const ChunkSlot&)>& keep) {
    TracyGpuZone("shadow: terrain");
    ZoneScoped;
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
    // By position in the list of cascades collected for.
    GLuint fullCount[CascadeData::maxCascades] = {};  // full-detail instances each cascade draws
    GLuint quadCount[CascadeData::maxCascades] = {};  // quads each cascade draws
};

// Uploads instances whose shadows can land in these cascades, ordered by first cascade reached.
// Without fullTrees every tree is a quad. Of sliceCount even shares, only the given slice is kept.
std::vector<InstancedCaster> collectInstancedCasters(const std::vector<glm::mat4>& cascades,
                                                     bool fullTrees, int slice = 0,
                                                     int sliceCount = 1) {
    ZoneScoped;
    std::vector<InstancedCaster> casters;
    if (cascades.empty()) return casters;

    const int cascadeCount = static_cast<int>(cascades.size());
    std::vector<CascadeBox> boxes;
    for (const glm::mat4& matrix : cascades) boxes.emplace_back(matrix);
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
                              // By position, so a tree keeps its slice from frame to frame.
                              if (sliceCount > 1 &&
                                  std::hash<float>{}(instance.position.x) % sliceCount != slice)
                                  return;
                              bool isNear = !imposter || (fullTrees && distance < lodDistance);
                              (isNear ? nearby : distant)[first].push_back(instance);
                          });

        // Each cascade also draws what nearer ones reached, which costs little and misses nothing.
        InstancedCaster caster{model, imposter};
        fullList.clear();
        quadList.clear();
        for (int i = 0; i < cascadeCount; i++) {
            fullList.insert(fullList.end(), nearby[i].begin(), nearby[i].end());
            quadList.insert(quadList.end(), distant[i].begin(), distant[i].end());
            caster.fullCount[i] = static_cast<GLuint>(fullList.size());
            caster.quadCount[i] = static_cast<GLuint>(quadList.size());
        }
        if (fullList.empty() && quadList.empty()) continue;
        if (!fullList.empty()) model->updateVisibleInstances(fullList);
        if (!quadList.empty()) imposter->quad->updateVisibleInstances(quadList);
        casters.push_back(caster);
    }
    return casters;
}

void drawFullGeometry(InstancedModel& model, const glm::mat4& lightSpaceMatrix, GLuint count) {
    ZoneScoped;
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
    ZoneScoped;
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
    ZoneScoped;
    ShaderProgram* shader = Display.getShadowDepthShader();
    shader->use();
    shader->setMat4("lightSpaceMatrix", lightSpaceMatrix);

    if (Renderer::outdoors.isVisible) {
        drawTerrain(shader, [&](const ChunkSlot& slot) {
            return cone.reaches(0.5f * (slot.aabbMin + slot.aabbMax),
                                0.5f * glm::length(slot.aabbMax - slot.aabbMin));
        });
    }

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

    if (!Renderer::outdoors.isVisible) return;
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
    ZoneScoped;
    initializeShadowMap();
    initSpotShadows();
}

void initializeShadowMap() {
    ZoneScoped;
    cascadeMaps = {};
    glGenFramebuffers(1, &ShadowState::shadowMapFBO);

    glGenTextures(1, &ShadowState::shadowTextureArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::shadowTextureArray);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, ShadowState::shadowMapSize,
                 ShadowState::shadowMapSize, 2 * ShadowState::shadowCascadeCount, 0, GL_DEPTH_COMPONENT,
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

    nextSlice = -1;
    for (StaticShadow& cached : staticShadows) {
        glDeleteTextures(1, &cached.texture);
        cached = {};
        glGenTextures(1, &cached.texture);
        glBindTexture(GL_TEXTURE_2D, cached.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, ShadowState::shadowMapSize,
                     ShadowState::shadowMapSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        // Copying needs a complete texture, so rule out the mipmaps it doesn't have.
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glBindTexture(GL_TEXTURE_2D, 0);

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
    ZoneScoped;
    CascadeData& data = ShadowState::cascadeData;
    auto packed = [](glm::vec4* values, int i) -> float& { return values[i / 4][i % 4]; };
    const int count = ShadowState::shadowCascadeCount;

    // The nearest cascade gets its models every frame; the others' maps take turns, one a frame.
    static int frame = 0;
    const int turnCount = std::max(1, count - 1);
    const int turn = frame++ % (2 * turnCount);

    const double now = glfwGetTime();
    static double lastTime = now;
    const float elapsed = std::min(static_cast<float>(now - lastTime), 0.25f);
    lastTime = now;

    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const SunState& sunState = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    // Turning the light shifts every texel against the world, so it follows the sun in steps.
    const glm::vec3 sunDirection = glm::normalize(sunState.position);
    if (glm::dot(sunDirection, ShadowState::shadowSunDirection) <
        std::cos(glm::radians(ShadowState::sunDirectionStepDegrees))) {
        ShadowState::shadowSunDirection = sunDirection;
    }
    const glm::vec3 lightDir = ShadowState::shadowSunDirection;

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
        // The nearest is centered on the camera instead, so that looking around never outruns it.
        if (i == 0) radius = sliceFar * std::sqrt(1.0f + cornerSlope);
        const float spare = radius * ShadowState::cascadeReuseMargin;
        radius += spare;
        const float texel = 2.0f * radius / ShadowState::shadowMapSize;
        const float depthSpan = 2.0f * radius + margin;

        glm::vec3 sceneCenter = view.position;
        if (i > 0) sceneCenter += glm::normalize(view.forward) * centerDepth;

        auto aim = [&](DrawnMap& map, const glm::vec3& direction) {
            // Snapped to whole texels on fixed light axes, so edges don't shimmer as you walk.
            const glm::mat4 lightAxes =
                glm::lookAt(direction, glm::vec3(0.0f), CameraConstants::WORLD_UP_AXIS);
            glm::vec4 center = lightAxes * glm::vec4(sceneCenter, 1.0f);
            center.x = std::floor(center.x / texel) * texel;
            center.y = std::floor(center.y / texel) * texel;
            const glm::vec3 snapped(glm::inverse(lightAxes) * center);

            // Every corner is within radius of the center, so depth runs margin to depthSpan.
            const glm::mat4 lightView = glm::lookAt(snapped + direction * (radius + margin),
                                                    snapped, CameraConstants::WORLD_UP_AXIS);
            map.center = sceneCenter;
            map.lightDir = direction;
            map.radius = radius;
            map.toClip = glm::ortho(-radius, radius, -radius, radius, margin, margin + depthSpan) *
                         lightView;
            map.redraw = true;
        };
        auto covers = [&](const DrawnMap& map) {
            return map.radius == radius && glm::distance(sceneCenter, map.center) <= spare &&
                   glm::dot(lightDir, map.lightDir) > std::cos(glm::radians(3.0f));
        };

        CascadeMaps& cascade = cascadeMaps[i];
        if (i > 0) {
            for (DrawnMap& map : cascade.maps) map.redraw = false;
            const bool sunMoved = lightDir != cascade.maps[cascade.current].lightDir;
            cascade.advanceFade(elapsed, sunMoved);
            if (!covers(cascade.maps[1 - cascade.current])) cascade.share = 1.0f;

            const bool myTurn = i == 1 + turn % turnCount;
            DrawnMap& current = cascade.maps[cascade.current];
            if (!covers(current)) {
                const bool sunJumped =
                    glm::dot(lightDir, current.lightDir) <= std::cos(glm::radians(3.0f));
                // Drawn for the same sun where possible, so that turning around doesn't jump it.
                aim(current, sunJumped ? lightDir : glm::vec3(current.lightDir));
                if (sunJumped) {
                    cascade.share = 1.0f;
                    cascade.lastChange = now;
                }
            } else if (myTurn && cascade.share >= 1.0f && sunMoved) {
                cascade.current = 1 - cascade.current;
                aim(cascade.maps[cascade.current], lightDir);
                cascade.startFade(now);
            } else if (myTurn) {
                // Only brings the models and the area covered up to date.
                const bool refreshPrevious = turn >= turnCount && cascade.share < 1.0f;
                DrawnMap& map =
                    cascade.maps[refreshPrevious ? 1 - cascade.current : cascade.current];
                aim(map, glm::vec3(map.lightDir));
            }
        }

        if (i == 0) {
            // Changes when chunks or trees that reach the box do, or how trees are drawn.
            auto signatureOf = [&](const glm::mat4& toClip) {
                size_t hash = 0;
                auto mix = [&](auto value) {
                    hash ^= std::hash<decltype(value)>{}(value) + 0x9e3779b97f4a7c15ull +
                            (hash << 6) + (hash >> 2);
                };
                for (auto [entity, chunk] : Registry.view<ChunkRenderable>().each()) {
                    for (const ChunkSlot& slot : chunk.model->slots) {
                        if (!slot.active ||
                            !boxReachesCascade(toClip, 0.5f * (slot.aabbMin + slot.aabbMax),
                                               0.5f * (slot.aabbMax - slot.aabbMin)))
                            continue;
                        mix(slot.lod);
                        mix(slot.lod2Fallback);
                        for (int axis = 0; axis < 3; axis++) {
                            mix(slot.aabbMin[axis]);
                            mix(slot.aabbMax[axis]);
                        }
                    }
                }
                for (auto [entity, instanced] : Registry.view<InstancedRenderable>().each()) {
                    if (!castsInstancedShadow(instanced.layer)) continue;
                    mix(instanced.model->allInstances.data());
                    mix(instanced.model->allInstances.size());
                }
                mix(TrunkGrid::current().get());
                mix(TerrainConfig::treeShadowLODDistance);
                mix(TerrainConfig::leafThinningStart);
                mix(TerrainConfig::leafThinningFalloff);
                return hash;
            };

            cascade.advanceFade(elapsed, nextSlice == staticSlices);
            if (!covers(staticShadows[previousStatic].drawn)) cascade.share = 1.0f;
            const bool usable =
                ShadowState::cacheNearShadows && covers(staticShadows[shownStatic].drawn);
            if (!ShadowState::cacheNearShadows || !covers(staticShadows[nextStatic].drawn)) {
                nextSlice = -1;
            }

            auto showNext = [&] {
                const int freed = previousStatic;
                previousStatic = shownStatic;
                shownStatic = nextStatic;
                nextStatic = freed;
                nextSlice = -1;
            };
            if (usable && nextSlice == staticSlices && cascade.share >= 1.0f) {
                showNext();
                cascade.startFade(now);
            }

            const StaticShadow& shown = staticShadows[shownStatic];
            if (nextSlice < 0 &&
                (!usable || lightDir != shown.drawn.lightDir ||
                 glm::distance(view.position, shown.drawn.center) > 0.4f * spare ||
                 signatureOf(shown.drawn.toClip) != shown.signature)) {
                StaticShadow& next = staticShadows[nextStatic];
                aim(next.drawn, lightDir);
                next.signature = signatureOf(next.drawn.toClip);
                nextSlice = 0;
            }
            firstSlice = endSlice = 0;
            if (nextSlice >= 0 && nextSlice < staticSlices) {
                targetStatic = nextStatic;
                firstSlice = nextSlice;
                endSlice = usable ? nextSlice + 1 : staticSlices;
                nextSlice = endSlice;
            }
            if (!usable) {
                // What was showing no longer fits the view, so there's nothing to fade from.
                showNext();
                cascade.share = 1.0f;
                cascade.lastChange = now;
            }

            // Its two layers are refilled from the cached maps every frame.
            cascade.current = 0;
            cascade.maps[0] = staticShadows[shownStatic].drawn;
            cascade.maps[1] = staticShadows[previousStatic].drawn;
            cascade.maps[0].redraw = true;
            cascade.maps[1].redraw = cascade.share < 1.0f;
        }
        data.lightSpaceMatrices[i] = cascade.maps[cascade.current].toClip;
        data.previousMatrices[i] = cascade.maps[1 - cascade.current].toClip;
        packed(data.currentLayers, i) = static_cast<float>(2 * i + cascade.current);
        packed(data.previousLayers, i) = static_cast<float>(2 * i + 1 - cascade.current);
        packed(data.currentShares, i) = cascade.share;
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
        data.previousMatrices[i] = data.previousMatrices[last];
        packed(data.currentLayers, i) = packed(data.currentLayers, last);
        packed(data.previousLayers, i) = packed(data.previousLayers, last);
        packed(data.currentShares, i) = packed(data.currentShares, last);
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
    ZoneScoped;
    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    // With the sun's light at zero (below the horizon) its shadows can't show, so skip them.
    const glm::vec3 sunLight = sun.sunColor * sun.lightStrength;
    if (std::max({sunLight.r, sunLight.g, sunLight.b}) <= 0.0f) return;

    computeLightSpaceMatrices();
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

    if (firstSlice < endSlice) {
        ZoneScopedN("static shadow slices");
        ZoneValue(endSlice - firstSlice);
        TracyGpuZone("static shadow slices");
        const StaticShadow& next = staticShadows[targetStatic];
        const glm::mat4& toClip = next.drawn.toClip;
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, next.texture, 0);
        if (firstSlice == 0) {
            glClear(GL_DEPTH_BUFFER_BIT);
            shadowShader->use();
            shadowShader->setMat4("lightSpaceMatrix", toClip);
            drawTerrain(shadowShader, [&](const ChunkSlot& slot) {
                return boxReachesCascade(toClip, 0.5f * (slot.aabbMin + slot.aabbMax),
                                         0.5f * (slot.aabbMax - slot.aabbMin));
            });
        }
        // All at once needs only one pass over the trees.
        const bool whole = firstSlice == 0 && endSlice == staticSlices;
        for (int slice = firstSlice; slice < (whole ? 1 : endSlice); slice++) {
            for (const InstancedCaster& caster : collectInstancedCasters(
                     {toClip}, /*fullTrees=*/true, slice, whole ? 1 : staticSlices)) {
                drawFullGeometry(*caster.model, toClip, caster.fullCount[0]);
                if (caster.imposter) {
                    drawQuads(caster, toClip, next.drawn.lightDir, caster.quadCount[0]);
                }
            }
        }
    }
    {
        TracyGpuZone("static shadow copy");
        for (int layer = 0; layer < 2; layer++) {
            if (!cascadeMaps[0].maps[layer].redraw) continue;
            const int cached = layer == 0 ? shownStatic : previousStatic;
            glCopyImageSubData(staticShadows[cached].texture, GL_TEXTURE_2D, 0, 0, 0, 0,
                               ShadowState::shadowTextureArray, GL_TEXTURE_2D_ARRAY, 0, 0, 0,
                               layer, ShadowState::shadowMapSize, ShadowState::shadowMapSize, 1);
        }
    }

    std::vector<glm::mat4> redrawn;  // the later cascades that draw trees this frame
    for (int i = 1; i < treeCascadeCount(); i++) {
        for (const DrawnMap& map : cascadeMaps[i].maps) {
            if (map.redraw) redrawn.push_back(map.toClip);
        }
    }
    const std::vector<InstancedCaster> instancedCasters =
        collectInstancedCasters(redrawn, /*fullTrees=*/false);
    int treeList = 0;  // which of those maps comes next

    for (int layer = 0; layer < 2 * ShadowState::shadowCascadeCount; layer++) {
        const int i = layer / 2;
        const DrawnMap& map = cascadeMaps[i].maps[layer % 2];
        ZoneScopedN("shadow cascade");
        ZoneValue(i);
        static const char* cascadeNames[] = {"cascade 0", "cascade 1", "cascade 2", "cascade 3",
                                             "cascade 4", "cascade 5", "cascade 6", "cascade 7"};
        TracyGpuZoneTransient(cascadeZone, cascadeNames[i], map.redraw);
        if (!map.redraw) continue;
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                  ShadowState::shadowTextureArray, 0, layer);
        // The first already holds the ground and trees; clearing affects only the attached layer.
        if (i > 0) glClear(GL_DEPTH_BUFFER_BIT);

        const glm::mat4& toClip = map.toClip;
        shadowShader->use();
        shadowShader->setMat4("lightSpaceMatrix", toClip);

        if (i > 0) {
            drawTerrain(shadowShader, [&](const ChunkSlot& slot) {
                return boxReachesCascade(toClip, 0.5f * (slot.aabbMin + slot.aabbMax),
                                         0.5f * (slot.aabbMax - slot.aabbMin));
            });
        }
        {
            TracyGpuZone("shadow: models");
            for (const ModelCaster& caster : modelCasters) {
                if (!caster.bounded ||
                    boxReachesCascade(toClip * caster.transform, caster.center, caster.halfExtent))
                    caster.draw(shadowShader);
            }
        }

        // Past the nearest cascade, trees are all quads.
        if (i == 0 || i >= treeCascadeCount()) continue;
        for (const InstancedCaster& caster : instancedCasters) {
            drawFullGeometry(*caster.model, toClip, caster.fullCount[treeList]);
            if (caster.imposter) {
                drawQuads(caster, toClip, map.lightDir, caster.quadCount[treeList]);
            }
        }
        treeList++;
    }

    GLState::setDepthClamp(false);
    GLState::setCullFace(true);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void initSpotShadows() {
    ZoneScoped;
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
        TracyGpuZone("spot shadow light");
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
