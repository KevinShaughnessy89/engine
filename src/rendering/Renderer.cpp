#include "Renderer.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/gtc/matrix_access.hpp>
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "CameraConstants.hpp"
#include "CameraController.hpp"
#include "SceneState.hpp"
#include "TextureState.hpp"
#include "UniformUpdater.hpp"
#include "character/AnimationRenderer.hpp"
#include "components/rendering/ChunkRenderable.hpp"
#include "components/rendering/InstanceLOD.hpp"
#include "components/rendering/InstancedRenderable.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SunState.hpp"
#include "rendering/WaterRenderer.hpp"
#include "components/rendering/ViewModel.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/Lodge.hpp"
#include "environment/Weather.hpp"
#include "rendering/BloodMist.hpp"
#include "rendering/Flames.hpp"
#include "rendering/MuzzleFlash.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GrassRenderer.hpp"
#include "rendering/InstanceCulling.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/LightManager.hpp"
#include "rendering/Model.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/OcclusionMapGenerator.hpp"
#include "rendering/RainRenderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/ShadowState.hpp"
#include "rendering/Texture.hpp"
#include "vehicle/VehicleManager.hpp"

void Renderer::init() {
    ZoneScoped;
    initializeFramebuffer();
    initializeQuad();
    initializeAxisLines();
    ShadowMapGenerator::init();
    OcclusionMapGenerator::init();
    SceneDepth::init();
    imageBasedLighting.init();

    glGenBuffers(1, &boneSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, boneSSBO);
    // Sized each frame by AnimationRenderer::updateAnimationState to fit the skeletons in use.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, boneSSBO);
}

void Renderer::updateFramebufferWindowSize() {
    ZoneScoped;
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, DisplayState::sceneWidth(),
                 DisplayState::sceneHeight(), 0, GL_RGBA, GL_FLOAT, NULL);

    for (int i = 0; i < 2; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[i]);
        glBindTexture(GL_TEXTURE_2D, pingpongTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bloomWidth(), bloomHeight(), 0, GL_RGBA,
                     GL_FLOAT, nullptr);
    }

    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, volumetricTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, volumetricWidth(), volumetricHeight(), 0,
                     GL_RGBA, GL_FLOAT, nullptr);
    }

    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, DisplayState::sceneWidth(),
                 DisplayState::sceneHeight(), 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
}

void debug() {
    float vertices[] = {-0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 0.0f, 0.0f, 0.5f, 0.0f};

    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    // layout (location = 0) in vec3 aPos;
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);

    // Use your debug shader
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Optional: clean up immediately
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}

void printVariant(const std::string& name, const UniformValue& value) {
    std::cout << "Updating " << name << " : ";

    if (std::holds_alternative<int>(value)) {
        std::cout << std::get<int>(value);
    } else if (std::holds_alternative<float>(value)) {
        std::cout << std::get<float>(value);
    } else if (std::holds_alternative<glm::vec2>(value)) {
        glm::vec2 v = std::get<glm::vec2>(value);
        std::cout << v.x << ", " << v.y;
    } else if (std::holds_alternative<glm::vec3>(value)) {
        glm::vec3 v = std::get<glm::vec3>(value);
        std::cout << v.x << ", " << v.y << ", " << v.z;
    } else if (std::holds_alternative<glm::vec4>(value)) {
        glm::vec4 v = std::get<glm::vec4>(value);
        std::cout << v.x << ", " << v.y << ", " << v.z << ", " << v.w;
    } else if (std::holds_alternative<glm::mat3>(value)) {
        glm::mat3 m = std::get<glm::mat3>(value);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                std::cout << m[col][row];
                if (col < 2) std::cout << ", ";
            }
            if (row < 2) std::cout << " | ";
        }
    } else if (std::holds_alternative<glm::mat4>(value)) {
        glm::mat4 m = std::get<glm::mat4>(value);
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                std::cout << m[col][row];
                if (col < 3) std::cout << ", ";
            }
            if (row < 3) std::cout << " | ";
        }
    } else {
        std::cout << "Unknown type";
    }

    std::cout << std::endl;
}

ShaderProgram* Renderer::useShader(ShaderType shaderType) {
    ZoneScoped;
    ShaderProgram* shader = Display.getShaderProgramFromType(shaderType);
    shader->use();
    return shader;
}

void Renderer::cullInstances(InstancedRenderable& renderable, entt::entity entity,
                             const std::array<glm::vec4, 6>& frustumPlanes,
                             const FrustumXZBounds& frustumXZBounds,
                             const glm::vec3& cameraPosition,
                             std::vector<InstancedMeshVertex>& visibleInstances) {
    ZoneScoped;
    ZoneValue(renderable.model->allInstances.size());
    visibleInstances.clear();
    if (!outdoors.isVisible) return;

    const InstanceLOD* lod = Registry.try_get<InstanceLOD>(entity);
    // Not tree imposters: testing thousands of them costs far more than drawing their quads.
    const bool canBeHidden = renderable.layer == RenderLayer::InstancedObjects;
    std::array<glm::vec3, 6> planeNormals;
    for (int i = 0; i < 6; ++i) planeNormals[i] = glm::vec3(frustumPlanes[i]);

    // The frustum's X/Z footprint is the coarse area; the planes and LOD side are the exact test.
    GroundRect footprint{{frustumXZBounds.minX, frustumXZBounds.minZ},
                         {frustumXZBounds.maxX, frustumXZBounds.maxZ}};
    // Near variants never draw past their range, so don't scan the rest of the world for them.
    if (lod && !lod->isFarVariant) {
        const glm::vec2 eye(cameraPosition.x, cameraPosition.z);
        footprint.min = glm::max(footprint.min, eye - lod->switchDistance);
        footprint.max = glm::min(footprint.max, eye + lod->switchDistance);
    }
    restrictInstances(entity, *renderable.model, footprint,
                      [&](const InstancedMeshVertex& instance, const InstanceSphere& sphere) {
                          for (int i = 0; i < 6; ++i) {
                              float distance =
                                  glm::dot(planeNormals[i], sphere.center) + frustumPlanes[i].w;
                              if (distance < -sphere.radius) return;
                          }
                          if (lod) {
                              const float distance2 =
                                  glm::distance2(cameraPosition, instance.position);
                              bool isFar = distance2 >= lod->switchDistance * lod->switchDistance;
                              if (isFar != lod->isFarVariant) return;
                              if (distance2 < lod->nearDistance * lod->nearDistance) return;
                          }
                          if (canBeHidden && SceneDepth::hides(sphere)) {
                              DebugState::hiddenInstances++;
                              return;
                          }
                          visibleInstances.push_back(instance);
                      });
    ZoneValue(visibleInstances.size());
}

