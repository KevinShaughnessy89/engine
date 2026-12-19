#pragma once

#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/PairHash.hpp"
#include "core/Config.hpp"
#include "environment/TerrainConfig.hpp"
#include "environment/TreeSpecies.hpp"
#include "rendering/ShaderProgram.hpp"

class InstancedModel;
class CollisionShapeGrid;

struct ImposterBaker {
    GLuint captureFBO = 0;
    GLuint depthRBO = 0;
    int tileSize = 128;
    GLuint colorTexture = 0;

    int gridRes = 8;                         // e.g. 8 -> 8x8 = 64 views
    std::vector<unsigned char> atlasPixels;  // gridRes*tileSize square, RGBA

    // Baking runs from EnvironmentManager::init(), before SunState is populated and before
    // Display.init() generates the IBL irradiance map, so the full PBR instancedModel shader
    // (which reads sunColor/ambientStrength/irradianceMap/sunPosition) isn't usable here -- those
    // uniforms would all still be at their GL-default zero. This shader just unlit-samples
    // textureDiffuse with the same alpha cutout the real shader uses, so the baked atlas is the
    // plain albedo rather than solid black.
    ShaderProgram* bakeShader = nullptr;

    void init();
    glm::vec3 octDecode(float u, float v);
    void blitTile(int col, int row, const std::vector<unsigned char>& pixels);
    void captureView(const glm::vec3& treeCenter, float boundingRadius, const glm::vec3& viewDir,
                     std::vector<unsigned char>& outPixels, InstancedModel* model);
    void saveAtlas(const std::string& path);
    void bakeTreeImposter(const glm::vec3 treeCenter, float boundingRadius, InstancedModel* model);
    void cleanup();
};

class TerrainAssetFactory {
   public:
    ImposterBaker baker;
    std::vector<TreeSpecies> treeSpecies = {
        {"alder", 0, "tree_imposter_alder_a", 1.0f, 0.8f, 1.2f, 0.3f},
        {"alder", 1, "tree_imposter_alder_b", 1.2f, 0.8f, 1.2f, 0.3f},
        {"alder", 2, "tree_imposter_alder_c", 1.2f, 0.8f, 1.2f, 0.3f},
        {"alder", 3, "tree_imposter_alder_d", 1.0f, 0.8f, 1.2f, 0.3f},
        {"oak", 0, "tree_imposter_oak_a", 1.0f, 0.8f, 1.2f, 0.3f},
        {"oak", 1, "tree_imposter_oak_b", 1.0f, 0.8f, 1.2f, 0.3f},
        {"oak", 2, "tree_imposter_oak_c", 1.0f, 0.8f, 1.2f, 0.3f},
        {"oak", 3, "tree_imposter_oak_d", 1.2f, 0.8f, 1.2f, 0.3f},
    };
    // Scattered around the trees and drawn only nearby, so these have no imposters.
    std::vector<TreeSpecies> groundCover = {
        {"fern", 0, "", 3.0f, 0.9f, 1.8f, 0.04f, 60.0f},
        {"fern", 1, "", 3.0f, 0.9f, 1.8f, 0.04f, 60.0f},
        {"fern", 2, "", 2.0f, 0.9f, 1.8f, 0.04f, 50.0f},
        {"fern", 3, "", 2.0f, 0.9f, 1.8f, 0.04f, 50.0f},
        {"anthurium", 0, "", 0.7f, 0.8f, 1.4f, 0.03f, 50.0f},
        {"anthurium", 1, "", 0.7f, 0.8f, 1.4f, 0.03f, 50.0f},
        {"anthurium", 2, "", 0.7f, 0.8f, 1.4f, 0.03f, 50.0f},
        {"greasewood", 0, "", 0.8f, 0.8f, 1.5f, 0.03f, 60.0f},
        {"greasewood", 1, "", 0.8f, 0.8f, 1.5f, 0.03f, 60.0f},
        {"greasewood", 2, "", 0.8f, 0.8f, 1.5f, 0.03f, 60.0f},
        {"greasewood", 3, "", 0.8f, 0.8f, 1.5f, 0.03f, 60.0f},
        {"boulder", 0, "", 0.8f, 0.5f, 2.2f, 0.2f, 200.0f, true},
        {"deadLog", 0, "", 0.8f, 0.8f, 1.6f, 0.08f, 120.0f, false, true},
    };

    void generateTreePlacements(std::unordered_map<glm::ivec2, std::unique_ptr<CollisionShapeGrid>,
                                                   PairHash_1>& chunkCollisionGrid);
    void bakeTreeImposters();

   private:
    std::vector<std::unique_ptr<InstancedModel>> imposterModels;

    void createTreeImposter(TreeSpecies& species);
    static void measureTrunk(TreeSpecies& species);
};
