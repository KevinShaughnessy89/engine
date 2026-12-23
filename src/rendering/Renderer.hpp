#pragma once
#include "DisplayState.hpp"
#include "GLState.hpp"
#include "ImageBasedLighting.hpp"
#include "InstancedMeshVertex.hpp"
#include "Model.hpp"
#include "RenderLayer.hpp"
#include "ShaderType.hpp"
#include "ShadowMapGenerator.hpp"
#include "UniformData.hpp"
#include "UniformUpdater.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"

struct InstancedRenderable;

struct ChunkVertexCache {
    std::vector<glm::vec3> vertices;
    int numChunks = 0;
};

struct RenderLayerConfig {
    RenderLayer layer;
    ShaderType shaderType;
};

// Axis-aligned X/Z bounds of the view frustum's world-space corners, used as a cheap coarse
// reject before the precise per-plane frustum test.
struct FrustumXZBounds {
    float minX, maxX, minZ, maxZ;
};

// What the camera can see of the outdoors: all of it, or from in the lodge, what its openings show.
struct OutdoorView {
    bool isVisible = true;
    std::array<glm::vec4, 6> planes{};  // like getFrustrumPlanes(), but no wider than the openings
    bool isFramed = false;              // whether the openings narrow it
    glm::ivec4 frame{0};                // around the openings, in scene pixels: x, y, width, height
};

class Renderer {
   public:
    Renderer() {}

    ImageBasedLighting imageBasedLighting;

    inline static OutdoorView outdoors;  // this frame's, for every pass that draws the outdoors

    // Sky then sun first: neither writes depth, so everything after draws over them. Grass comes
    // before terrain so the ground behind it is never shaded.
    std::vector<RenderLayerConfig> renderOrder = {
        {RenderLayer::Grass, ShaderType::Grass},
        {RenderLayer::Terrain, ShaderType::Terrain},
        // After the ground, so covered sky isn't shaded; before any layer that blends over it.
        {RenderLayer::Skybox, ShaderType::Sky},
        {RenderLayer::Sun, ShaderType::Sun},
        {RenderLayer::Objects, ShaderType::Model},
        {RenderLayer::Animated, ShaderType::AnimatedModel},
        {RenderLayer::TreeImposters, ShaderType::ImposterModel},
        {RenderLayer::Projectiles, ShaderType::Model},
        {RenderLayer::InstancedObjects, ShaderType::InstancedModel},
        {RenderLayer::Weather, ShaderType::Particle},
    };

    void renderBatches(double deltaTime);

    ShaderProgram* useShader(ShaderType shaderType);

    void cullInstances(InstancedRenderable& renderable, entt::entity entity,
                       const std::array<glm::vec4, 6>& frustumPlanes,
                       const FrustumXZBounds& frustumXZBounds, const glm::vec3& cameraPosition,
                       std::vector<InstancedMeshVertex>& visibleInstances);

    void init();
    void updateFramebufferWindowSize();
    void initializeFramebuffer();

    void getBatches(std::unordered_map<RenderLayer, std::vector<entt::entity>>& batches,
                    std::unordered_map<RenderLayer, std::vector<entt::entity>>& instancedBatches,
                    bool shouldCull = true);

    // cullInstances() output buffer; a member so it stays warm across frames, not realloc'd each
    // one.
    std::vector<InstancedMeshVertex> visibleInstancesScratch;
    void initializeQuad();
    void drawQuad();
    void initializeAxisLines();
    void drawAxisLines(ShaderProgram* shader);
    GLuint axisVAO, axisVBO;
    void renderWithBlur();
    void combine();
    void blur();
    void renderVolumetrics();
    int windowWidth;
    int windowHeight;
    GLuint sceneDepthTex;  // a texture, not a renderbuffer, so the volumetric pass can read it
    GLuint volumetricFBO[2], volumetricTex[2];
    static constexpr int volumetricDownscale = 4;
    int volumetricWidth() const {
        return std::max(1, DisplayState::sceneWidth() / volumetricDownscale);
    }
    int volumetricHeight() const {
        return std::max(1, DisplayState::sceneHeight() / volumetricDownscale);
    }
    GLuint quadVAO, quadVBO;
    GLuint sceneFBO, sceneTex;
    GLuint boneSSBO;
    GLuint pingpongFBO[2], pingpongTex[2];
    // Bloom is blurred at a fraction of the scene's size, since it's soft anyway.
    static constexpr int bloomDownscale = 4;
    static constexpr int bloomBlurRounds = 10;
    static constexpr float bloomThreshold = 1.5f;  // scene brightness where bloom starts
    static constexpr float bloomKnee = 0.5f;       // how far below that it eases in
    static constexpr float bloomStrength = 0.15f;  // how much of the blurred bright light is added
    int bloomWidth() const { return std::max(1, DisplayState::sceneWidth() / bloomDownscale); }
    int bloomHeight() const { return std::max(1, DisplayState::sceneHeight() / bloomDownscale); }

    void setCascadeCount(int count) { ShadowMapGenerator::setCascadeCount(count); }

    void setWindowHeight(int height) { this->windowHeight = height; };
    void setWindowWidth(int width) { this->windowWidth = width; };

    std::array<glm::vec4, 6> getFrustrumPlanes();
    void updateOutdoorView();
    std::array<glm::vec3, 8> getFrustumCornersWorldSpace();
    FrustumXZBounds getFrustumXZBounds();
    bool shouldFrustrumCull(const std::array<glm::vec4, 6>& frustumPlanes, const glm::vec3& min,
                            const glm::vec3& max);
    bool shouldOccludeCull(const glm::vec3& targetPoint);
    bool aabbOutsidePlane(const glm::vec4& plane, const glm::vec3& min, const glm::vec3& max);
};
