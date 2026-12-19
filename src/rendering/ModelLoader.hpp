#pragma once

#include <string>

#include "Material.hpp"
#include "ModelType.hpp"
#include "character/AnimationRenderer.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "rendering/MeshStructs.hpp"
#include "rendering/RenderLayer.hpp"
#include "rendering/ShaderType.hpp"

class Model;
struct Renderable;
struct InstancedRenderable;
class InstancedModel;
class Texture;

struct AnimationSource {
    std::string name;
    std::string path;
    std::string clip;  // the one animation to take from the file; empty takes them all
};

struct ModelData {
    entt::entity entity;
    std::string name;
    GLuint shaderID;
    std::string path;
    ShaderType shaderType;
    RenderLayer renderLayer;
    ModelType modelType;
    bool mergeSiblings = false;
    bool flipUVs = true;
    // Places each node relative to its parents, for models built from nested parts.
    bool applyParentTransforms = false;
    // Nodes to load from a multi-model file, each as its own model in this order; empty loads all.
    std::vector<std::string> nodes;
    float forwardOffsetDegrees = 0.0f;
    std::vector<std::pair<std::string, std::string>> uniforms;
    std::vector<AnimationSource> animations;
};

class ModelLoader {
   public:
    ModelLoader();
    ~ModelLoader();

    void create(const std::string& name, ModelData& data);
    void loadScene(const std::string& path);
    Model* getModel(const std::string& name, int index = 0);
    InstancedModel* getInstancedModel(const std::string& name, int index = 0);
    void createModel(ModelData& data, std::unique_ptr<Model> modelPtr, const aiScene* scene,
                     aiNode* node);
    void createInstancedModel(ModelData& data, std::unique_ptr<InstancedModel> modelPtr,
                              const aiScene* scene, aiNode* node);
    void processAnimations(const ModelData& data);
    Renderable& getRenderable(const std::string& name, int index = 0);
    InstancedRenderable& getInstancedRenderable(const std::string& name, int index = 0);
    entt::entity getEntity(const std::string& name, int index = 0);
    void PrintScene(const aiScene* scene, bool detailed = true);
    void PrintNode(const aiScene* scene, const aiNode* node, int depth = 0, bool detailed = true);
    void PrintMeshSummary(const aiScene* scene, bool detailed = true);
    void PrintMaterialSummary(const aiScene* scene);
    void PrintSceneMetadata(const aiScene* scene);
    void PrintMetadataEntry(const aiMetadata* metadata, unsigned i);
    void PrintTextureTypes(const aiMaterial* material);

    std::vector<std::unique_ptr<Model>> models;
    std::vector<std::unique_ptr<InstancedModel>> instancedModels;
    std::unordered_map<std::string, std::vector<entt::entity>> entities;

   private:
    Assimp::Importer importer;
    std::unordered_map<unsigned int, size_t> materialCache;
    std::unordered_map<unsigned int, Texture*> embeddedTextures;
    // Roughness copy of each packed texture, shared by every mesh using it.
    std::unordered_map<Texture*, Texture*> roughnessAliases;

    std::vector<std::pair<std::string, std::string>> parseUniforms(const rapidjson::Value& value);

    void finalizeModelEntity(ModelData& data, std::unique_ptr<Model> modelPtr,
                             const aiScene* scene);
    void finalizeModelEntity(ModelData& data, std::unique_ptr<InstancedModel> modelPtr,
                             const aiScene* scene);

    void loadModel(Model* model);
    template <typename ModelT>
    void processNode(ModelT* model, aiNode* node, const aiScene* scene, bool applyParentTransforms,
                     const glm::mat4& parentTransform = glm::mat4(1.0f), int parentBoneID = -1);
    template <typename ModelT>
    void processMesh(ModelT* model, aiMesh* mesh, const aiScene* scene, const glm::mat4& transform,
                     int rigidBoneID);
    void createMesh(Model* model, std::vector<MeshVertex>& vertices,
                    std::vector<unsigned int>& indices, std::vector<Texture*>& textures,
                    std::string material, size_t materialIndex);
    void createMesh(InstancedModel* model, std::vector<MeshVertex>& vertices,
                    std::vector<unsigned int>& indices, std::vector<Texture*>& textures,
                    std::string material, size_t materialIndex);
    std::vector<Texture*> loadMaterialTextures(aiMaterial* mat, const aiScene* scene,
                                               aiTextureType type, const std::string& modelName);
    Material extractMaterial(aiMaterial* material);
    Texture* createTextureFromEmbedded(const aiTexture* tex, unsigned int index,
                                       const std::string& namePrefix);
    template <typename ModelT>
    size_t getOrCreateMaterialIndex(ModelT* model, aiMaterial* material,
                                    unsigned int sceneMaterialIndex);
};