namespace {
// Model::min/max are in mesh-local space (raw import-time vertex extents), not world space, so
// they must be transformed by the entity's own model matrix before being tested against
// world-space frustum planes -- otherwise anything moved by a KinematicBody/Position (e.g. the
// character walking away from the origin) gets culled using its bounds as if it never moved.
void transformAABBToWorld(const glm::mat4& model, const glm::vec3& localMin,
                          const glm::vec3& localMax, glm::vec3& outMin, glm::vec3& outMax) {
    outMin = glm::vec3(std::numeric_limits<float>::infinity());
    outMax = glm::vec3(-std::numeric_limits<float>::infinity());
    for (int i = 0; i < 8; i++) {
        glm::vec3 corner((i & 1) ? localMax.x : localMin.x, (i & 2) ? localMax.y : localMin.y,
                         (i & 4) ? localMax.z : localMin.z);
        glm::vec3 worldCorner = glm::vec3(model * glm::vec4(corner, 1.0f));
        outMin = glm::min(outMin, worldCorner);
        outMax = glm::max(outMax, worldCorner);
    }
}
}  // namespace

void Renderer::getBatches(
    std::unordered_map<RenderLayer, std::vector<entt::entity>>& batches,
    std::unordered_map<RenderLayer, std::vector<entt::entity>>& instancedBatches, bool shouldCull) {
    ZoneScoped;
    std::array<glm::vec4, 6> frustumPlanes = getFrustrumPlanes();
    FrustumXZBounds frustumXZBounds = getFrustumXZBounds();
    glm::vec3 cameraPosition = Registry.get<ViewState>(CameraController::activeCamera).position;

    auto view1 = Registry.view<Renderable>();
    auto view2 = Registry.view<InstancedRenderable>();
    auto view3 = Registry.view<ChunkRenderable>();

    {
        ZoneScopedN("getBatches: Renderable cull");
        entt::entity hiddenEntity = CameraController::hiddenEntity();
        for (auto entity : view1) {
            auto& t = view1.get<Renderable>(entity);
            // Sun/Skybox are positioned via a dynamic transform in UniformUpdater rather than the
            // model's own static geometry
            if (t.layer == RenderLayer::Sun || t.layer == RenderLayer::Skybox) {
                t.shouldRender = true;
            } else if (Registry.all_of<ViewModel>(entity)) {
                t.shouldRender = CameraController::isFirstPerson() && !Vehicles.isRiding();
            } else if (shouldCull) {
                glm::vec3 worldMin, worldMax;
                transformAABBToWorld(UniformUpdater::calculateModelMatrix(entity),
                                     t.model->getMinCoordinates(), t.model->getMaxCoordinates(),
                                     worldMin, worldMax);
                // The lodge and whatever is in it can show without its openings.
                const bool isIndoors = Lodge::overlaps(worldMin, worldMax);
                t.shouldRender = !shouldFrustrumCull(isIndoors ? frustumPlanes : outdoors.planes,
                                                     worldMin, worldMax);
                if (glm::distance(cameraPosition, 0.5f * (worldMin + worldMax)) > t.maxDistance) {
                    t.shouldRender = false;
                }
            } else {
                t.shouldRender = true;
            }
            if (entity == hiddenEntity) t.shouldRender = false;
            DebugState::LayerRenderStats& stats = DebugState::layerRenderStats[t.layer];
            stats.submitted++;
            if (t.shouldRender) stats.rendered++;
            batches[t.layer].push_back(entity);
        }
    }

    {
        ZoneScopedN("getBatches: InstancedRenderable cull");
        for (auto instancedEntity : view2) {
            auto& renderData = view2.get<InstancedRenderable>(instancedEntity);
            DebugState::LayerRenderStats& stats = DebugState::layerRenderStats[renderData.layer];

            if (shouldCull && !renderData.model->allInstances.empty()) {
                cullInstances(renderData, instancedEntity, outdoors.planes, frustumXZBounds,
                              cameraPosition, visibleInstancesScratch);
                auto distanceTo = [&](const InstancedMeshVertex& instance) {
                    return glm::distance(cameraPosition, instance.position);
                };
                std::vector<InstancedMesh>& meshes = renderData.model->meshes;
                const bool thinsLeaves = std::ranges::any_of(
                    meshes, [](const InstancedMesh& mesh) { return mesh.leafCards > 0; });
                // Nearest first also lets near leaves hide the ones behind before they're shaded.
                if (thinsLeaves) std::ranges::sort(visibleInstancesScratch, {}, distanceTo);
                renderData.model->updateVisibleInstances(visibleInstancesScratch);

                for (InstancedMesh& mesh : meshes) {
                    if (mesh.leafCards == 0) continue;
                    float batchShare = 0.0f;
                    for (size_t i = 0; i < visibleInstancesScratch.size(); i++) {
                        const float share = mesh.leafShare(distanceTo(visibleInstancesScratch[i]));
                        if (mesh.leafBatches.empty() || share < 0.75f * batchShare) {
                            mesh.leafBatches.push_back(
                                {static_cast<GLuint>(i), 0, mesh.leafIndexCount(share)});
                            batchShare = share;
                        }
                        mesh.leafBatches.back().instanceCount++;
                    }
                }

            } else {
                renderData.model->updateVisibleInstances(renderData.model->allInstances);
            }
            stats.submitted +=
                shouldCull ? visibleInstancesScratch.size() : renderData.model->allInstances.size();
            stats.rendered += shouldCull ? (int)visibleInstancesScratch.size()
                                         : (int)renderData.model->allInstances.size();
            instancedBatches[renderData.layer].push_back(instancedEntity);
        }
    }

    {
        ZoneScopedN("getBatches: ChunkRenderable cull");
        for (auto chunkEntity : view3) {
            auto& t = view3.get<ChunkRenderable>(chunkEntity);
            DebugState::LayerRenderStats& stats = DebugState::layerRenderStats[t.layer];
            for (auto& slot : t.model->slots) {
                if (!slot.active) continue;
                slot.shouldRender =
                    !shouldFrustrumCull(outdoors.planes, slot.aabbMin, slot.aabbMax);
                stats.submitted++;
                if (slot.shouldRender) stats.rendered++;
            }
            batches[t.layer].push_back(chunkEntity);
        }
    }
}

