#pragma once

#include "UniformData.hpp"
#include "components/rendering/ChunkRenderable.hpp"
#include "components/rendering/InstancedRenderable.hpp"
#include "components/rendering/Renderable.hpp"
#include "entt-main/src/entt/entity/fwd.hpp"

class ShaderProgram;
class Mesh;
class InstancedMesh;

namespace UniformUpdater {
inline int firstFreeTextureID = 0;

void updateUniforms(ShaderProgram* shader, entt::entity entity);
void updateTextureUniform(ShaderProgram* shader, entt::entity entity);
void updateNormalMapUniform(ShaderProgram* shader, InstancedMesh& mesh);
void updateAlphaMapUniform(ShaderProgram* shader, InstancedMesh& mesh);
void updateAlphaCutoutUniform(ShaderProgram* shader, InstancedMesh& mesh);
// maxShare caps how many of its leaves a tree shows, however near it is.
void updateLeafThinningUniforms(ShaderProgram* shader, InstancedMesh& mesh, float maxShare = 1.0f);
void updateNormalMapUniform(ShaderProgram* shader, Mesh& mesh);
void updateSpecularMapUniform(ShaderProgram* shader, Mesh& mesh);
void updateEmissiveMapUniform(ShaderProgram* shader, Mesh& mesh);
void updateMaterialUniforms(ShaderProgram* shader, Mesh& mesh);
glm::mat4 calculateModelMatrix(entt::entity entity);

void updateUniform(const UniformData& uniform, ShaderProgram* shader);
void updateUBO(GLuint ubo, const void* data, size_t size);
}  // namespace UniformUpdater
