#include "DebugPanel.hpp"

#include <format>
#include <tracy/Tracy.hpp>

#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/CloseUpTree.hpp"
#include "components/rendering/InstanceLOD.hpp"
#include "components/rendering/TerrainTreeImposter.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/TerrainConfig.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "imgui.h"
#include "items/Campfire.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/GrassRenderer.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/OcclusionMapGenerator.hpp"
#include "rendering/RenderLayer.hpp"
#include "rendering/ShadowState.hpp"
#include "rendering/sky/SunHelper.hpp"
#include "vehicle/VehicleManager.hpp"
#include "weapon/Weapon.hpp"

namespace {

// Only covers the enum values GLStateFlags actually uses (see rendering/GLState.hpp) -- this is a
// diagnostic label, not a general GL enum decoder.
const char* glEnumToString(GLenum value) {
    switch (value) {
        case GL_NEVER:
            return "GL_NEVER";
        case GL_LESS:
            return "GL_LESS";
        case GL_EQUAL:
            return "GL_EQUAL";
        case GL_LEQUAL:
            return "GL_LEQUAL";
        case GL_GREATER:
            return "GL_GREATER";
        case GL_NOTEQUAL:
            return "GL_NOTEQUAL";
        case GL_GEQUAL:
            return "GL_GEQUAL";
        case GL_ALWAYS:
            return "GL_ALWAYS";
        case GL_ZERO:
            return "GL_ZERO";
        case GL_ONE:
            return "GL_ONE";
        case GL_SRC_ALPHA:
            return "GL_SRC_ALPHA";
        case GL_ONE_MINUS_SRC_ALPHA:
            return "GL_ONE_MINUS_SRC_ALPHA";
        default:
            return "?";
    }
}

void debugGLStateBoolRow(const char* label, bool tracked, bool actual) {
    bool match = tracked == actual;
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    ImGui::TextUnformatted(tracked ? "true" : "false");
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(actual ? "true" : "false");
    ImGui::TableSetColumnIndex(3);
    ImGui::TextColored(match ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                       match ? "OK" : "MISMATCH");
}

void debugGLStateEnumRow(const char* label, GLenum tracked, GLenum actual) {
    bool match = tracked == actual;
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    ImGui::TextUnformatted(glEnumToString(tracked));
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(glEnumToString(actual));
    ImGui::TableSetColumnIndex(3);
    ImGui::TextColored(match ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                       match ? "OK" : "MISMATCH");
}

const char* framebufferStatusToString(GLenum status) {
    ZoneScoped;
    switch (status) {
        case GL_FRAMEBUFFER_COMPLETE:
            return "COMPLETE";
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
            return "INCOMPLETE_ATTACHMENT";
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
            return "INCOMPLETE_MISSING_ATTACHMENT";
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
            return "INCOMPLETE_DRAW_BUFFER";
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
            return "INCOMPLETE_READ_BUFFER";
        case GL_FRAMEBUFFER_UNSUPPORTED:
            return "UNSUPPORTED";
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
            return "INCOMPLETE_MULTISAMPLE";
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
            return "INCOMPLETE_LAYER_TARGETS";
        default:
            return "UNKNOWN";
    }
}

// Reports glCheckFramebufferStatus for `fbo`, plus the center-texel color (if readBuffer !=
// GL_NONE) and/or depth (if readDepth), and -- if previewTexture is a plain sampler2D (0 to skip,
// e.g. the default framebuffer or a texture-array target ImGui's fixed shader can't sample) -- a
// live thumbnail of it. This is what isolated the alt-enter black screen to combine() rather than
// the scene pass itself; the thumbnail makes that same kind of break visible at a glance instead
// of requiring single-pixel guesswork.
void debugFramebufferRow(const char* label, GLuint fbo, GLenum readBuffer, int width, int height,
                         bool readDepth, GLuint previewTexture = 0) {
    ZoneScoped;
    ZoneText(label, strlen(label));
    GLint prevReadFBO = 0, prevReadBuffer = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFBO);
    glGetIntegerv(GL_READ_BUFFER, &prevReadBuffer);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    GLenum status = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
    bool complete = status == GL_FRAMEBUFFER_COMPLETE;

    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::TextColored(complete ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                       "[%s]", framebufferStatusToString(status));

    if (readBuffer != GL_NONE) {
        glReadBuffer(readBuffer);
        float pixel[4] = {-1, -1, -1, -1};
        ZoneScopedN("debugFramebufferRow: glReadPixels color (GPU sync)");
        glReadPixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_FLOAT, pixel);
        ImGui::Text("    center pixel color: (%.3f, %.3f, %.3f, %.3f)", pixel[0], pixel[1],
                    pixel[2], pixel[3]);
    }
    if (readDepth) {
        float depth = -1.0f;
        ZoneScopedN("debugFramebufferRow: glReadPixels depth (GPU sync)");
        glReadPixels(width / 2, height / 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
        ImGui::Text("    center pixel depth: %.5f", depth);
    }
    if (previewTexture != 0 && width > 0 && height > 0) {
        // Render targets are RGBA16F HDR and origin-bottom-left; flip the V coords so the
        // thumbnail reads right-side-up, and don't worry about values >1 clipping to white --
        // that's expected for HDR bloom sources, not a bug.
        constexpr float kMaxPreviewWidth = 220.0f;
        float previewWidth = std::min(kMaxPreviewWidth, (float)width);
        float previewHeight = previewWidth * ((float)height / (float)width);
        ImGui::Image((ImTextureID)(intptr_t)previewTexture, ImVec2(previewWidth, previewHeight),
                     ImVec2(0, 1), ImVec2(1, 0));
    }
    ImGui::Spacing();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, prevReadFBO);
    glReadBuffer(prevReadBuffer);
}

}  // namespace