void Renderer::renderBatches(double deltaTime) {
    ZoneScoped;

    TracyGpuZone("scene and post");
    std::unordered_map<RenderLayer, std::vector<entt::entity>> batches;
    std::unordered_map<RenderLayer, std::vector<entt::entity>> instancedBatches;

    DebugState::layerRenderStats.clear();
    DebugState::hiddenInstances = 0;

    // First, because the shadow and occlusion passes draw the same pose as the main one.
    AnimationRenderer::updateAnimationState(deltaTime, boneSSBO);
    Light.update();
    RainRenderer::uploadWeather();
    updateOutdoorView();

    {
        ZoneScopedN("renderBatches: sky lighting");
        TracyGpuZone("sky lighting");
        imageBasedLighting.update();
    }

    {
        ZoneScopedN("renderBatches: shadow pass");
        TracyGpuZone("shadow pass");
        ShadowMapGenerator::renderShadowPass();
    }

    {
        ZoneScopedN("renderBatches: spot shadows");
        TracyGpuZone("spot shadows");
        ShadowMapGenerator::renderSpotShadows(Light.shadowCasters());
    }

    // After the shadow pass, which fills the instance buffers with its own list, and before the
    // occlusion and main passes, which draw this camera-culled one.
    SceneDepth::readBack();
    getBatches(batches, instancedBatches);

    {
        ZoneScopedN("renderBatches: occlusion map");
        ZoneValue(DisplayState::sceneWidth());
        TracyGpuZone("occlusion map");
        OcclusionMapGenerator::generateOcclusionMap();
    }

    GLState::setDepthMask(true);
    GLState::setCullFace(true);
    GLState::setDepthTest(true);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
    glViewport(0, 0, DisplayState::sceneWidth(), DisplayState::sceneHeight());
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);  // alpha is the sun mask, and the sky isn't always drawn
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_FRAMEBUFFER_SRGB);

    // Scene alpha is a mask of the visible sun, for bloom. The sun writes 1, and everything drawn
    // over it scales the mask down by how opaque it is instead of writing alpha of its own.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);

    // Keeps the sky, ground and trees to the openings' pixels when that's all of them that shows.
    auto frameOutdoors = [](bool isOutdoors) {
        if (!isOutdoors || !outdoors.isFramed) {
            glDisable(GL_SCISSOR_TEST);
            return;
        }
        glEnable(GL_SCISSOR_TEST);
        glScissor(outdoors.frame.x, outdoors.frame.y, outdoors.frame.z, outdoors.frame.w);
    };

    const bool leafDepthPass = DebugState::leafDepthPass && outdoors.isVisible;
    if (leafDepthPass) {
        // Leaves overlap several deep, so their depth goes in first and only the front one is lit.
        // Being first of all, it also spares lighting the ground, grass and sky behind them.
        ZoneScopedN("renderBatches: leaf depth");
        TracyGpuZone("leaf depth");
        ShaderProgram* depthShader = Display.getLeafDepthShader();
        depthShader->use();
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        for (auto entity : instancedBatches[RenderLayer::InstancedObjects]) {
            auto& renderData = Registry.get<InstancedRenderable>(entity);
            if (!renderData.shouldRender) continue;
            UniformUpdater::updateUniforms(depthShader, entity);
            GLState::applyState(RenderLayer::InstancedObjects, renderData.glStateFlags);
            GLState::setCullFace(false);
            GLState::setDepthMask(true);
            for (auto& mesh : renderData.model->meshes) {
                if (!mesh.isAlphaCutout || mesh.hasAlphaMap) continue;
                for (Texture* texture : mesh.textures) {
                    if (texture->uniform == "textureDiffuse") texture->bindTexture(depthShader, 0);
                }
                UniformUpdater::updateLeafThinningUniforms(depthShader, mesh);
                mesh.render(depthShader, 0, /*bindTextures=*/false);
            }
        }
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }

    for (const auto currentBatch : renderOrder) {
        ZoneScopedN("renderBatches: layer");
        const char* layerName = renderLayerToString(currentBatch.layer);
        ZoneText(layerName, strlen(layerName));
        TracyGpuZoneTransient(gpuLayerZone, layerName, true);

        const bool isOutdoors =
            currentBatch.layer == RenderLayer::Grass || currentBatch.layer == RenderLayer::Terrain ||
            currentBatch.layer == RenderLayer::Skybox || currentBatch.layer == RenderLayer::Sun ||
            currentBatch.layer == RenderLayer::TreeImposters ||
            currentBatch.layer == RenderLayer::InstancedObjects;
        if (isOutdoors && !outdoors.isVisible) continue;
        frameOutdoors(isOutdoors);

        auto& renderableEntities = batches[currentBatch.layer];
        auto& instancedRenderableEntities = instancedBatches[currentBatch.layer];

        // Before the water and weather, which don't hide what's behind them.
        if (currentBatch.layer == RenderLayer::Weather) {
            SceneDepth::capture(sceneDepthTex, sceneFBO);
        }
        // Drawn once everything solid is down, so it blends over what is under the surface.
        if (currentBatch.layer == RenderLayer::Weather && DebugState::showWater &&
            outdoors.isVisible) {
            WaterRenderer::render(Display.getWaterShader(), *this);
        }
        if (currentBatch.layer == RenderLayer::Weather) BloodMist::render();
        if (currentBatch.layer == RenderLayer::Weather) Flames::render();
        if (currentBatch.layer == RenderLayer::Weather) MuzzleFlash::render();
        if (currentBatch.layer == RenderLayer::Weather && outdoors.isVisible) {
            frameOutdoors(true);
            RainRenderer::render();
            frameOutdoors(false);
        }

        ShaderProgram* shader = useShader(currentBatch.shaderType);

        if (currentBatch.layer == RenderLayer::Grass) {
            for (auto terrain : batches[RenderLayer::Terrain]) {
                UniformUpdater::updateUniforms(shader, terrain);
                UniformUpdater::updateTextureUniform(shader, terrain);
                GLState::applyState(currentBatch.layer, GLStateFlags::forLayer(currentBatch.layer));
                GrassRenderer::render(shader, *this, terrain);
            }
        }

        for (auto entity : renderableEntities) {
            auto [renderable, chunkRenderable] =
                Registry.try_get<Renderable, ChunkRenderable>(entity);
            if (renderable && !renderable->shouldRender) continue;

            TextureState::firstFreeTextureID = 0;
            UniformUpdater::updateUniforms(shader, entity);
            UniformUpdater::updateTextureUniform(shader, entity);

            GLState::applyState(currentBatch.layer, renderable ? renderable->glStateFlags
                                                               : chunkRenderable->glStateFlags);

            if (renderable) {
                for (auto& mesh : renderable->model->meshes) {
                    UniformUpdater::updateNormalMapUniform(shader, *mesh);
                    UniformUpdater::updateSpecularMapUniform(shader, *mesh);
                    UniformUpdater::updateEmissiveMapUniform(shader, *mesh);
                    UniformUpdater::updateMaterialUniforms(shader, *mesh);
                    mesh->render(shader, TextureState::firstFreeTextureID);
                }
            } else {
                chunkRenderable->model->render(shader, TextureState::firstFreeTextureID);
            }
        }

        for (auto entity : instancedRenderableEntities) {
            if (!Registry.all_of<InstancedRenderable>(entity)) continue;

            auto& renderData = Registry.get<InstancedRenderable>(entity);
            if (renderData.shouldRender) {
                TextureState::firstFreeTextureID = 0;

                UniformUpdater::updateUniforms(shader, entity);
                UniformUpdater::updateTextureUniform(shader, entity);

                GLState::applyState(currentBatch.layer, renderData.glStateFlags);
                for (auto& mesh : renderData.model->meshes) {
                    UniformUpdater::updateNormalMapUniform(shader, mesh);
                    UniformUpdater::updateAlphaMapUniform(shader, mesh);
                    UniformUpdater::updateAlphaCutoutUniform(shader, mesh);
                    UniformUpdater::updateLeafThinningUniforms(shader, mesh);
                    UniformUpdater::updateMaterialUniforms(shader, mesh);
                    if (mesh.hasAlphaMap) {
                        GLState::setDepthMask(false);
                        GLState::setCullFace(false);
                    } else if (mesh.isAlphaCutout) {
                        GLState::setCullFace(false);
                        if (leafDepthPass && currentBatch.layer == RenderLayer::InstancedObjects) {
                            // The leaf depth pass already found the front leaf at each pixel.
                            GLState::setDepthFunc(GL_EQUAL);
                            GLState::setDepthMask(false);
                        }
                    }
                    mesh.render(shader, TextureState::firstFreeTextureID);
                    if (mesh.hasAlphaMap) {
                        // Depth goes in after blending, so fog doesn't see through the leaves.
                        GLState::setDepthMask(true);
                        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                        shader->setBool("depthOnly", true);
                        mesh.render(shader, TextureState::firstFreeTextureID,
                                    /*bindTextures=*/false);
                        shader->setBool("depthOnly", false);
                        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    }
                    if (mesh.hasAlphaMap || mesh.isAlphaCutout) {
                        GLState::setDepthFunc(renderData.glStateFlags.depthFunc);
                        GLState::setDepthMask(true);
                        GLState::setCullFace(true);
                    }
                }
            }
        }

        if (currentBatch.layer == RenderLayer::Objects && DebugState::showAxisGizmo) {
            auto& view = Registry.get<ViewState>(CameraController::activeCamera);
            shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                                  CameraConstants::WORLD_UP_AXIS));
            shader->setMat4("projection", DisplayState::perspectiveMatrix);
            drawAxisLines(shader);
        }
    }
    frameOutdoors(false);
    glBlendFunc(GLState::current.blendSrcFactor, GLState::current.blendDstFactor);
    {
        ZoneScopedN("renderBatches: blur");
        renderWithBlur();
    }
    glDisable(GL_FRAMEBUFFER_SRGB);
}

