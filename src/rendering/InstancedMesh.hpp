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
    // Uploads instancedBufferData to the GPU. Happens twice a frame: once with the shadow pass's
    // own list, then with the camera-culled list the occlusion and main passes share.
    void uploadInstanceData();
    // Draws every uploaded instance from firstInstance onwards.
    void render(ShaderProgram* shader, int firstFreeTextureId = 0, bool bindTextures = true,
                GLuint firstInstance = 0);

    GLuint instancedVBO = 0;
    GLuint instancedVAO = 0;
    int maxInstances = 100000;
    std::string material;
    bool hasNormalMap = false;
    bool hasAlphaMap = false;
    // Flat leaf cards shaped by the diffuse texture's alpha: seen from both sides, and opaque
    // wherever they aren't cut away.
    bool isAlphaCutout = false;

    std::vector<MeshVertex> instancedVertices;
    std::vector<InstancedMeshVertex> instancedBufferData;
};
