#include "environment/TerrainAssetFactory.hpp"

#include "PerlinNoise.hpp"
#include "collision/TrunkGrid.hpp"
#include "components/rendering/CloseUpTree.hpp"
#include "components/rendering/InstanceLOD.hpp"
#include "components/rendering/InstancedRenderable.hpp"
#include "components/rendering/ShadowImposter.hpp"
#include "components/rendering/TerrainTreeImposter.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/CollisionShapeGrid.hpp"
#include "environment/EnvironmentState.hpp"
#include "environment/GridHelper.hpp"
#include "environment/Lodge.hpp"
#include "environment/TerrainConfig.hpp"
#include "rendering/AssetFilePath.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/GLState.hpp"
#include "rendering/InstancedMeshVertex.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/Texture.hpp"
#include "rendering/TextureManager.hpp"
#include "rendering/TextureState.hpp"
#include "stb_image_write.h"

void ImposterBaker::init() {
    int atlasSize = gridRes * tileSize;
    atlasPixels.resize(atlasSize * atlasSize * 4, 0);

    bakeShader =
        new ShaderProgram(Config::instancedModelVertexPath, Config::imposterBakeFragmentPath);

    glGenFramebuffers(1, &captureFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);

    glGenTextures(1, &colorTexture);
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, tileSize, tileSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);

    glGenRenderbuffers(1, &depthRBO);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, tileSize, tileSize);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRBO);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

glm::vec3 ImposterBaker::octDecode(float u, float v) {
    glm::vec3 dir(u, v, 1.0f - std::abs(u) - std::abs(v));
    return glm::normalize(dir);
}

void ImposterBaker::blitTile(int col, int row, const std::vector<unsigned char>& pixels) {
    int atlasSize = gridRes * tileSize;
    for (int y = 0; y < tileSize; ++y) {
        int rowOffset = y * tileSize * 4;
        int destY = row * tileSize + y;
        int destRowOffset = (destY * atlasSize + col * tileSize) * 4;
        std::memcpy(&atlasPixels[destRowOffset], &pixels[rowOffset], tileSize * 4);
    }
}

