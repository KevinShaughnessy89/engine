#pragma once
#include <vector>

#include "InstancedMeshVertex.hpp"
#include "Mesh.hpp"
#include "core/PrecompiledHeader.hpp"

class Texture;
class ShaderProgram;

class InstancedMesh : public Mesh {
   public:
    InstancedMesh(std::vector<MeshVertex>&& vertices);

    // Construct with move semantics
    InstancedMesh(std::vector<MeshVertex>&& vertices, std::vector<unsigned int>&& indices);

    InstancedMesh(std::vector<MeshVertex>&& vertices, std::vector<unsigned int>&& indices,
                  std::vector<Texture*>&& textures);

    InstancedMesh(std::vector<MeshVertex>&& vertices, std::vector<unsigned int>&& indices,
                  Texture* texture);

    void setupMesh();
    // Uploads instancedBufferData; up to thrice a frame: sun shadow, spot shadow, then camera lists.
    void uploadInstanceData();
    // Draws up to instanceCount uploaded instances, starting at firstInstance.
    void render(ShaderProgram* shader, int firstFreeTextureId = 0, bool bindTextures = true,
                GLuint firstInstance = 0,
                GLuint instanceCount = std::numeric_limits<GLuint>::max(),
                GLuint indexLimit = std::numeric_limits<GLuint>::max());

    // Share of its leaf cards a tree this far from the camera shows; mirrors leafThinning.glsl.
    float leafShare(float distance) const;
    // How many indices cover that share, with the cards still shrinking away past its edge.
    GLuint leafIndexCount(float share) const;

    GLuint instancedVBO = 0;
    GLuint instancedVAO = 0;
    size_t instanceCapacity = 1024;  // grows to fit what's uploaded
    std::string material;
    bool hasNormalMap = false;
    bool hasAlphaMap = false;
    // Flat leaf cards shaped by the diffuse texture's alpha: seen from both sides, and opaque
    // wherever they aren't cut away.
    bool isAlphaCutout = false;

    // More than 0 when the leaves are separate four-corner cards in random order, so that drawing
    // only the first part thins them evenly. Their tangents then hold each card's center.
    int leafCards = 0;
    glm::vec3 crownCenter{0.0f};  // the box around those centers
    glm::vec3 crownRadii{1.0f};
    static constexpr int minLeafCards = 700;      // kept at any distance
    static constexpr int shadowLeafCards = 2300;  // the most that cast shadows
    // Instances sorted nearest first, in runs that draw the same number of leaves.
    struct LeafBatch {
        GLuint firstInstance;
        GLuint instanceCount;
        GLuint indexCount;
    };
    std::vector<LeafBatch> leafBatches;  // empty draws every instance alike

    std::vector<MeshVertex> instancedVertices;
    std::vector<InstancedMeshVertex> instancedBufferData;
};