void DebugPanel::renderDebugPanel() {
    ZoneScoped;
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    float margin = 40.0f;  // pixels

    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x - margin * 2, viewport->Size.y - margin * 2),
                             ImGuiCond_Always);

    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + margin, viewport->Pos.y + margin),
                            ImGuiCond_Always);

    ImGui::Begin("Debug Panel", nullptr, flags);

    // Pause/Step: only meaningful once the world is actually running (clocks started), otherwise
    // Game::setPaused() would stop/start FixedRateClocks that Game::updateMainThread() hasn't
    // handed off to yet, racing its own `if (!clocksStarted)` startup.
    if (Game::state == GameState::RUNNING) {
        bool paused = Game::paused;
        if (ImGui::Checkbox("Pause world", &paused)) {
            Game::setPaused(paused);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!Game::paused);
        if (ImGui::Button("Step frame")) {
            Game::stepRequested = true;
        }
        ImGui::EndDisabled();
    }
    ImGui::Separator();

    if (ImGui::BeginTabBar("DebugTabs")) {
        if (ImGui::BeginTabItem("Rendering")) {
            ImGui::Checkbox("Axis Gizmo", &DebugState::showAxisGizmo);

            static float scalePercent = 100.0f * DisplayState::renderScale;
            ImGui::SliderFloat("Render Scale", &scalePercent, 30.0f, 100.0f, "%.0f%%");
            // On release, since every change reallocates the screen-sized textures.
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                DisplayState::renderScale = std::clamp(scalePercent, 30.0f, 100.0f) / 100.0f;
                Display.getRenderer().updateFramebufferWindowSize();
                OcclusionMapGenerator::updateFramebufferSize();
            }
            ImGui::Text("3D scene drawn at %d x %d", DisplayState::sceneWidth(),
                        DisplayState::sceneHeight());
            ImGui::SliderInt("SSAO Samples", &DebugState::ssaoSamples, 1, 16, "%d",
                             ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("SSAO Distance", &DebugState::ssaoMaxDistance, 10.0f, 300.0f,
                               "%.0f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Occlusion Culling", &DebugState::occlusionCulling);
            ImGui::SameLine();
            ImGui::Text("%d instances hidden", DebugState::hiddenInstances);
            ImGui::Text("SSAO drew %d of %d in view", DebugState::ssaoDrawn,
                        DebugState::ssaoCandidates);

            ImGui::PushID("All");
            if (ImGui::CollapsingHeader("All")) {
                if (ImGui::Checkbox("Wireframe", &DebugState::allState.wireframe)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.wireframe = DebugState::allState.wireframe;
                    }
                }
                if (ImGui::Checkbox("Depth Test", &DebugState::allState.depthTest)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.depthTest = DebugState::allState.depthTest;
                    }
                }
                if (ImGui::Checkbox("Depth Mask", &DebugState::allState.depthMask)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.depthMask = DebugState::allState.depthMask;
                    }
                }
                if (ImGui::Checkbox("Cull Face", &DebugState::allState.cullFace)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.cullFace = DebugState::allState.cullFace;
                    }
                }
                if (ImGui::Checkbox("Blend", &DebugState::allState.blend)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.blend = DebugState::allState.blend;
                    }
                }
                if (ImGui::Checkbox("Depth Clamp", &DebugState::allState.depthClamp)) {
                    for (auto& [layer, state] : DebugState::layerStates) {
                        state.depthClamp = DebugState::allState.depthClamp;
                    }
                }
            }
            ImGui::PopID();

            for (RenderLayer layer : allRenderLayers) {
                DebugState::LayerDebugState& state = DebugState::layerStates[layer];

                ImGui::PushID(static_cast<int>(layer));
                if (ImGui::CollapsingHeader(renderLayerToString(layer))) {
                    ImGui::Checkbox("Wireframe", &state.wireframe);
                    ImGui::Checkbox("Depth Test", &state.depthTest);
                    ImGui::Checkbox("Depth Mask", &state.depthMask);
                    ImGui::Checkbox("Cull Face", &state.cullFace);
                    ImGui::Checkbox("Blend", &state.blend);
                    ImGui::Checkbox("Depth Clamp", &state.depthClamp);
                }
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Sky")) {
            SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));

            if (ImGui::Checkbox("Move Sun", &DebugState::sunMoving) && DebugState::sunMoving) {
                // Hand the sun back to the simulation; stopping it caches a new baseline below.
                DebugState::sunManualOverride = false;
                sunStateCached = false;
            }

            if (!DebugState::sunMoving && !sunStateCached) {
                cachedSunState = sun;
                sunStateCached = true;
                // Freeze SunHelper::updateSunState() from here on, so it stops recomputing sun
                // every frame and both these edits and cachedSunState's baseline actually hold.
                DebugState::sunManualOverride = true;
            }

            float hours = SunHelper::timeOfDay * 24.0f;
            if (ImGui::SliderFloat("Time of day (h)", &hours, 0.0f, 24.0f, "%.1f")) {
                SunHelper::timeOfDay = std::min(hours / 24.0f, 0.9999f);
                if (!DebugState::sunMoving) {
                    // The frozen sun isn't recomputed each frame, so move it now, and make Revert
                    // return to this time instead of the one before the drag.
                    SunHelper::updateSunState(sun);
                    cachedSunState = sun;
                }
            }

            // While the sun moves these are recalculated every frame, so only show them.
            ImGui::BeginDisabled(DebugState::sunMoving);
            ImGui::DragFloat3("Position", &sun.position.x);
            ImGui::DragFloat3("Direction", &sun.direction.x);

            ImGui::Text("Sun Color");
            ImGui::SliderFloat("Sun R", &sun.sunColor.r, 0.0f, 1.0f);
            ImGui::SliderFloat("Sun G", &sun.sunColor.g, 0.0f, 1.0f);
            ImGui::SliderFloat("Sun B", &sun.sunColor.b, 0.0f, 1.0f);

            ImGui::Text("Top Color");
            ImGui::SliderFloat("Top R", &sun.topColor.r, 0.0f, 1.0f);
            ImGui::SliderFloat("Top G", &sun.topColor.g, 0.0f, 1.0f);
            ImGui::SliderFloat("Top B", &sun.topColor.b, 0.0f, 1.0f);

            ImGui::Text("Horizon Color");
            ImGui::SliderFloat("Horizon R", &sun.horizonColor.r, 0.0f, 1.0f);
            ImGui::SliderFloat("Horizon G", &sun.horizonColor.g, 0.0f, 1.0f);
            ImGui::SliderFloat("Horizon B", &sun.horizonColor.b, 0.0f, 1.0f);

            ImGui::Text("Bottom Color");
            ImGui::SliderFloat("Bottom R", &sun.bottomColor.r, 0.0f, 1.0f);
            ImGui::SliderFloat("Bottom G", &sun.bottomColor.g, 0.0f, 1.0f);
            ImGui::SliderFloat("Bottom B", &sun.bottomColor.b, 0.0f, 1.0f);

            ImGui::Text("Sky Color Average");
            ImGui::SliderFloat("Avg R", &sun.skyColorAverage.r, 0.0f, 1.0f);
            ImGui::SliderFloat("Avg G", &sun.skyColorAverage.g, 0.0f, 1.0f);
            ImGui::SliderFloat("Avg B", &sun.skyColorAverage.b, 0.0f, 1.0f);

            ImGui::SliderFloat("Intensity", &sun.intensity, 0.0f, 50.0f);
            ImGui::SliderFloat("Ambient Strength", &sun.ambientStrength, 0.0f, 1.0f);
            ImGui::SliderFloat("Time", &sun.time, 0.0f, 1.0f);
            ImGui::SliderFloat("Elevation", &sun.elevation, -1.0f, 1.0f);

            if (ImGui::Button("Revert")) {
                sun = cachedSunState;
            }
            ImGui::SameLine();
            if (ImGui::Button("Remove Sky")) {
                sun.topColor = glm::vec3(0.0f);
                sun.horizonColor = glm::vec3(0.0f);
                sun.bottomColor = glm::vec3(0.0f);
                sun.skyColorAverage = glm::vec3(0.0f);
            }
            ImGui::EndDisabled();

            ImGui::SeparatorText("Distance Fog");
            ImGui::Checkbox("Fog Enabled", &DebugState::fogEnabled);
            ImGui::SliderFloat("Visibility (m)", &DebugState::fogVisibility, 500.0f, 50000.0f,
                               "%.0f", ImGuiSliderFlags_Logarithmic);

            ImGui::SeparatorText("Ground Mist");
            ImGui::Checkbox("Mist Enabled", &DebugState::mistEnabled);
            ImGui::SliderFloat("Mist Visibility (m)", &DebugState::mistVisibility, 50.0f, 10000.0f,
                               "%.0f", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Mist Height (m)", &DebugState::mistHeight, 5.0f, 500.0f, "%.0f",
                               ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Light In Mist", &DebugState::mistScattering, 0.0f, 1.0f);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Weather")) {
            if (ImGui::RadioButton("Sunny", Weather::type == Weather::Type::Sunny)) {
                Weather::setType(Weather::Type::Sunny);
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Rain", Weather::type == Weather::Type::Rain)) {
                Weather::setType(Weather::Type::Rain);
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Snow", Weather::type == Weather::Type::Snow)) {
                Weather::setType(Weather::Type::Snow);
            }
            ImGui::Checkbox("Changes On Its Own", &Weather::changesOnItsOwn);
            if (Weather::changesOnItsOwn) {
                ImGui::SameLine();
                ImGui::Text("(in %.0f s)", Weather::timeUntilChange);
            }

            // Draggable to jump ahead; the simulation carries on from wherever they are left.
            ImGui::SeparatorText("Now");
            ImGui::SliderFloat("Overcast", &Weather::overcast, 0.0f, 1.0f);
            ImGui::SliderFloat("Wetness", &Weather::wetness, 0.0f, 1.0f);
            ImGui::SliderFloat("Snow Depth (m)", &Weather::snowDepth, 0.0f, Weather::deepestSnow);

            ImGui::SeparatorText("Settings");
            ImGui::SliderFloat("Rain Strength", &Weather::rainStrength, 0.05f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Snow Strength", &Weather::snowStrength, 0.05f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Snow Visibility (m)", &Weather::snowVisibility, 100.0f, 20000.0f,
                               "%.0f",
                               ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Rain Volume", &Weather::rainVolume, 0.0f, 1.0f);
            ImGui::SliderFloat("Footstep Volume", &CharacterController::footstepVolume, 0.0f,
                               1.0f);
            ImGui::SliderFloat("Snow Volume", &Weather::snowVolume, 0.0f, 1.0f);
            ImGui::SliderFloat("Snowfall (m/min)", &Weather::snowfallRate, 0.01f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Snow Melt (m/min)", &Weather::meltRate, 0.0f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Snow Drag", &SnowTrail::snowDrag, 0.0f, 0.9f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Wind Speed (m/s)", &Weather::windSpeed, 0.0f, 12.0f);
            ImGui::SliderFloat("Rain Visibility (m)", &Weather::rainVisibility, 200.0f, 20000.0f,
                               "%.0f",
                               ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Cloud Transition (s)", &Weather::transitionTime, 1.0f, 120.0f,
                               "%.0f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Wetting Time (s)", &Weather::wettingTime, 1.0f, 300.0f, "%.0f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Drying Time (s)", &Weather::dryingTime, 1.0f, 600.0f, "%.0f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Terrain")) {
            if (ImGui::BeginTabBar("TerrainSubTabs")) {
                if (ImGui::BeginTabItem("Rendering")) {
                    static_assert((1 << minTriangleExponent) % TerrainConfig::lod2Stride == 0,
                                  "Triangle Count slider must not go below lod2Stride");
                    if (pendingTriangleExponent < 0) {
                        // Round up to the next power of two if the current count isn't one
                        pendingTriangleExponent = minTriangleExponent;
                        while (pendingTriangleExponent < maxTriangleExponent &&
                               (1 << pendingTriangleExponent) < TerrainConfig::triangleCount)
                            pendingTriangleExponent++;
                    }

                    std::string triangleCountLabel = std::to_string(1 << pendingTriangleExponent);
                    ImGui::SliderInt("Triangle Count", &pendingTriangleExponent,
                                     minTriangleExponent, maxTriangleExponent,
                                     triangleCountLabel.c_str(), ImGuiSliderFlags_NoInput);

                    // The clipmaps hold every loaded chunk in one texture, which caps the distance
                    // at high triangle counts (see ChunkModel::initialize).
                    static const int maxTextureSize = [] {
                        GLint size;
                        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &size);
                        return size;
                    }();
                    int texelsPerChunk = (1 << pendingTriangleExponent) + 3;
                    int maxRadius = std::min(48, maxTextureSize / (2 * texelsPerChunk) - 2);
                    pendingRenderRadius = std::min(pendingRenderRadius, maxRadius);
                    float kilometers = pendingRenderRadius * TerrainConfig::gridSize / 1000.0f;
                    std::string distanceLabel = std::format("{:.1f} km", kilometers);
                    ImGui::SliderInt("Render Distance", &pendingRenderRadius, 4, maxRadius,
                                     distanceLabel.c_str(), ImGuiSliderFlags_NoInput);

                    if (ImGui::Button("Apply")) {
                        Chunks.regenerateTerrain(1 << pendingTriangleExponent,
                                                 pendingRenderRadius);
                    }
                    if (!Chunks.genPipeline.processingChunks.empty()) {
                        ImGui::SameLine();
                        ImGui::Text("%zu chunks left to load",
                                    Chunks.genPipeline.processingChunks.size());
                    }

                    ImGui::Checkbox("Water", &DebugState::showWater);
                    ImGui::SliderFloat("Wave Height", &DebugState::waveHeight, 0.0f, 6.0f, "%.1f m");
                    ImGui::SliderFloat("Wave Chop", &DebugState::waveChop, 0.0f, 1.5f, "%.2f");
                    ImGui::SliderFloat("Water Clarity", &DebugState::waterClarity, 1.0f, 60.0f, "%.0f m");
                    ImGui::SliderFloat("Foam", &DebugState::foamAmount, 0.0f, 2.0f, "%.2f");
                    ImGui::Checkbox("Water Reflections", &DebugState::waterReflections);
                    ImGui::SliderFloat("Sea Level", &DebugState::seaLevel, -500.0f, 500.0f, "%.0f m",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("LOD 1 Distance", &TerrainConfig::lod1Distance, 0.0f,
                                       TerrainConfig::lod2Distance);
                    ImGui::SliderFloat("LOD 2 Distance", &TerrainConfig::lod2Distance,
                                       TerrainConfig::lod1Distance, 8192.0f);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Noise")) {
                    // These all feed HeightMapGenerator::getHeightAt() directly (see
                    // DebugState.hpp) rather than being blended per-biome, so edits apply uniformly
                    // across the whole world instead of only shaping newly-streamed terrain near a
                    // particular biome.
                    auto describe = [](const char* text) {
                        ImGui::PushStyleColor(ImGuiCol_Text,
                                              ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                        ImGui::TextWrapped("%s", text);
                        ImGui::PopStyleColor();
                    };
                    ImGui::SeparatorText("Base Noise");
                    ImGui::InputFloat("Lowland Frequency", &DebugState::lowlandFrequency, 0.0f,
                                      0.0f, "%.7f");
                    describe("Spacing of lowland hills. Cycles per metre: 0.0002 = 5 km.");
                    ImGui::InputFloat("Mountain Frequency", &DebugState::mountainFrequency, 0.0f,
                                      0.0f, "%.9f");
                    describe("Spacing of mountain peaks. Cycles per metre: 0.0000001 = 10,000 km.");
                    ImGui::InputFloat("Warp Frequency", &DebugState::warpFrequency, 0.0f, 0.0f,
                                      "%.5f");
                    describe("How often the broad distortion changes. Cycles per metre.");
                    ImGui::InputFloat("Warp Strength", &DebugState::warpStrength, 0.0f, 0.0f,
                                      "%.2f");
                    describe("How far that distortion shifts hills and mountains, in metres.");

                    ImGui::SeparatorText("Biome Blend");
                    ImGui::InputFloat("Moisture Frequency", &DebugState::moistureFrequency, 0.0f,
                                      0.0f, "%.7f");
                    describe("How often wet and dry regions alternate. Higher = smaller biomes.");
                    ImGui::InputFloat("Temperature Frequency", &DebugState::temperatureFrequency,
                                      0.0f, 0.0f, "%.7f");
                    describe("How often hot and cold regions alternate. Higher = smaller biomes.");
                    ImGui::InputFloat("Biome Sigma", &DebugState::biomeSigma, 0.0f, 0.0f, "%.3f");
                    describe("Width of the blend between biomes. Higher = softer borders.");
                    ImGui::SliderFloat("Foothill Start", &DebugState::foothillStart, -0.5f, 1.0f,
                                       "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    describe("Where land starts rising. Lower = foothills reach further out.");
                    ImGui::SliderFloat("Full Mountains", &DebugState::fullMountains, 0.0f, 1.4f,
                                       "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    describe("Where mountains reach full height. Higher = longer climb.");
                    ImGui::SliderFloat("Ground Rise", &DebugState::groundRise, 0.0f, 3000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("How far the ground itself climbs into mountain country.");

                    ImGui::SeparatorText("Mountain Shape");
                    ImGui::InputFloat("Lowland/Mountain Split", &DebugState::biomeAmplitudeSplit,
                                      0.0f, 0.0f, "%.1f");
                    describe("Most biome amplitude (m) that can push ground below zero.");
                    ImGui::InputFloat("Mountain Sharpness", &DebugState::mountainSharpness, 0.0f,
                                      0.0f, "%.2f");
                    describe("Exponent on mountain noise. Higher = flatter valleys, lone peaks.");
                    ImGui::InputFloat("Mountain Mask Threshold Low",
                                      &DebugState::mountainMaskThresholdLow, 0.0f, 0.0f, "%.1f");
                    describe("Biome amplitude (m) where ridge detail starts to appear.");
                    ImGui::InputFloat("Mountain Mask Threshold High",
                                      &DebugState::mountainMaskThresholdHigh, 0.0f, 0.0f, "%.1f");
                    describe("Biome amplitude (m) where ridge detail reaches full strength.");
                    ImGui::InputFloat("Mountain Amplitude Scale", &DebugState::debugAmplitudeScale,
                                      0.0f, 0.0f, "%.2f");
                    describe("Multiplies all terrain height except ridge detail.");

                    ImGui::SeparatorText("Mountain Detail");
                    ImGui::InputFloat("Mountain Micro Cell Size",
                                      &DebugState::mountainMicroCellSize, 0.0f, 0.0f, "%.1f");
                    describe("Spacing of the rounded Worley domes, in metres.");
                    ImGui::InputFloat("Mountain Micro Smoothing",
                                      &DebugState::mountainMicroSmoothing, 0.0f, 0.0f, "%.3f");
                    describe("Creases between domes: 0 = sharp, 1 = smooth.");
                    ImGui::InputFloat("Mountain Micro Sharpness",
                                      &DebugState::mountainMicroSharpness, 0.0f, 0.0f, "%.2f");
                    describe("Dome profile: above 1 = narrow peaks, below 1 = broad tops.");
                    ImGui::InputFloat("Mountain Detail Strength",
                                      &DebugState::mountainDetailStrength, 0.0f, 0.0f, "%.2f");
                    describe("Dome height, as a fraction of biome amplitude x scale.");
                    ImGui::InputFloat("Mountain Micro Ridge Cell Size",
                                      &DebugState::mountainMicroRidgeCellSize, 0.0f, 0.0f, "%.1f");
                    describe("Spacing of the Worley ridge network, in metres.");
                    ImGui::InputFloat("Mountain Micro Ridge Sharpness",
                                      &DebugState::mountainMicroRidgeSharpness, 0.0f, 0.0f, "%.2f");
                    describe("Ridge profile: higher = thinner crests.");
                    ImGui::InputFloat("Mountain Micro Ridge Strength",
                                      &DebugState::mountainMicroRidgeStrength, 0.0f, 0.0f, "%.2f");
                    describe("Ridge height, as a fraction of biome amplitude x scale.");

                    ImGui::SeparatorText("Lakes");
                    ImGui::SliderFloat("Lake Spacing", &DebugState::lakeSpacing, 3000.0f, 20000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Size of the cells that each may hold one lake.");
                    ImGui::SliderFloat("Lake Chance", &DebugState::lakeChance, 0.0f, 1.0f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    describe("Share of cells that get a lake. Mountain cells get fewer.");
                    ImGui::SliderFloat("Lake Size", &DebugState::lakeSize, 500.0f, 10000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Typical width. Capped so a lake and its shore fit in one cell.");
                    ImGui::SliderFloat("Lake Depth", &DebugState::lakeDepth, 5.0f, 80.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Depth of the bed below sea level.");
                    ImGui::SliderFloat("Shore Width", &DebugState::lakeShoreWidth, 200.0f, 3000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("How far out the land starts sloping down to the water.");
                    ImGui::InputInt("Lake Seed", &DebugState::lakeSeed);
                    describe("Reshuffles where lakes are and what shape they take.");

                    ImGui::SeparatorText("Summit Ridges");
                    ImGui::SliderFloat("Ridge Spacing", &DebugState::summitRidgeSpacing, 800.0f, 6000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Distance between the main crests.");
                    ImGui::SliderFloat("Ridge Height", &DebugState::summitRidgeHeight, 0.0f, 3000.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("From gully floor to crest.");
                    ImGui::SliderFloat("Ridge Warp", &DebugState::summitRidgeWarp, 0.0f, 0.5f,
                                       "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    describe("How much the crests wind.");
                    ImGui::SliderFloat("Summit Start", &DebugState::summitStart, 0.0f, 0.5f,
                                       "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    describe("Where ridges begin. Higher = only the very tops.");

                    ImGui::SeparatorText("Ridge Detail");
                    ImGui::SliderFloat("Detail Size", &DebugState::detailWavelength, 100.0f,
                                       1000.0f, "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Width of the largest ridges and gullies.");
                    ImGui::SliderFloat("Detail Height", &DebugState::detailHeight, 0.0f, 200.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("Height of the largest ridges.");
                    ImGui::SliderFloat("Detail Roughness", &DebugState::detailRoughness, 0.2f,
                                       0.8f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    describe("Strength of each finer layer. Higher = craggier.");
                    ImGui::SliderFloat("Detail Warp", &DebugState::detailWarp, 0.0f, 150.0f,
                                       "%.0f m", ImGuiSliderFlags_AlwaysClamp);
                    describe("How much ridges and Worley edges meander.");

                    ImGui::Spacing();
                    if (ImGui::Button("Apply")) {
                        Chunks.regenerateTerrain();
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Foliage")) {
            float& fullDistance = TerrainConfig::treeCloseUpDistance;
            float& billboardDistance = TerrainConfig::treeImposterDistanceLOD;
            bool changed = false;
            ImGui::SliderFloat("Grass Density", &GrassRenderer::bladesPerSquareMeter, 0.0f, 600.0f,
                               "%.0f blades/m2");
            ImGui::SliderFloat("Grass Distance", &GrassRenderer::maxDistance, 10.0f, 500.0f,
                               "%.0f m");
            ImGui::Checkbox("Leaf Depth Pass", &DebugState::leafDepthPass);
            ImGui::SliderFloat("Leaf Thinning Start", &TerrainConfig::leafThinningStart, 2.0f,
                               150.0f, "%.0f m");
            ImGui::SliderFloat("Leaf Thinning Falloff", &TerrainConfig::leafThinningFalloff, 0.0f,
                               3.0f, "%.2f");
            if (ImGui::SliderFloat("Full Branches Distance", &fullDistance, 0.0f, 300.0f,
                                   "%.0f m")) {
                billboardDistance = std::max(billboardDistance, fullDistance);
                changed = true;
            }
            if (ImGui::SliderFloat("Billboard Distance", &billboardDistance, 0.0f, 600.0f,
                                   "%.0f m")) {
                fullDistance = std::min(fullDistance, billboardDistance);
                changed = true;
            }
            if (changed) {
                // Each tree model holds its own copy of these distances.
                for (auto [entity, closeUp, lod] :
                     Registry.view<CloseUpTree, InstanceLOD>().each()) {
                    lod.switchDistance = fullDistance;
                    InstanceLOD& lightTree = Registry.get<InstanceLOD>(closeUp.tree);
                    lightTree.nearDistance = fullDistance;
                    lightTree.switchDistance = billboardDistance;
                }
                for (auto [entity, imposter, lod] :
                     Registry.view<TerrainTreeImposter, InstanceLOD>().each()) {
                    lod.switchDistance = billboardDistance;
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Camera")) {
            ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
            CameraState& camState = Registry.get<CameraState>(CameraController::activeCamera);
            ImGui::Text("Camera Mode: %s",
                        cameraModeToString(camState.cameraMode));
            bool freeLook = camState.cameraMode == CameraMode::FREE;
            if (ImGui::Checkbox("Free Look", &freeLook)) CameraController::setFreeLook(freeLook);
            ImGui::Text("Camera Position: (%.2f, %.2f, %.2f)", view.position.x, view.position.y,
                        view.position.z);
            ImGui::DragFloat("Free Camera Speed", &view.speed, 1.0f, 0.0f, 2000.0f);

            if (CharacterController::activeCharacter != entt::null) {
                KinematicBody& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
                ImGui::Text("Character Position: (%.2f, %.2f, %.2f)", body.position.x,
                           body.position.y, body.position.z);
                // Also scales AnimationState::playbackSpeed for the Walk clip -- see
                // CharacterController::update.
                ImGui::InputFloat("Character Speed", &body.speed, 0.0f, 0.0f, "%.0f");
                body.speed = std::max(body.speed, 0.0f);  // negative breaks clip wrapping
            }

            ImGui::Spacing();
            ImGui::Separator();

            bool changed = false;
            changed |= ImGui::DragFloat("FOV (degrees)", &DisplayState::perspectiveFOV, 0.5f, 1.0f,
                                        179.0f);
            changed |= ImGui::DragFloat("Near Plane", &DisplayState::nearPlane, 0.01f, 0.001f,
                                        DisplayState::farPlane - 0.01f);
            changed |= ImGui::DragFloat("Far Plane", &DisplayState::farPlane, 1.0f,
                                        DisplayState::nearPlane + 0.01f, 100000.0f);
            changed |= ImGui::DragFloat("Aspect", &DisplayState::aspect, 0.01f, 0.1f, 4.0f);

            if (changed) {
                Display.updateProjectionMatrices((int)DisplayState::screenWidth,
                                                 (int)DisplayState::screenHeight);
            }
            if (ImGui::Button("Reset aspect to window")) {
                DisplayState::aspect = DisplayState::screenWidth / DisplayState::screenHeight;
                Display.updateProjectionMatrices((int)DisplayState::screenWidth,
                                                 (int)DisplayState::screenHeight);
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Player")) {
            auto& vitals = Registry.get<Vitals>(CharacterController::activeCharacter);
            ImGui::Checkbox("Hunger Enabled", &Vitals::hungerEnabled);
            ImGui::SliderFloat("Health", &vitals.health, 0.0f, Vitals::maxHealth, "%.0f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Hunger", &vitals.hunger, 0.0f, Vitals::maxHunger, "%.0f%%",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Hunger Fill Time (s)", &Vitals::hungerFillTime, 10.0f, 3600.0f,
                               "%.0f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Starvation Damage (per min)", &Vitals::starvationDamage, 0.0f,
                               60.0f);
            ImGui::SeparatorText("Cold");
            ImGui::Checkbox("Cold Enabled", &Vitals::coldEnabled);
            ImGui::SliderFloat("Core Temperature (C)", &vitals.coreTemperature,
                               Vitals::lowestTemperature, Vitals::healthyTemperature, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Soaked", &vitals.soaked, 0.0f, 1.0f);
            ImGui::SliderFloat("Mean Air Temperature (C)", &Vitals::meanAirTemperature, -30.0f,
                               20.0f);
            ImGui::SliderFloat("Daily Swing (C)", &Vitals::dailySwing, 0.0f, 20.0f);
            ImGui::SliderFloat("Snowfall Chill (C)", &Vitals::snowfallChill, 0.0f, 30.0f);
            ImGui::SliderFloat("Lodge Temperature (C)", &Vitals::lodgeTemperature, -10.0f, 40.0f);
            ImGui::SliderFloat("Base Insulation (clo)", &Vitals::baseInsulation, 0.0f, 4.0f);
            ImGui::SliderFloat("Shiver Power (W)", &Vitals::shiverPower, 0.0f, 400.0f);
            ImGui::SliderFloat("Max Movement Heat (W)", &Vitals::maxMovementHeat, 0.0f, 2000.0f);
            ImGui::SliderFloat("Torch Power (W)", &Vitals::torchPower, 0.0f, 300.0f);
            ImGui::SliderFloat("Thermal Time Scale", &Vitals::thermalTimeScale, 1.0f, 60.0f);
            ImGui::SliderFloat("Freezing Damage (per s)", &Vitals::freezingDamage, 0.0f, 20.0f);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Campfire")) {
            ImGui::ColorEdit3("Light Color", &Campfire::lightColor.x);
            ImGui::SliderFloat("Light Intensity", &Campfire::lightIntensity, 0.0f, 100.0f);
            ImGui::SliderFloat("Light Range (m)", &Campfire::lightRange, 1.0f, 100.0f);
            ImGui::SliderFloat("Flicker", &Campfire::flicker, 0.0f, 1.0f);
            ImGui::SliderFloat("Drying Radius (m)", &Campfire::dryingRadius, 2.0f, 20.0f);
            ImGui::SliderFloat("Radiant Power (W)", &Campfire::radiantPower, 0.0f, 200000.0f,
                               "%.0f");
            ImGui::SliderFloat("Widest Melt (m)", &Campfire::widestMelt, 0.8f, 3.0f);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Weapon")) {
            ImGui::DragFloat3("Offset (m)", &Weapon::offset.x, 0.005f, -2.0f, 2.0f, "%.3f");
            ImGui::SliderFloat("Length (m)", &Weapon::length, 0.1f, 2.0f);
            ImGui::SliderFloat("Fire Interval (s)", &Weapon::fireInterval, 0.02f, 1.0f);
            ImGui::SliderFloat("Damage", &Weapon::damage, 1.0f, 200.0f, "%.0f");
            ImGui::SliderFloat("Range (m)", &Weapon::range, 10.0f, 2000.0f);
            ImGui::SliderFloat("Recoil Distance (m)", &Weapon::recoilDistance, 0.0f, 0.2f);
            ImGui::SliderFloat("Recoil Pitch (degrees)", &Weapon::recoilPitchDegrees, 0.0f, 30.0f);
            ImGui::SliderFloat("Recoil Speed", &Weapon::recoilSpeed, 5.0f, 60.0f);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Vehicle")) {
            Vehicles.renderDebugTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Stats")) {
            ImGui::Text("Frames per second: %.2f", DebugState::currentFPS);
            ImGui::SameLine();
            ImGui::Checkbox("Overlay", &DebugState::showFpsOverlay);

            Renderer& br = Display.getRenderer();
            ImGui::Text("Renderer window size: %d x %d", br.windowWidth, br.windowHeight);
            ImGui::Text("DisplayState aspect: %.4f (screen %.0f x %.0f)", DisplayState::aspect,
                        DisplayState::screenWidth, DisplayState::screenHeight);
            int fbWidth, fbHeight, winWidth, winHeight;
            GLFWwindow* glfwWindow = glfwGetCurrentContext();
            glfwGetFramebufferSize(glfwWindow, &fbWidth, &fbHeight);
            glfwGetWindowSize(glfwWindow, &winWidth, &winHeight);
            ImGui::Text("glfw framebuffer size: %d x %d", fbWidth, fbHeight);
            ImGui::Text("glfw window size: %d x %d", winWidth, winHeight);
            GLint viewport[4];
            glGetIntegerv(GL_VIEWPORT, viewport);
            ImGui::Text("GL_VIEWPORT: x=%d y=%d w=%d h=%d", viewport[0], viewport[1], viewport[2],
                        viewport[3]);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Framebuffers")) {
            ZoneScopedN("DebugPanel: Framebuffers tab (glReadPixels x6)");
            ImGui::Spacing();

            Renderer& br = Display.getRenderer();

            debugFramebufferRow(
                "1. Scene pass color output  (sceneFBO, color attachment 0 / sceneTex)",
                br.sceneFBO, GL_COLOR_ATTACHMENT0, DisplayState::sceneWidth(),
                DisplayState::sceneHeight(),
                /*readDepth=*/true, /*previewTexture=*/br.sceneTex);

            debugFramebufferRow("2. Bloom blur buffer A  (pingpongFBO[0] / pingpongTex[0])",
                                br.pingpongFBO[0], GL_COLOR_ATTACHMENT0, br.bloomWidth(),
                                br.bloomHeight(),
                                /*readDepth=*/false, /*previewTexture=*/br.pingpongTex[0]);

            debugFramebufferRow("3. Bloom blur buffer B  (pingpongFBO[1] / pingpongTex[1])",
                                br.pingpongFBO[1], GL_COLOR_ATTACHMENT0, br.bloomWidth(),
                                br.bloomHeight(),
                                /*readDepth=*/false, /*previewTexture=*/br.pingpongTex[1]);

            debugFramebufferRow("4. Final composited frame  (default framebuffer, after combine())",
                                0, GL_BACK, br.windowWidth, br.windowHeight, /*readDepth=*/false);

            ImGui::Spacing();
            ImGui::Separator();

            debugFramebufferRow(
                "Shadow depth map  (shadowMapFBO / shadowTextureArray, last cascade layer bound)",
                ShadowState::shadowMapFBO, GL_NONE, ShadowState::shadowMapSize,
                ShadowState::shadowMapSize, /*readDepth=*/true);

            debugFramebufferRow(
                "Spot shadow depth map  (spotShadowFBO, last light's layer bound)",
                ShadowState::spotShadowFBO, GL_NONE, ShadowState::spotShadowMapSize,
                ShadowState::spotShadowMapSize, /*readDepth=*/true);

            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("GL State")) {
            const GLStateFlags& tracked = GLState::current;

            GLboolean actualDepthTest = glIsEnabled(GL_DEPTH_TEST);
            GLint actualDepthFunc = 0;
            glGetIntegerv(GL_DEPTH_FUNC, &actualDepthFunc);
            GLboolean actualDepthMask = GL_FALSE;
            glGetBooleanv(GL_DEPTH_WRITEMASK, &actualDepthMask);
            GLboolean actualCullFace = glIsEnabled(GL_CULL_FACE);
            GLboolean actualDepthClamp = glIsEnabled(GL_DEPTH_CLAMP);
            GLboolean actualBlend = glIsEnabled(GL_BLEND);
            GLint actualBlendSrc = 0, actualBlendDst = 0;
            glGetIntegerv(GL_BLEND_SRC_RGB, &actualBlendSrc);
            glGetIntegerv(GL_BLEND_DST_RGB, &actualBlendDst);
            GLint actualPolygonMode[2] = {0, 0};
            glGetIntegerv(GL_POLYGON_MODE, actualPolygonMode);
            bool actualWireframe = actualPolygonMode[0] == GL_LINE;

            if (ImGui::BeginTable("GLStateTable", 4,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Flag");
                ImGui::TableSetupColumn("Tracked (GLState::current)");
                ImGui::TableSetupColumn("Actual (hardware)");
                ImGui::TableSetupColumn("");
                ImGui::TableHeadersRow();

                debugGLStateBoolRow("GL_DEPTH_TEST", tracked.depthTest, actualDepthTest);
                debugGLStateEnumRow("GL_DEPTH_FUNC", tracked.depthFunc, (GLenum)actualDepthFunc);
                debugGLStateBoolRow("GL_DEPTH_WRITEMASK", tracked.depthMask, actualDepthMask);
                debugGLStateBoolRow("GL_CULL_FACE", tracked.cullFace, actualCullFace);
                debugGLStateBoolRow("GL_DEPTH_CLAMP", tracked.depthClamp, actualDepthClamp);
                debugGLStateBoolRow("GL_BLEND", tracked.blend, actualBlend);
                debugGLStateEnumRow("GL_BLEND_SRC_RGB", tracked.blendSrcFactor,
                                    (GLenum)actualBlendSrc);
                debugGLStateEnumRow("GL_BLEND_DST_RGB", tracked.blendDstFactor,
                                    (GLenum)actualBlendDst);
                debugGLStateBoolRow("Wireframe (GL_POLYGON_MODE == GL_LINE)", tracked.wireframe,
                                    actualWireframe);

                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Render Stats")) {
            if (ImGui::BeginTable("RenderStatsTable", 3,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Layer");
                ImGui::TableSetupColumn("Submitted");
                ImGui::TableSetupColumn("Rendered");
                ImGui::TableHeadersRow();

                for (RenderLayer layer : allRenderLayers) {
                    const DebugState::LayerRenderStats& stats = DebugState::layerRenderStats[layer];
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(renderLayerToString(layer));
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%d", stats.submitted);
                    ImGui::TableSetColumnIndex(2);
                    bool allCulled = stats.submitted > 0 && stats.rendered == 0;
                    ImGui::TextColored(
                        allCulled ? ImVec4(1.0f, 0.7f, 0.3f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f),
                        "%d", stats.rendered);
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Shadow")) {
            if (pendingCascadeCount < 0) pendingCascadeCount = ShadowState::shadowCascadeCount;

            ImGui::SliderInt("Cascade Count", &pendingCascadeCount, 1, 8);
            if (ImGui::Button("Apply")) {
                Display.getRenderer().setCascadeCount(pendingCascadeCount);
                pendingCascadeCount = ShadowState::shadowCascadeCount;
            }
            ImGui::Checkbox("Cache Near Shadows", &ShadowState::cacheNearShadows);
            ImGui::SliderFloat("Tree Shadow LOD Distance", &TerrainConfig::treeShadowLODDistance,
                               0.0f, 256.0f);
            ImGui::SliderFloat("Split Lambda", &ShadowState::cascadeSplitLambda, 0.0f, 1.0f);
            ImGui::SliderFloat("Bias (texels)", &ShadowState::cascadeBiasTexels, 0.0f, 4.0f);
            ImGui::SliderFloat("Normal Offset (texels)", &ShadowState::normalOffsetTexels, 0.0f,
                               4.0f);
            ImGui::SliderFloat("Cascade Blend", &ShadowState::cascadeBlendFraction, 0.0f, 0.5f);
            ImGui::SliderFloat("Sun Step (degrees)", &ShadowState::sunDirectionStepDegrees, 0.0f,
                               2.0f);

            ImGui::SeparatorText("Volumetric Light");
            ImGui::Checkbox("Enabled", &DebugState::volumetricsEnabled);
            ImGui::SliderFloat("Density", &DebugState::volumetricDensity, 0.00001f, 0.002f, "%.5f",
                               ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Anisotropy", &DebugState::volumetricAnisotropy, -0.9f, 0.95f);
            ImGui::SliderFloat("Max Distance", &DebugState::volumetricMaxDistance, 10.0f, 2000.0f);
            ImGui::SliderInt("Steps", &DebugState::volumetricSteps, 4, 64);
            ImGui::SliderFloat("Spot Scattering", &DebugState::volumetricSpotScattering, 0.0f,
                               10.0f);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void DebugPanel::renderOverlay() {
    ZoneScoped;
    if (!DebugState::showFpsOverlay) return;

    char buf[32];
    snprintf(buf, sizeof(buf), "%.0f FPS", DebugState::currentFPS);

    ImGui::GetForegroundDrawList()->AddText(ImVec2(10.0f, 10.0f), IM_COL32(255, 0, 0, 255), buf);
}
