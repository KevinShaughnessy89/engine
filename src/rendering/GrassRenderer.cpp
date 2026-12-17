#include "GrassRenderer.hpp"

#include <tracy/Tracy.hpp>

#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/TerrainConfig.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/Texture.hpp"
#include "rendering/TextureManager.hpp"

namespace {
// Core profile refuses to draw without a vertex array bound, even when the shader reads none.
GLuint emptyVertexArray() {
    static GLuint vertexArray = [] {
        GLuint id;
        glGenVertexArrays(1, &id);
        return id;
    }();
    return vertexArray;
}

void drawField(ShaderProgram* shader, Renderer& renderer, const glm::vec3& camera, float tileSize,
               float minDistance, float maxDistance) {
    using namespace GrassRenderer;
    int bladesPerTile = static_cast<int>(bladesPerSquareMeter * tileSize * tileSize);
    shader->setFloat("tileSize", tileSize);
    shader->setInt("bladesPerTile", bladesPerTile);
    GLint tileLocation = shader->getUniformLocation("tile");
    std::array<glm::vec4, 6> frustumPlanes = renderer.getFrustrumPlanes();

    // Tall enough for the steepest ground that still grows grass, plus the blades.
    glm::vec3 halfExtent(0.5f * tileSize + 1.0f, 0.6f * tileSize + 1.0f, 0.5f * tileSize + 1.0f);

    glm::ivec2 firstTile(glm::floor((glm::vec2(camera.x, camera.z) - maxDistance) / tileSize));
    glm::ivec2 lastTile(glm::floor((glm::vec2(camera.x, camera.z) + maxDistance) / tileSize));
    for (int z = firstTile.y; z <= lastTile.y; z++) {
        for (int x = firstTile.x; x <= lastTile.x; x++) {
            glm::vec2 center = (glm::vec2(x, z) + 0.5f) * tileSize;
            float height;
            if (!Chunks.sampleBakedHeight(center.x, center.y, height)) continue;

            glm::vec3 aabbMin = glm::vec3(center.x, height, center.y) - halfExtent;
            glm::vec3 aabbMax = glm::vec3(center.x, height, center.y) + halfExtent;
            float nearest = glm::distance(camera, glm::clamp(camera, aabbMin, aabbMax));
            float farthest =
                glm::length(glm::max(glm::abs(camera - aabbMin), glm::abs(camera - aabbMax)));
            if (nearest > maxDistance || farthest < minDistance) continue;
            if (renderer.shouldFrustrumCull(frustumPlanes, aabbMin, aabbMax)) continue;

            // grass.vert thins by each blade's own distance; this skips the ones it would drop.
            float thinningDistance = std::max({nearest, minDistance, fullDensityDistance});
            float density = std::pow(fullDensityDistance / thinningDistance, densityFalloff);
            int bladeCount = static_cast<int>(std::ceil(bladesPerTile * density));
            int segments = thinningDistance > simpleBladeDistance ? 1 : 3;

            shader->setInt("bladeSegments", segments);
            glUniform2i(tileLocation, x, z);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 2 * segments + 1, bladeCount);
        }
    }
}
}  // namespace

namespace GrassRenderer {

void render(ShaderProgram* shader, Renderer& renderer) {
    ZoneScoped;
    ChunkModel& chunkModel = Chunks.getChunkModel();
    glm::vec3 camera = Registry.get<ViewState>(CameraController::activeCamera).position;

    chunkModel.terrainDiffuseMapArray->bindTexture(shader, 0);
    Textures.getTexture("data_terrain_displacement")->bindTexture(shader, 1);
    chunkModel.normalMapBufferTexture->bindTexture(shader, 2);
    chunkModel.heightBufferTexture->bindTexture(shader, 3);

    shader->setFloat("time", static_cast<float>(glfwGetTime()));
    shader->setFloat("chunkWorldSize", static_cast<float>(TerrainConfig::gridSize));
    shader->setFloat("worldTexelSize", chunkModel.normalMapBuffer.texelSize);
    shader->setFloat("normalMapBufferSize",
                     static_cast<float>(chunkModel.normalMapBuffer.bufferSize));
    shader->setFloat("fullDensityDistance", fullDensityDistance);
    shader->setFloat("maxDistance", maxDistance);
    shader->setFloat("densityFalloff", densityFalloff);
    shader->setVec2("handover", handoverStart, handoverEnd);
    shader->setFloat("seaLevel", DebugState::showWater ? DebugState::seaLevel : -1.0e9f);

    glBindVertexArray(emptyVertexArray());
    shader->setBool("isFarField", false);
    drawField(shader, renderer, camera, nearTileSize, 0.0f, handoverEnd);
    shader->setBool("isFarField", true);
    drawField(shader, renderer, camera, farTileSize, handoverStart, maxDistance);
    glBindVertexArray(0);
}

}  // namespace GrassRenderer