void Renderer::initializeQuad() {
    ZoneScoped;
    float quadVertices[] = {
        // positions   // texCoords
        -1.0f, 1.0f, 0.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, -1.0f, 1.0f, 0.0f,

        -1.0f, 1.0f, 0.0f, 1.0f, 1.0f,  -1.0f, 1.0f, 0.0f, 1.0f, 1.0f,  1.0f, 1.0f};

    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);

    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

    // Positions
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    // Texture Coords
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);  // Unbind
}

void Renderer::drawQuad() {
    ZoneScoped;
    glBindVertexArray(quadVAO);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

// World-space X/Y/Z gizmo through the origin, reusing modelShader (model.vert's normal/texCoord
// attributes are just zeroed -- harmless, since model.frag no longer reads them) so drawing it
// costs a VAO swap and no shader/program switch.
void Renderer::initializeAxisLines() {
    ZoneScoped;
    float axisLength = 500.0f;
    float axisVertices[] = {
        // position (vec4)             normal (vec3)      texCoords (vec2)
        -axisLength, 0.0f,        0.0f,        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        axisLength,  0.0f,        0.0f,        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,

        0.0f,        -axisLength, 0.0f,        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f,        axisLength,  0.0f,        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,

        0.0f,        0.0f,        -axisLength, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f,        0.0f,        axisLength,  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    };

    glGenVertexArrays(1, &axisVAO);
    glGenBuffers(1, &axisVBO);

    glBindVertexArray(axisVAO);
    glBindBuffer(GL_ARRAY_BUFFER, axisVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(axisVertices), axisVertices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(4 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 9 * sizeof(float), (void*)(7 * sizeof(float)));
    glEnableVertexAttribArray(2);

    glBindVertexArray(0);
}

void Renderer::drawAxisLines(ShaderProgram* shader) {
    ZoneScoped;
    shader->setMat4("model", glm::mat4(1.0f));
    shader->setBool("useDiffuseMap", false);
    glBindVertexArray(axisVAO);

    shader->setVec3("tint", glm::vec3(1.0f, 0.0f, 0.0f));
    glDrawArrays(GL_LINES, 0, 2);
    shader->setVec3("tint", glm::vec3(0.0f, 1.0f, 0.0f));
    glDrawArrays(GL_LINES, 2, 2);
    shader->setVec3("tint", glm::vec3(0.0f, 0.0f, 1.0f));
    glDrawArrays(GL_LINES, 4, 2);

    glBindVertexArray(0);
}

void Renderer::initializeFramebuffer() {
    ZoneScoped;
    // Scene framebuffer - just stores the rendered scene
    glGenFramebuffers(1, &sceneFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);

    glGenTextures(1, &sceneTex);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, DisplayState::sceneWidth(),
                 DisplayState::sceneHeight(), 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex, 0);

    // Alpha holds the sun mask (see renderBatches); read it as 1 so debug previews stay opaque.
    // The bloom blit copies the stored value and ignores this.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);

    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        std::cout << "OpenGL error after texture setup: " << std::hex << err << std::endl;
    }
    glGenTextures(1, &sceneDepthTex);
    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, DisplayState::sceneWidth(),
                 DisplayState::sceneHeight(), 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                           sceneDepthTex, 0);

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    std::string statusString;

    switch (status) {
        case GL_FRAMEBUFFER_COMPLETE:
            statusString = "GL_FRAMEBUFFER_COMPLETE";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER";
            break;
        case GL_FRAMEBUFFER_UNSUPPORTED:
            statusString = "GL_FRAMEBUFFER_UNSUPPORTED";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE";
            break;
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
            statusString = "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS";
            break;
        default:
            statusString = "UNKNOWN_STATUS";
            break;
    }

    glGenFramebuffers(2, pingpongFBO);
    glGenTextures(2, pingpongTex);
    for (int i = 0; i < 2; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[i]);
        glBindTexture(GL_TEXTURE_2D, pingpongTex[i]);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bloomWidth(), bloomHeight(), 0, GL_RGBA,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        // Bright scene color in rgb, the sun mask in alpha.
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pingpongTex[i],
                               0);
    }

    glGenFramebuffers(2, volumetricFBO);
    glGenTextures(2, volumetricTex);
    for (int i = 0; i < 2; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, volumetricFBO[i]);
        glBindTexture(GL_TEXTURE_2D, volumetricTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, volumetricWidth(), volumetricHeight(), 0,
                     GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               volumetricTex[i], 0);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::renderWithBlur() {
    ZoneScoped;
    renderVolumetrics();
    blur();
    combine();
}

