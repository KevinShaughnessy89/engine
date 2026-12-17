#include "WaterRenderer.hpp"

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
#include "rendering/ShaderProgram.hpp"
#include "rendering/Texture.hpp"

namespace WaterRenderer {

void render(ShaderProgram* shader) {
    constexpr int cellsPerSide = 64;
    // Core profile needs a vertex array bound even though the shader reads none.
    static GLuint vertexArray = [] {
        GLuint id;
        glGenVertexArrays(1, &id);
        return id;
    }();

    ChunkModel& chunkModel = Chunks.getChunkModel();
    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));

    shader->use();
    shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                          CameraConstants::WORLD_UP_AXIS));
    shader->setMat4("projection", DisplayState::perspectiveMatrix);
    shader->setVec3("viewPos", view.position);
    shader->setFloat("seaLevel", DebugState::seaLevel);
    shader->setFloat("halfExtent", 0.7f * DisplayState::farPlane);
    shader->setInt("cellsPerSide", cellsPerSide);
    shader->setFloat("time", static_cast<float>(glfwGetTime()));
    shader->setVec3("sunPosition", sun.position);
    shader->setVec3("lightColor", sun.sunColor * sun.lightStrength);
    shader->setVec3("topColor", sun.topColor);
    shader->setVec3("horizonColor", sun.horizonColor);
    shader->setVec3("bottomColor", sun.bottomColor);
    shader->setFloat("worldTexelSize", chunkModel.normalMapBuffer.texelSize);
    shader->setFloat("normalMapBufferSize",
                     static_cast<float>(chunkModel.normalMapBuffer.bufferSize));
    shader->setFloat("heightRange", static_cast<float>(TerrainConfig::renderRadius *
                                                       TerrainConfig::gridSize));
    chunkModel.heightBufferTexture->bindTexture(shader, 0);

    GLStateFlags flags;
    flags.cullFace = false;  // visible from below too
    GLState::applyState(flags);

    glBindVertexArray(vertexArray);
    glDrawArrays(GL_TRIANGLES, 0, 6 * cellsPerSide * cellsPerSide);
    glBindVertexArray(0);
}

}  // namespace WaterRenderer