void ImposterBaker::captureView(const glm::vec3& treeCenter, float boundingRadius,
                                const glm::vec3& viewDir, std::vector<unsigned char>& outPixels,
                                InstancedModel* model) {
    glBindFramebuffer(GL_FRAMEBUFFER, captureFBO);
    glViewport(0, 0, tileSize, tileSize);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // textureDiffuse is GL_SRGB8_ALPHA8, so sampling it always decodes to linear -- without this,
    // that linear value gets written straight into colorTexture (also GL_SRGB8_ALPHA8) with no
    // re-encode, so the bytes glReadPixels/stbi_write_png see are a full gamma curve too dark.
    glEnable(GL_FRAMEBUFFER_SRGB);

    // Reset every field to the GLStateFlags baseline rather than nudging off of GLState::current.
    GLState::setDepthFunc(GL_LESS);
    GLState::setDepthTest(true);
    GLState::setDepthMask(true);
    GLState::setCullFace(true);
    GLState::setDepthClamp(false);
    GLState::setBlend(true);
    GLState::setBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    GLState::setWireframe(false);

    glm::vec3 eye = treeCenter + viewDir * boundingRadius * 2.0f;
    glm::vec3 up = std::abs(viewDir.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    glm::mat4 view = glm::lookAt(eye, treeCenter, up);

    glm::mat4 proj = glm::ortho(-boundingRadius, boundingRadius, -boundingRadius, boundingRadius,
                                0.01f, boundingRadius * 4.0f);

    bakeShader->use();
    bakeShader->setMat4("view", view);
    bakeShader->setMat4("projection", proj);

    for (auto& mesh : model->meshes) {
        GLState::setCullFace(!mesh.isAlphaCutout);
        mesh.render(bakeShader, TextureState::firstFreeTextureID);
    }

    outPixels.resize(static_cast<size_t>(tileSize * tileSize * 4));

    glReadPixels(0, 0, tileSize, tileSize, GL_RGBA, GL_UNSIGNED_BYTE, outPixels.data());

    glDisable(GL_FRAMEBUFFER_SRGB);
}

void ImposterBaker::saveAtlas(const std::string& path) {
    int atlasSize = gridRes * tileSize;
    // stbi expects rows top-to-bottom; glReadPixels returns bottom-to-top,
    // so flip vertically before writing or your baked tree will be upside down.
    std::vector<unsigned char> flipped(atlasPixels.size());
    int rowBytes = atlasSize * 4;
    for (int y = 0; y < atlasSize; ++y) {
        std::memcpy(&flipped[y * rowBytes], &atlasPixels[(atlasSize - 1 - y) * rowBytes], rowBytes);
    }
    stbi_write_png(path.c_str(), atlasSize, atlasSize, 4, flipped.data(), rowBytes);
}

void ImposterBaker::bakeTreeImposter(const glm::vec3 treeCenter, float boundingRadius,
                                     InstancedModel* model) {
    std::vector<unsigned char> pixels;

    for (int row = 0; row < gridRes; ++row) {
        for (int col = 0; col < gridRes; ++col) {
            float u = (static_cast<float>(col) + 0.5f) / static_cast<float>(gridRes);
            float v = (static_cast<float>(row) + 0.5f) / static_cast<float>(gridRes);
            glm::vec3 viewDir = octDecode(u * 2.0f - 1.0f, v * 2.0f - 1.0f);

            captureView(treeCenter, boundingRadius, viewDir, pixels, model);
            blitTile(col, row, pixels);
        }
    }
}

void ImposterBaker::cleanup() {
    glDeleteFramebuffers(1, &captureFBO);
    glDeleteTextures(1, &colorTexture);
    glDeleteRenderbuffers(1, &depthRBO);
    delete bakeShader;
    bakeShader = nullptr;
}

void TerrainAssetFactory::generateTreePlacements(
    std::unordered_map<glm::ivec2, std::unique_ptr<CollisionShapeGrid>, PairHash_1>&
        chunkCollisionGrid) {
    std::mt19937 rng(TerrainConfig::seed);
    std::uniform_real_distribution<float> unit(0.f, 1.f);

    std::vector<float> treeWeights, coverWeights;
    for (const TreeSpecies& species : treeSpecies) treeWeights.push_back(species.weight);
    for (const TreeSpecies& species : groundCover) coverWeights.push_back(species.weight);
    std::discrete_distribution<size_t> pickTree(treeWeights.begin(), treeWeights.end());
    std::discrete_distribution<size_t> pickCover(coverWeights.begin(), coverWeights.end());

    // Runs again on every terrain regeneration, so drop the previous world's plants first.
    for (const std::vector<TreeSpecies>* kinds : {&treeSpecies, &groundCover}) {
        for (const TreeSpecies& species : *kinds) {
            species.model->allInstances.clear();
            species.model->largestInstance = species.maxScale;
            if (!species.imposterModel) continue;
            species.closeUpModel->allInstances.clear();
            species.closeUpModel->largestInstance = species.maxScale;
            species.imposterModel->allInstances.clear();
            species.imposterModel->largestInstance = species.maxScale;
        }
    }

    // The ground's bumps are taller than a fern's hidden base, so small plants follow them.
    int bumpSize = 0;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, Textures.getTexture("data_terrain_displacement")->textureID);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 3, GL_TEXTURE_WIDTH, &bumpSize);
    std::vector<uint8_t> bumps(bumpSize * bumpSize);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 3, GL_RED, GL_UNSIGNED_BYTE, bumps.data());

    std::vector<Trunk> trunks;

    // Whether the ground is painted as rock; repeats layerWeights() in terrain.frag.
    auto isRocky = [](const glm::vec2& xz, float slope, float aboveSea) {
        auto hash = [](glm::vec2 p) {
            p = glm::fract(p * glm::vec2(123.34f, 456.21f));
            p += glm::dot(p, p + 45.32f);
            return glm::fract(p.x * p.y);
        };
        auto valueNoise = [&hash](glm::vec2 p) {
            const glm::vec2 cell = glm::floor(p);
            const glm::vec2 f = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), p - cell);
            return glm::mix(
                glm::mix(hash(cell), hash(cell + glm::vec2(1.0f, 0.0f)), f.x),
                glm::mix(hash(cell + glm::vec2(0.0f, 1.0f)), hash(cell + 1.0f), f.x), f.y);
        };
        auto steepness = [](float degrees) { return 1.0f - std::cos(glm::radians(degrees)); };

        const float noise = 0.65f * valueNoise(xz / 50.0f) + 0.35f * valueNoise(xz / 12.0f);
        slope += (noise - 0.5f) * 0.04f;
        const float rock = glm::smoothstep(steepness(39.0f), steepness(46.0f), slope);
        const float scree =
            glm::smoothstep(steepness(35.0f), steepness(41.0f), slope) * (1.0f - rock);

        const float shoreTop = glm::mix(0.3f, 2.0f, valueNoise(xz / 60.0f)) +
                               0.5f * (valueNoise(xz / 9.0f) - 0.5f);
        const float shore =
            1.0f - glm::smoothstep(shoreTop - 0.25f, shoreTop + 0.25f, aboveSea);
        const float outcrop = glm::smoothstep(0.55f, 0.75f, valueNoise(xz / 18.0f));

        // The shader doesn't draw a layer fainter than 0.04.
        return rock + (1.0f - rock - scree) * shore * outcrop > 0.04f || scree > 0.5f;
    };

    auto plant = [&](const TreeSpecies& species, float x, float z, float flattest) {
        if (Lodge::covers(x, z, species.imposterModel ? 5.0f : 1.5f)) return false;
        // Runs in post-processing with every chunk loaded, so the baked map is present.
        float height;
        if (!Chunks.sampleBakedHeight(x, z, height)) return false;
        if (height < DebugState::seaLevel + 1.0f) return false;  // nothing grows in the water
        const glm::vec3 normal = Chunks.sampleBakedNormal(x, z);
        if (normal.y < flattest) return false;
        if (!species.blocksMovement &&
            isRocky(glm::vec2(x, z), 1.0f - normal.y, height - DebugState::seaLevel)) {
            return false;  // boulders are at home on rock
        }

        const bool isCover = !species.imposterModel;
        if (isCover) {
            // Matches detailOffset() in groundDetail.glsl.
            const glm::ivec2 texel(glm::fract(glm::vec2(x, z) / 4.0f) *
                                   static_cast<float>(bumpSize));
            const float bump = bumps[std::min(texel.y, bumpSize - 1) * bumpSize +
                                     std::min(texel.x, bumpSize - 1)] / 255.0f;
            height += 0.5f * (bump - 0.372f);
        }

        const float scale = glm::mix(species.minScale, species.maxScale, unit(rng));
        float yaw = glm::two_pi<float>() * unit(rng);
        // Lying along the contour keeps both ends of a log on the ground.
        if (species.liesAlongSlope && normal.y < 0.999f) yaw = std::atan2(normal.x, -normal.z);

        // Same turn as rotationY() in instancedModel.vert.
        auto turned = [&](const glm::vec3& offset) {
            return scale * glm::vec3(std::cos(yaw) * offset.x - std::sin(yaw) * offset.z, offset.y,
                                     std::sin(yaw) * offset.x + std::cos(yaw) * offset.z);
        };

        glm::vec3 tint(1.0f);
        if (species.imposterModel) {
            // From the position, since drawing from rng would rearrange the forest.
            const float random = glm::fract(std::sin(x * 12.9898f + z * 78.233f) * 43758.5453f);
            const float warmth = 2.0f * random - 1.0f;
            tint = glm::mix(0.85f, 1.15f, glm::fract(random * 97.0f)) *
                   glm::vec3(1.0f + 0.12f * warmth, 1.0f, 1.0f - 0.15f * warmth);
        }
        InstancedMeshVertex placement{glm::vec3(x, height, z), glm::vec3(scale), tint,
                                      glm::vec2(0.0f), yaw};
        placement.position.y -= (species.model->getMinCoordinates().y + species.sink) * scale;
        species.model->allInstances.push_back(placement);
        trunks.push_back({placement.position + turned(species.trunkOffset),
                          species.trunkRadius * scale, species.trunkHeight * scale,
                          ModelRegistry.getEntity(species.modelName, species.modelIndex),
                          static_cast<uint32_t>(species.model->allInstances.size() - 1)});

        if (species.imposterModel) {
            species.closeUpModel->allInstances.push_back(placement);
            // The imposter quad is built around the model's center rather than its base.
            placement.position += turned(species.imposterCenterOffset);
            species.imposterModel->allInstances.push_back(placement);
        }
        return true;
    };

    glm::ivec2 cameraChunk = GridHelper::worldToChunkIndex(
        Registry.get<ViewState>(CameraController::activeCamera).position);
    glm::vec2 treeMin = glm::max(
        EnvironmentState::worldMin,
        glm::vec2((cameraChunk - TerrainConfig::treeRadius) * TerrainConfig::gridSize));
    glm::vec2 treeMax = glm::min(
        EnvironmentState::worldMax,
        glm::vec2((cameraChunk + TerrainConfig::treeRadius) * TerrainConfig::gridSize));

    const float flattestCover = 0.8f;
    int treeCount = 0;
    int coverCount = 0;
    const float spacing = TerrainConfig::treeSpacing;
    for (float x = treeMin.x; x < treeMax.x; x += spacing) {
        for (float z = treeMin.y; z < treeMax.y; z += spacing) {
            // Off the grid, so the trees don't stand in rows.
            const float spotX = x + 0.7f * spacing * (unit(rng) - 0.5f);
            const float spotZ = z + 0.7f * spacing * (unit(rng) - 0.5f);

            // Broad noise lays out the woods, and finer noise roughens their edges.
            const glm::vec2 woods = glm::vec2(x, z) / TerrainConfig::forestSize;
            const float wooded =
                PerlinNoise::perlin2D(woods.x + 31.7f, woods.y + 11.3f) +
                0.35f * PerlinNoise::perlin2D(3.8f * woods.x + 5.1f, 3.8f * woods.y + 47.9f);
            const float forest = glm::smoothstep(
                TerrainConfig::forestStart, TerrainConfig::forestStart + 0.12f, wooded);

            const float noise = PerlinNoise::perlin2D(x * 0.05f, z * 0.05f) *
                                std::max(forest, TerrainConfig::loneTreeShare);
            if (noise < unit(rng)) {
                if (unit(rng) < TerrainConfig::openGroundCoverChance) {
                    coverCount +=
                        plant(groundCover[pickCover(rng)], spotX, spotZ, flattestCover);
                }
                continue;
            }
            if (!plant(treeSpecies[pickTree(rng)], spotX, spotZ, 0.0f)) continue;
            treeCount++;

            for (int i = 0; i < TerrainConfig::groundCoverPerTree; i++) {
                const float angle = glm::two_pi<float>() * unit(rng);
                const float reach = 1.2f + 6.0f * unit(rng);
                coverCount += plant(groundCover[pickCover(rng)], spotX + reach * std::cos(angle),
                                    spotZ + reach * std::sin(angle), flattestCover);
            }
        }
    }

    TrunkGrid::replace(trunks);
    std::cout << "Final trees size " << treeCount << ", ground cover " << coverCount << std::endl;
}

