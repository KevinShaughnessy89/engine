#include "GrassRenderer.hpp"

#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/TerrainConfig.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/ChunkModel.hpp"
#include "rendering/ComputeShader.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/Renderer.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/Texture.hpp"
#include "rendering/TextureManager.hpp"
#include "rendering/UniformUpdater.hpp"

namespace {
// std430 layouts, mirrored by GrassTile in grassBlades.comp and GrassDraws in grassBlade.glsl.
struct GrassTile {
    glm::ivec2 tile;
    float tileSize;
    int bladesPerTile;
    int firstCandidate;
    int bladeCount;
    int segments;
    int isFarField;
};
static_assert(sizeof(GrassTile) == 32);

struct GrassDraws {
    GLuint detailedVertexCount = 7, detailedBladeCount = 0, detailedFirst = 0, detailedBase = 0;
    GLuint simpleVertexCount = 3, simpleBladeCount = 0, simpleFirst = 0, simpleBase = 0;
};

constexpr GLuint bladeBinding = 5;  // must match grassBlade.glsl and grassBlades.comp
constexpr GLuint tileBinding = 6;
constexpr GLuint drawBinding = 7;
constexpr GLsizeiptr bladeBytes = 48;  // sizeof(GrassBlade) in grassBlade.glsl
constexpr int groupSize = 64;           // local_size_x in grassBlades.comp
constexpr int maxGroups = 65535;        // the smallest maximum dispatch size GL allows

GLuint bladeBuffer = 0, tileBuffer = 0, drawBuffer = 0;
int bladeCapacity = 0;

// Core profile refuses to draw without a vertex array bound, even when the shader reads none.
GLuint emptyVertexArray() {
    ZoneScoped;
    static GLuint vertexArray = [] {
        GLuint id;
        glGenVertexArrays(1, &id);
        return id;
    }();
    return vertexArray;
}

// The tiles of one field that are in view and in range, each with how many blades it may grow.
void collectTiles(std::vector<GrassTile>& tiles, int& candidates, Renderer& renderer,
                  const glm::vec3& camera, float tileSize, float minDistance, float maxDistance,
                  bool isFarField) {
    ZoneScoped;
    using namespace GrassRenderer;
    int bladesPerTile = static_cast<int>(bladesPerSquareMeter * tileSize * tileSize);
    std::array<glm::vec4, 6> frustumPlanes = Renderer::outdoors.planes;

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

            // The compute pass thins by each blade's distance; this skips blades it would drop.
            float thinningDistance = std::max({nearest, minDistance, fullDensityDistance});
            float density = std::pow(fullDensityDistance / thinningDistance, densityFalloff);
            int bladeCount = static_cast<int>(std::ceil(bladesPerTile * density));
            int segments = thinningDistance > simpleBladeDistance ? 1 : 3;

            tiles.push_back({glm::ivec2(x, z), tileSize, bladesPerTile, candidates, bladeCount,
                             segments, isFarField ? 1 : 0});
            candidates += bladeCount;
        }
    }
}

void ensureBuffers(int candidates) {
    ZoneScoped;
    if (!bladeBuffer) {
        glGenBuffers(1, &bladeBuffer);
        glGenBuffers(1, &tileBuffer);
        glGenBuffers(1, &drawBuffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, drawBuffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(GrassDraws), nullptr, GL_DYNAMIC_DRAW);
    }
    // Every candidate might survive, so there is room for all of them; it only ever grows.
    if (candidates > bladeCapacity) {
        bladeCapacity = candidates + candidates / 2;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bladeBuffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER, bladeCapacity * bladeBytes, nullptr,
                     GL_DYNAMIC_COPY);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}
}  // namespace

namespace GrassRenderer {

void render(ShaderProgram* shader, Renderer& renderer, entt::entity terrain) {
    ZoneScoped;
    ChunkModel& chunkModel = Chunks.getChunkModel();
    glm::vec3 camera = Registry.get<ViewState>(CameraController::activeCamera).position;

    std::vector<GrassTile> tiles;
    int candidates = 0;
    collectTiles(tiles, candidates, renderer, camera, nearTileSize, 0.0f,
                 std::min(handoverEnd, maxDistance), false);
    if (maxDistance > handoverStart) {
        collectTiles(tiles, candidates, renderer, camera, farTileSize, handoverStart, maxDistance,
                     true);
    }
    candidates = std::min(candidates, groupSize * maxGroups);
    if (tiles.empty() || candidates == 0) return;
    ensureBuffers(candidates);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, tileBuffer);
    glBufferData(GL_SHADER_STORAGE_BUFFER, tiles.size() * sizeof(GrassTile), tiles.data(),
                 GL_STREAM_DRAW);
    GrassDraws resetDraws;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, drawBuffer);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(resetDraws), &resetDraws);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, bladeBinding, bladeBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, tileBinding, tileBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, drawBinding, drawBuffer);

    {
        ZoneScopedN("GrassRenderer: blade compute");
        TracyGpuZone("grass blades");
        ComputeShader* blades = Display.getGrassBladesShader();
        blades->use();
        UniformUpdater::updateUniforms(blades, terrain);  // camera, sun and the shadow cascades

        chunkModel.terrainDiffuseMapArray->bindTexture(blades, 0);
        Textures.getTexture("data_terrain_displacement")->bindTexture(blades, 1);
        chunkModel.normalMapBufferTexture->bindTexture(blades, 2);
        chunkModel.heightBufferTexture->bindTexture(blades, 3);

        std::array<glm::vec4, 6> frustumPlanes = Renderer::outdoors.planes;
        glUniform4fv(blades->getUniformLocation("frustumPlanes"), 6, &frustumPlanes[0][0]);
        blades->setInt("tileCount", static_cast<int>(tiles.size()));
        blades->setInt("candidateCount", candidates);
        blades->setInt("bladeCapacity", bladeCapacity);
        blades->setFloat("chunkWorldSize", static_cast<float>(TerrainConfig::gridSize));
        blades->setFloat("worldTexelSize", chunkModel.normalMapBuffer.texelSize);
        blades->setFloat("normalMapBufferSize",
                         static_cast<float>(chunkModel.normalMapBuffer.bufferSize));
        blades->setFloat("fullDensityDistance", fullDensityDistance);
        blades->setFloat("maxDistance", maxDistance);
        blades->setFloat("densityFalloff", densityFalloff);
        blades->setVec2("handover", handoverStart, handoverEnd);
        blades->setFloat("seaLevel", DebugState::showWater ? DebugState::seaLevel : -1.0e9f);

        glDispatchCompute((candidates + groupSize - 1) / groupSize, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);
    }

    TracyGpuZone("grass draw");
    shader->use();
    shader->setInt("bladeCapacity", bladeCapacity);
    glBindVertexArray(emptyVertexArray());
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, drawBuffer);
    shader->setInt("bladeSegments", 3);
    shader->setBool("fromEnd", false);
    glDrawArraysIndirect(GL_TRIANGLE_STRIP, reinterpret_cast<const void*>(0));
    shader->setInt("bladeSegments", 1);
    shader->setBool("fromEnd", true);
    glDrawArraysIndirect(GL_TRIANGLE_STRIP,
                         reinterpret_cast<const void*>(offsetof(GrassDraws, simpleVertexCount)));
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);
}

}  // namespace GrassRenderer
