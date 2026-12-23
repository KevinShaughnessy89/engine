#include "rendering/RainRenderer.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/rendering/SunState.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/Texture.hpp"
#include "rendering/TextureManager.hpp"
#include "rendering/UniformUpdater.hpp"

namespace {
constexpr int maxDrops = 14000;
constexpr int maxSplashes = 900;
constexpr int maxFlakes = 14000;
constexpr int splashVertices = 18;  // must match SEGMENTS in rainSplash.vert: two per spoke

// std140 layout, mirrored by the Weather block in weather.glsl.
struct GpuWeather {
    float overcast, rain, wetness, time;
    float snowCover, snowDepth;
    glm::vec2 trailCenter;
};

GLuint weatherUBO = 0;
GLuint vertexArray = 0;  // empty: the shaders build everything from the vertex and instance number
}  // namespace

namespace RainRenderer {

void init() {
    ZoneScoped;
    glGenVertexArrays(1, &vertexArray);
    glGenBuffers(1, &weatherUBO);
    glBindBuffer(GL_UNIFORM_BUFFER, weatherUBO);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(GpuWeather), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, weatherBindingPoint, weatherUBO);
    uploadWeather();
}

void uploadWeather() {
    ZoneScoped;
    GpuWeather block{Weather::overcast, Weather::rain, Weather::wetness, Weather::time,
                     Weather::snowCover, Weather::snowDepth, SnowTrail::center};
    UniformUpdater::updateUBO(weatherUBO, &block, sizeof(block));
}

void render() {
    ZoneScoped;
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const bool underwater = DebugState::showWater && view.position.y < DebugState::seaLevel;
    if ((Weather::rain <= 0.0f && Weather::snow <= 0.0f) || underwater) return;
    TracyGpuZone("rain and snow");

    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    ChunkModel& chunkModel = Chunks.getChunkModel();
    ShaderProgram* dropShader = Display.getRainShader();
    ShaderProgram* splashShader = Display.getRainSplashShader();
    ShaderProgram* flakeShader = Display.getSnowShader();

    GLStateFlags flags;
    flags.cullFace = false;
    flags.depthMask = false;  // translucent, and fog needs the depth of what is behind
    GLState::applyState(flags);
    glBindVertexArray(vertexArray);

    for (ShaderProgram* shader : {dropShader, splashShader, flakeShader}) {
        shader->use();
        shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                              CameraConstants::WORLD_UP_AXIS));
        shader->setMat4("projection", DisplayState::perspectiveMatrix);
        shader->setVec3("viewPos", view.position);
        shader->setVec3("sunDirection", glm::normalize(sun.position));
        shader->setVec3("lightColor", sun.directLight());
        UniformUpdater::updateTextureUniform(shader, entt::null);  // the sky map
    }

    dropShader->use();
    dropShader->setVec3("cameraInBox", glm::mod(view.position, Weather::fallBoxSize));
    dropShader->setVec3("fallen", Weather::rainFallen);
    dropShader->setVec3("velocity", Weather::rainVelocity);
    dropShader->setFloat("screenHeight", static_cast<float>(DisplayState::sceneHeight()));
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<int>(maxDrops * Weather::rain));

    splashShader->use();
    splashShader->setFloat("seaLevel", DebugState::showWater ? DebugState::seaLevel : -1.0e9f);
    splashShader->setFloat("worldTexelSize", chunkModel.normalMapBuffer.texelSize);
    splashShader->setFloat("normalMapBufferSize",
                           static_cast<float>(chunkModel.normalMapBuffer.bufferSize));
    chunkModel.heightBufferTexture->bindTexture(splashShader, 0);
    chunkModel.normalMapBufferTexture->bindTexture(splashShader, 1);
    Textures.getTexture("data_terrain_displacement")->bindTexture(splashShader, 2);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, splashVertices,
                          static_cast<int>(maxSplashes * Weather::rain));

    flakeShader->use();
    flakeShader->setVec3("cameraInBox", glm::mod(view.position, Weather::fallBoxSize));
    flakeShader->setVec3("fallen", Weather::snowFallen);
    flakeShader->setFloat("screenHeight", static_cast<float>(DisplayState::sceneHeight()));
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<int>(maxFlakes * Weather::snow));

    glBindVertexArray(0);
    GLState::setDepthMask(true);
    GLState::setCullFace(true);
}

}  // namespace RainRenderer