// For mist.glsl, which the light shafts and the final fog both read.
static void setMistUniforms(ShaderProgram* shader) {
    shader->setFloat("mistDensity",
                     DebugState::mistEnabled ? 3.912f / DebugState::mistVisibility : 0.0f);
    shader->setFloat("mistBase", DebugState::seaLevel);
    shader->setFloat("mistHeight", DebugState::mistHeight);
}

// Marches each quarter-size pixel's view ray through the shadow maps, then blurs away the jitter.
void Renderer::renderVolumetrics() {
    ZoneScoped;
    if (!DebugState::volumetricsEnabled) return;
    TracyGpuZone("volumetrics");
    GLState::setBlend(false);
    glBindFramebuffer(GL_FRAMEBUFFER, volumetricFBO[0]);
    glViewport(0, 0, volumetricWidth(), volumetricHeight());

    {
        TracyGpuZone("volumetrics: march");
        ShaderProgram* shader = Display.getVolumetricShader();
        shader->use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
        shader->setInt("sceneDepth", 0);
        glActiveTexture(GL_TEXTURE0 + ShadowState::shadowMapTextureUnit);
        glBindTexture(GL_TEXTURE_2D_ARRAY, ShadowState::shadowTextureArray);
        shader->setInt("shadowMapArray", ShadowState::shadowMapTextureUnit);
        glActiveTexture(GL_TEXTURE0);

        const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
        glm::mat4 viewMatrix = glm::lookAtRH(view.position, view.position + view.forward,
                                             CameraConstants::WORLD_UP_AXIS);
        shader->setMat3("cameraBasis", glm::transpose(glm::mat3(viewMatrix)));
        shader->setVec3("cameraPosition", view.position);
        float tanHalfFovY = std::tan(glm::radians(DisplayState::perspectiveFOV) * 0.5f);
        shader->setVec2("tanHalfFov", glm::vec2(tanHalfFovY * DisplayState::aspect, tanHalfFovY));
        shader->setFloat("nearPlane", DisplayState::nearPlane);
        shader->setFloat("farPlane", DisplayState::farPlane);

        // Same light the terrain gets: toward sun.position, at sun.directLight().
        const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
        glm::vec3 sunDirection =
            glm::length(sun.position) > 0.0f ? glm::normalize(sun.position) : glm::vec3(0.0f);
        shader->setVec3("sunDirection", sunDirection);
        shader->setVec3("sunColor", sun.directLight());

        // Rain and snow in the air scatter more light, which thickens the headlamp's beam.
        const float falling = Weather::rain + Weather::snow;
        shader->setFloat("density", DebugState::volumetricDensity * glm::mix(1.0f, 4.0f, falling));
        shader->setFloat("maxDistance", DebugState::volumetricMaxDistance);
        shader->setInt("stepCount", DebugState::volumetricSteps);
        shader->setFloat("anisotropy", DebugState::volumetricAnisotropy);
        shader->setFloat("spotScattering", DebugState::volumetricSpotScattering);
        setMistUniforms(shader);
        shader->setFloat("mistScattering", DebugState::mistScattering);
        drawQuad();
    }

    ShaderProgram* blurShader = Display.getBlurShader();
    blurShader->use();
    blurShader->setInt("image", 0);
    {
        TracyGpuZone("volumetrics: blur");
        for (int pass = 0; pass < 2; ++pass) {
            glBindFramebuffer(GL_FRAMEBUFFER, volumetricFBO[1 - pass]);
            blurShader->setBool("horizontal", pass == 0);
            glBindTexture(GL_TEXTURE_2D, volumetricTex[pass]);
            drawQuad();
        }
    }
}

