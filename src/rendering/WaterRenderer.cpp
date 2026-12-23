#include "WaterRenderer.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/rendering/SunState.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/TerrainConfig.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/Texture.hpp"

namespace {
GLuint copyFramebuffer = 0, colorCopy = 0, depthCopy = 0;
int copyWidth = 0, copyHeight = 0;

GLuint makeTarget(GLenum internalFormat, GLenum format, GLenum type, GLenum filter) {
    ZoneScoped;
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, copyWidth, copyHeight, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

// The water can't sample the buffer it draws into, so it reads this snapshot of the scene.
void copyScene(const Renderer& renderer) {
    TracyGpuZone("water: scene copy");
    ZoneScoped;
    glActiveTexture(GL_TEXTURE0);
    if (DisplayState::sceneWidth() != copyWidth || DisplayState::sceneHeight() != copyHeight) {
        copyWidth = DisplayState::sceneWidth();
        copyHeight = DisplayState::sceneHeight();
        glDeleteTextures(1, &colorCopy);
        glDeleteTextures(1, &depthCopy);
        if (copyFramebuffer == 0) glGenFramebuffers(1, &copyFramebuffer);
        colorCopy = makeTarget(GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_LINEAR);
        depthCopy =
            makeTarget(GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, copyFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorCopy, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                               depthCopy, 0);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer.sceneFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copyFramebuffer);
    glBlitFramebuffer(0, 0, copyWidth, copyHeight, 0, 0, copyWidth, copyHeight,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, renderer.sceneFBO);
}
}  // namespace

namespace WaterRenderer {

void render(ShaderProgram* shader, const Renderer& renderer) {
    ZoneScoped;
    // The shader builds a smaller grid than this; drawing only that many left water missing.
    constexpr int drawnCells = 220 * 220;
    // Core profile needs a vertex array bound even though the shader reads none.
    static GLuint vertexArray = [] {
        GLuint id;
        glGenVertexArrays(1, &id);
        return id;
    }();

    ChunkModel& chunkModel = Chunks.getChunkModel();
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));

    copyScene(renderer);

    shader->use();
    shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                          CameraConstants::WORLD_UP_AXIS));
    shader->setMat4("projection", DisplayState::perspectiveMatrix);
    shader->setVec3("viewPos", view.position);
    shader->setFloat("seaLevel", DebugState::seaLevel);
    shader->setFloat("halfExtent", 0.7f * DisplayState::farPlane);
    shader->setFloat("time", static_cast<float>(glfwGetTime()));
    shader->setVec3("sunPosition", sun.position);
    shader->setVec3("lightColor", sun.directLight());
    shader->setVec3("topColor", sun.topColor);
    shader->setVec3("horizonColor", sun.horizonColor);
    shader->setVec3("bottomColor", sun.bottomColor);
    shader->setFloat("worldTexelSize", chunkModel.normalMapBuffer.texelSize);
    shader->setFloat("normalMapBufferSize",
                     static_cast<float>(chunkModel.normalMapBuffer.bufferSize));
    shader->setFloat("heightRange", static_cast<float>(TerrainConfig::renderRadius *
                                                       TerrainConfig::gridSize));
    chunkModel.heightBufferTexture->bindTexture(shader, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, colorCopy);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, depthCopy);
    shader->setInt("sceneColor", 1);
    shader->setInt("sceneDepth", 2);
    shader->setFloat("nearExtent", 450.0f);
    shader->setFloat("waveHeight", DebugState::waveHeight);
    shader->setFloat("waveChop", DebugState::waveChop);
    shader->setFloat("clarity", DebugState::waterClarity);
    shader->setFloat("foamAmount", DebugState::foamAmount);
    shader->setBool("screenReflections", DebugState::waterReflections);

    GLStateFlags flags;
    flags.cullFace = false;  // visible from below too
    GLState::applyState(flags);

    TracyGpuZone("water: draw");
    glBindVertexArray(vertexArray);
    glDrawArrays(GL_TRIANGLES, 0, 6 * drawnCells);
    glBindVertexArray(0);
}

}  // namespace WaterRenderer