void TerrainAssetFactory::bakeTreeImposters() {
    for (TreeSpecies& species : treeSpecies) createTreeImposter(species);

    for (TreeSpecies& species : groundCover) {
        species.model = ModelRegistry.getInstancedModel(species.modelName, species.modelIndex);
        entt::entity entity = ModelRegistry.getEntity(species.modelName, species.modelIndex);
        Registry.emplace_or_replace<InstanceLOD>(entity, species.drawDistance, false);
        if (!species.blocksMovement) continue;

        const glm::vec3 min = species.model->getMinCoordinates();
        const glm::vec3 size = species.model->getMaxCoordinates() - min;
        species.trunkOffset = min + glm::vec3(0.5f * size.x, 0.0f, 0.5f * size.z);
        species.trunkRadius = 0.2f * (size.x + size.z);  // a little inside its outline
        species.trunkHeight = 0.8f * size.y;
    }
}

// Reads the trunk's size off the bark at about waist height, where there are few branches.
void TerrainAssetFactory::measureTrunk(TreeSpecies& species) {
    float bottom = species.model->getMinCoordinates().y;
    float treeHeight = species.model->getMaxCoordinates().y - bottom;

    std::vector<glm::vec2> bark;
    for (const InstancedMesh& mesh : species.model->meshes) {
        if (mesh.isAlphaCutout || mesh.hasAlphaMap) continue;  // leaves
        if (mesh.material.ends_with("_thin")) continue;       // side branches
        for (const MeshVertex& vertex : mesh.vertices) {
            float height = vertex.position.y - bottom;
            if (height > 0.5f && height < 2.0f) {
                bark.emplace_back(vertex.position.x, vertex.position.z);
            }
        }
    }
    if (bark.empty()) {
        std::cerr << "Warning: no trunk found for " << species.modelName << " "
                  << species.modelIndex << ", so it won't block anything." << std::endl;
        return;
    }

    glm::vec2 center(0.0f);
    for (const glm::vec2& point : bark) center += point / static_cast<float>(bark.size());
    std::vector<float> distances;
    for (const glm::vec2& point : bark) distances.push_back(glm::distance(point, center));
    auto median = distances.begin() + distances.size() / 2;
    std::nth_element(distances.begin(), median, distances.end());

    species.trunkOffset = glm::vec3(center.x, bottom, center.y);
    species.trunkRadius = *median;
    species.trunkHeight = 0.6f * treeHeight;  // above that it's thin and hidden by leaves
    if (DebugState::debugToggle) {
        std::cout << "[Trunk] " << species.modelName << " " << species.modelIndex << ": radius "
                  << species.trunkRadius << ", height " << species.trunkHeight << ", offset "
                  << species.trunkOffset << std::endl;
    }
}