// Shrinks the sun mask and the scene's bright light, then blurs them across and down. One round
// leaves the glow square (the footprint of the blur itself); repeating it rounds the glow off into
// a circle.
void Renderer::blur() {
    ZoneScoped;
    TracyGpuZone("bloom");
    // The blit carries the sun mask (in alpha) down to bloom size, into the buffer the blur starts
    // by overwriting.
    {
        TracyGpuZone("bloom: downsample");
        glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFBO);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, pingpongFBO[1]);
        glBlitFramebuffer(0, 0, DisplayState::sceneWidth(), DisplayState::sceneHeight(), 0, 0,
                          bloomWidth(), bloomHeight(), GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    GLState::setBlend(false);
    glViewport(0, 0, bloomWidth(), bloomHeight());

    ShaderProgram* extractShader = Display.getBloomExtractShader();
    extractShader->use();
    {
        TracyGpuZone("bloom: extract");
        glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[0]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        extractShader->setInt("scene", 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, pingpongTex[1]);
        extractShader->setInt("sunMask", 1);
        extractShader->setFloat("threshold", bloomThreshold);
        extractShader->setFloat("knee", bloomKnee);
        drawQuad();
    }
    glActiveTexture(GL_TEXTURE0);

    ShaderProgram* blurShader = Display.getBlurShader();
    blurShader->use();
    blurShader->setInt("image", 0);
    glActiveTexture(GL_TEXTURE0);
    glViewport(0, 0, bloomWidth(), bloomHeight());

    {
        TracyGpuZone("bloom: blur");
        for (int pass = 0; pass < 2 * bloomBlurRounds; ++pass) {
            int source = pass % 2;
            glBindFramebuffer(GL_FRAMEBUFFER, pingpongFBO[1 - source]);
            glClear(GL_COLOR_BUFFER_BIT);
            blurShader->setBool("horizontal", source == 0);
            glBindTexture(GL_TEXTURE_2D, pingpongTex[source]);
            drawQuad();
        }
    }
}

