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
                GLuint instanceCount = std::numeric_limits<GLuint>::max());

    GLuint instancedVBO = 0;
    GLuint instancedVAO = 0;
    size_t instanceCapacity = 1024;  // grows to fit what's uploaded
    std::string material;
    bool hasNormalMap = false;
    bool hasAlphaMap = false;
    // Flat leaf cards shaped by the diffuse texture's alpha: seen from both sides, and opaque
    // wherever they aren't cut away.
    bool isAlphaCutout = false;

    std::vector<MeshVertex> instancedVertices;
    std::vector<InstancedMeshVertex> instancedBufferData;
};