void TerrainAssetFactory::createTreeImposter(TreeSpecies& species) {
    const std::string& imposterName = species.imposterName;
    std::string path =
        Config::ProjectRootDir + "/" + AssetFilePath::terrainTextures + imposterName + ".png";

    InstancedModel* model = ModelRegistry.getInstancedModel(species.modelName, species.modelIndex);
    species.model = model;
    measureTrunk(species);

    glm::vec3 min = model->getMinCoordinates();
    glm::vec3 max = model->getMaxCoordinates();
    glm::vec3 extent = max - min;
    float boundingRadius = std::max({extent.x, extent.y, extent.z}) * 0.5f;
    glm::vec3 center = (min + max) * 0.5f;

    if (!std::filesystem::exists(path)) {
        model->updateVisibleInstances({InstancedMeshVertex{glm::vec3(0.0f), glm::vec3(1.0f)}});

        baker.init();
        baker.bakeTreeImposter(center, boundingRadius, model);
        baker.saveAtlas(path);
        baker.cleanup();
    }

    Texture* atlasTexture = Textures.getTexture(imposterName);
    if (!atlasTexture) {
        std::string filename = imposterName + ".png";
        TextureData atlasData(path, imposterName, filename);
        auto owned = std::make_unique<Texture2D>(std::vector<TextureData*>{&atlasData},
                                                 imposterName, "treeAtlasTexture");
        atlasTexture = owned.get();
        Textures.addTexture(imposterName, std::move(owned));
    }

    atlasTexture->setUniform("treeAtlasTexture");
    // Quad stays symmetric around its own origin -- the offset from instancePosition (the
    // tree's base) to the model's true center (the point captureView() orbits around when
    // baking) is instead stored in species.imposterCenterOffset below and applied to
    // instancePosition itself in generateTreePlacements(), so it holds for X/Z as well as Y.
    std::vector<MeshVertex> quadVertices = {
        {{-boundingRadius, boundingRadius, 0.0f, 1.0f}, {0, 0, 0}, {0, 1}, {0, 0, 0}, {0, 0, 0}},
        {{-boundingRadius, -boundingRadius, 0.0f, 1.0f}, {0, 0, 0}, {0, 0}, {0, 0, 0}, {0, 0, 0}},
        {{boundingRadius, -boundingRadius, 0.0f, 1.0f}, {0, 0, 0}, {1, 0}, {0, 0, 0}, {0, 0, 0}},
        {{boundingRadius, boundingRadius, 0.0f, 1.0f}, {0, 0, 0}, {1, 1}, {0, 0, 0}, {0, 0, 0}},
    };
    std::vector<unsigned int> quadIndices = {0, 1, 2, 0, 2, 3};

    species.imposterCenterOffset = center;

    imposterModels.push_back(std::make_unique<InstancedModel>(
        std::move(quadVertices), std::move(quadIndices), atlasTexture));
    InstancedModel* imposterModel = imposterModels.back().get();
    species.imposterModel = imposterModel;

    // getMinCoordinates()/getMaxCoordinates() are normally filled in per-vertex by
    // ModelLoader::processMesh() while parsing an assimp scene -- this quad is built directly,
    // so cullInstances() would otherwise see the +-infinity defaults and never cull it.
    imposterModel->min[0] = -boundingRadius;
    imposterModel->max[0] = boundingRadius;
    imposterModel->min[1] = -boundingRadius;
    imposterModel->max[1] = boundingRadius;
    imposterModel->min[2] = 0.0f;
    imposterModel->max[2] = 0.0f;

    entt::entity treeEntity = ModelRegistry.getEntity(species.modelName, species.modelIndex);
    // models.json lists the close-up models after the plain ones, in the same order.
    const int closeUpIndex =
        species.modelIndex + static_cast<int>(std::ranges::count(treeSpecies, species.modelName,
                                                                 &TreeSpecies::modelName));
    species.closeUpModel = ModelRegistry.getInstancedModel(species.modelName, closeUpIndex);
    // Thinned leaves grow past the full tree's own bounds, by about as much as the plain model's.
    for (int axis = 0; axis < 3; axis++) {
        species.closeUpModel->min[axis] = model->min[axis];
        species.closeUpModel->max[axis] = model->max[axis];
    }

    // Both models draw the full tree's leaves, shuffled so that the first part of them is an even
    // spread. Every pass then thins them with distance alike, by drawing less of the list.
    for (InstancedMesh& leaves : species.closeUpModel->meshes) {
        if (!leaves.isAlphaCutout || leaves.leafCards > 0) continue;
        std::vector<size_t> order(leaves.indices.size() / 6);
        std::iota(order.begin(), order.end(), size_t{0});
        std::shuffle(order.begin(), order.end(), std::mt19937(species.modelIndex));

        std::vector<MeshVertex> vertices;
        std::vector<unsigned int> indices;
        glm::vec3 crownMin(std::numeric_limits<float>::max());
        glm::vec3 crownMax(std::numeric_limits<float>::lowest());
        vertices.reserve(4 * order.size());
        indices.reserve(6 * order.size());
        bool separateCards = !order.empty();
        for (size_t card : order) {
            const unsigned int base = static_cast<unsigned int>(vertices.size());
            std::vector<unsigned int> corners;
            for (size_t i = 6 * card; i < 6 * card + 6; i++) {
                auto corner = std::find(corners.begin(), corners.end(), leaves.indices[i]);
                indices.push_back(base + static_cast<unsigned int>(corner - corners.begin()));
                if (corner == corners.end()) corners.push_back(leaves.indices[i]);
            }
            separateCards = corners.size() == 4;
            if (!separateCards) break;

            glm::vec3 center(0.0f);
            for (unsigned int corner : corners) {
                center += 0.25f * glm::vec3(leaves.vertices[corner].position);
            }
            crownMin = glm::min(crownMin, center);
            crownMax = glm::max(crownMax, center);
            for (unsigned int corner : corners) {
                vertices.push_back(leaves.vertices[corner]);
                vertices.back().tangent = center;
            }
        }
        if (!separateCards) {
            std::cerr << "Warning: " << species.modelName << " " << species.modelIndex
                      << " has leaves that aren't separate cards, so they won't thin out."
                      << std::endl;
            continue;
        }

        for (InstancedModel* target : {species.closeUpModel, species.model}) {
            for (InstancedMesh& mesh : target->meshes) {
                if (!mesh.isAlphaCutout) continue;
                mesh.vertices = vertices;
                mesh.indices = indices;
                mesh.leafCards = static_cast<int>(order.size());
                mesh.crownCenter = 0.5f * (crownMin + crownMax);
                mesh.crownRadii = glm::max(0.5f * (crownMax - crownMin), glm::vec3(0.1f));
                glDeleteBuffers(1, &mesh.instancedVBO);
                mesh.meshSetup = false;
                mesh.setupMesh();
            }
        }
    }

    if (Registry.all_of<InstanceLOD>(treeEntity) &&
        Registry.all_of<InstancedRenderable>(treeEntity)) {
        std::cerr
            << "Warning: Tree entity already has InstanceLOD and InstancedRenderable components. "
               "Skipping adding new ones."
            << std::endl;
    } else {
        Registry.emplace<InstanceLOD>(treeEntity, TerrainConfig::treeImposterDistanceLOD, false,
                                      TerrainConfig::treeCloseUpDistance);
        entt::entity closeUp = ModelRegistry.getEntity(species.modelName, closeUpIndex);
        Registry.emplace<InstanceLOD>(closeUp, TerrainConfig::treeCloseUpDistance, false);
        Registry.emplace<CloseUpTree>(closeUp, treeEntity);
        Registry.emplace<ShadowImposter>(treeEntity, imposterModel, center, boundingRadius,
                                         baker.gridRes);

        entt::entity imposterEntity = Registry.create();
        Registry.emplace<InstancedRenderable>(imposterEntity, imposterModel,
                                              Display.getImposterModelShaderID(),
                                              RenderLayer::TreeImposters, true);
        Registry.emplace<TerrainTreeImposter>(imposterEntity, baker.gridRes, species.modelIndex,
                                              treeEntity);
        Registry.emplace<InstanceLOD>(imposterEntity, TerrainConfig::treeImposterDistanceLOD, true);
    }
}