void Renderer::combine() {
    ZoneScoped;
    TracyGpuZone("combine");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowWidth, windowHeight);
    // Whatever was drawn last decides the depth state left in GLState::current. If that left
    // depthMask=false, the depth clear below would silently no-op, and
    // the full-screen quad would then be depth-tested against whatever's left in the default
    // framebuffer's depth buffer -- normally harmless leftover data, but a real window resize
    // (e.g. alt-enter fullscreen) makes the driver reallocate that depth buffer with fresh
    // contents, which can fail GL_LEQUAL and discard the quad entirely, leaving the screen
    // showing just the clear color. The quad doesn't need depth testing at all, so clear
    // properly and disable it outright, via the setters so GLState::current stays in sync.
    GLState::setDepthMask(true);
    GLState::setDepthTest(false);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    ShaderProgram* combineShader = Display.getCombineShader();
    combineShader->use();

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex);  // original scene
    combineShader->setInt("sceneTex", 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, pingpongTex[0]);  // final blurred bloom
    combineShader->setInt("bloomBlur", 1);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, volumetricTex[0]);
    combineShader->setInt("volumetricTex", 2);
    combineShader->setFloat("volumetricStrength", DebugState::volumetricsEnabled ? 1.0f : 0.0f);

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    combineShader->setInt("sceneDepth", 3);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_CUBE_MAP, SceneState::environmentMap);
    combineShader->setInt("skyMap", 4);
    glActiveTexture(GL_TEXTURE0);

    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::mat4 viewMatrix =
        glm::lookAtRH(view.position, view.position + view.forward, CameraConstants::WORLD_UP_AXIS);
    combineShader->setMat3("cameraBasis", glm::transpose(glm::mat3(viewMatrix)));
    float tanHalfFovY = std::tan(glm::radians(DisplayState::perspectiveFOV) * 0.5f);
    combineShader->setVec2("tanHalfFov",
                           glm::vec2(tanHalfFovY * DisplayState::aspect, tanHalfFovY));
    combineShader->setFloat("nearPlane", DisplayState::nearPlane);
    combineShader->setFloat("farPlane", DisplayState::farPlane);
    combineShader->setVec3("cameraPosition", view.position);
    setMistUniforms(combineShader);
    combineShader->setBool("fogEnabled", DebugState::fogEnabled);
    // Blended as powers, since visibility spans from metres to tens of kilometres.
    const float clear = DebugState::fogVisibility;
    combineShader->setFloat(
        "fogVisibility",
        clear * std::pow(std::min(Weather::rainVisibility / clear, 1.0f), Weather::rain) *
            std::pow(std::min(Weather::snowVisibility / clear, 1.0f), Weather::snow));

    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    float brightness = glm::dot(sun.sunColor, glm::vec3(0.2126f, 0.7152f, 0.0722f));
    constexpr float glowStrength = 2.0f;
    combineShader->setVec3("sunGlowColor", sun.sunColor * std::max(0.0f, brightness - 0.1f) *
                                               sun.intensity * glowStrength);
    combineShader->setFloat("bloomStrength", bloomStrength);

    drawQuad();
}
bool Renderer::shouldFrustrumCull(const std::array<glm::vec4, 6>& frustumPlanes,
                                  const glm::vec3& min, const glm::vec3& max) {
    for (const auto& plane : frustumPlanes) {
        if (aabbOutsidePlane(plane, min, max)) {
            return true;  // Cull this model
        }
    }
    return false;
}

std::array<glm::vec4, 6> Renderer::getFrustrumPlanes() {
    ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);

    glm::mat4 viewMatrix =
        glm::lookAtRH(view.position, view.position + view.forward, CameraConstants::WORLD_UP_AXIS);

    glm::mat4 vp = DisplayState::perspectiveMatrix * viewMatrix;

    std::array<glm::vec4, 6> planes;

    planes[0] = glm::row(vp, 3) + glm::row(vp, 0);  // Left
    planes[1] = glm::row(vp, 3) - glm::row(vp, 0);  // Right
    planes[2] = glm::row(vp, 3) + glm::row(vp, 1);  // Bottom
    planes[3] = glm::row(vp, 3) - glm::row(vp, 1);  // Top
    planes[4] = glm::row(vp, 3) + glm::row(vp, 2);  // Near
    planes[5] = glm::row(vp, 3) - glm::row(vp, 2);  // Far

    for (auto& p : planes) {
        float len = glm::length(glm::vec3(p));
        p /= len;
    }
    return planes;
}

void Renderer::updateOutdoorView() {
    ZoneScoped;
    outdoors = {};
    outdoors.planes = getFrustrumPlanes();
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    if (!Lodge::contains(view.position)) return;

    // The bounds on screen of every window and the open door, from -1 to 1 each way.
    const glm::mat4 toClip =
        DisplayState::perspectiveMatrix * glm::lookAtRH(view.position, view.position + view.forward,
                                                        CameraConstants::WORLD_UP_AXIS);
    glm::vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
    outdoors.isVisible = false;
    for (const std::array<glm::vec3, 4>& opening : Lodge::openings()) {
        glm::vec2 openingLow(std::numeric_limits<float>::max());
        glm::vec2 openingHigh(std::numeric_limits<float>::lowest());
        for (int i = 0; i < 4; i++) {
            const glm::vec4 corner = toClip * glm::vec4(opening[i], 1.0f);
            const glm::vec4 next = toClip * glm::vec4(opening[(i + 1) % 4], 1.0f);
            constexpr float nearest = 0.05f;
            auto include = [&](const glm::vec4& clip) {
                openingLow = glm::min(openingLow, glm::vec2(clip) / clip.w);
                openingHigh = glm::max(openingHigh, glm::vec2(clip) / clip.w);
            };
            if (corner.w >= nearest) include(corner);
            // An edge that runs past the camera is cut short; what's behind can't be projected.
            if ((corner.w >= nearest) != (next.w >= nearest)) {
                include(glm::mix(corner, next, (nearest - corner.w) / (next.w - corner.w)));
            }
        }
        constexpr float slack = 0.01f;
        openingLow = glm::max(openingLow - slack, glm::vec2(-1.0f));
        openingHigh = glm::min(openingHigh + slack, glm::vec2(1.0f));
        if (openingLow.x >= openingHigh.x || openingLow.y >= openingHigh.y) continue;
        low = glm::min(low, openingLow);
        high = glm::max(high, openingHigh);
        outdoors.isVisible = true;
    }
    if (!outdoors.isVisible) {
        outdoors.planes[0] = glm::vec4(0.0f, 0.0f, 0.0f, std::numeric_limits<float>::lowest());
        return;
    }

    outdoors.planes[0] = glm::row(toClip, 0) - low.x * glm::row(toClip, 3);
    outdoors.planes[1] = high.x * glm::row(toClip, 3) - glm::row(toClip, 0);
    outdoors.planes[2] = glm::row(toClip, 1) - low.y * glm::row(toClip, 3);
    outdoors.planes[3] = high.y * glm::row(toClip, 3) - glm::row(toClip, 1);
    for (int i = 0; i < 4; i++) outdoors.planes[i] /= glm::length(glm::vec3(outdoors.planes[i]));

    const glm::vec2 size(DisplayState::sceneWidth(), DisplayState::sceneHeight());
    const glm::ivec2 first(glm::floor((0.5f * low + 0.5f) * size));
    const glm::ivec2 last(glm::ceil((0.5f * high + 0.5f) * size));
    outdoors.isFramed = true;
    outdoors.frame = glm::ivec4(first, last - first);
}

std::array<glm::vec3, 8> Renderer::getFrustumCornersWorldSpace() {
    ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);

    glm::mat4 viewMatrix =
        glm::lookAtRH(view.position, view.position + view.forward, CameraConstants::WORLD_UP_AXIS);

    // Build corners from the projection's near/far tangent extents and rotate them into world
    // space via inverse(view) alone, rather than inverting the full view-projection matrix.
    // With nearPlane=0.1/farPlane=1000 the projection matrix is poorly conditioned (10000:1
    // depth ratio), so inverting view-projection every frame recovered corners that jittered by
    // a fraction of a unit from float rounding, moving the frustum's bounding radius depending
    // on camera orientation even though the frustum's shape (and true radius) never changes
    // under a pure rotation. inverse(view) is a rigid transform (condition number 1), so this
    // is exact.
    glm::mat4 invView = glm::inverse(viewMatrix);

    float tanHalfFovY = std::tan(glm::radians(DisplayState::perspectiveFOV) * 0.5f);
    float nearY = tanHalfFovY * DisplayState::nearPlane;
    float nearX = nearY * DisplayState::aspect;
    float farY = tanHalfFovY * DisplayState::farPlane;
    float farX = farY * DisplayState::aspect;

    std::array<glm::vec3, 8> corners = {
        glm::vec3(-nearX, -nearY, -DisplayState::nearPlane),
        glm::vec3(-nearX, nearY, -DisplayState::nearPlane),
        glm::vec3(nearX, -nearY, -DisplayState::nearPlane),
        glm::vec3(nearX, nearY, -DisplayState::nearPlane),
        glm::vec3(-farX, -farY, -DisplayState::farPlane),
        glm::vec3(-farX, farY, -DisplayState::farPlane),
        glm::vec3(farX, -farY, -DisplayState::farPlane),
        glm::vec3(farX, farY, -DisplayState::farPlane),
    };

    for (auto& c : corners) c = glm::vec3(invView * glm::vec4(c, 1.0f));
    return corners;
}

FrustumXZBounds Renderer::getFrustumXZBounds() {
    auto corners = getFrustumCornersWorldSpace();

    FrustumXZBounds bounds{corners[0].x, corners[0].x, corners[0].z, corners[0].z};
    for (const auto& c : corners) {
        bounds.minX = std::min(bounds.minX, c.x);
        bounds.maxX = std::max(bounds.maxX, c.x);
        bounds.minZ = std::min(bounds.minZ, c.z);
        bounds.maxZ = std::max(bounds.maxZ, c.z);
    }
    return bounds;
}

bool Renderer::aabbOutsidePlane(const glm::vec4& plane, const glm::vec3& min,
                                const glm::vec3& max) {
    glm::vec3 positiveVertex = min;
    if (plane.x >= 0) positiveVertex.x = max.x;
    if (plane.y >= 0) positiveVertex.y = max.y;
    if (plane.z >= 0) positiveVertex.z = max.z;

    float distance = plane.x * positiveVertex.x + plane.y * positiveVertex.y +
                     plane.z * positiveVertex.z + plane.w;
    return distance < 0;  // fully behind (outside) this plane
}

bool Renderer::shouldOccludeCull(const glm::vec3& targetPoint) {
    ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    glm::vec3 cameraPosition = view.position;
    int numSamples = 8;
    glm::vec3 toChunk = targetPoint - cameraPosition;

    for (int i = 1; i < numSamples; i++) {
        float t = static_cast<float>(i) / numSamples;
        glm::vec3 samplePos = cameraPosition + toChunk * t;
        // Baked heightmap lookup; an unloaded chunk along the ray simply can't occlude.
        float terrainHeight;
        if (Chunks.sampleBakedHeight(samplePos.x, samplePos.z, terrainHeight) &&
            terrainHeight > samplePos.y) {
            return true;
        }
    }
    return false;
}
