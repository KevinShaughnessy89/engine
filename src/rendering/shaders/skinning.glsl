// Poses a vertex by its bones.

layout(std430, binding = 0) readonly buffer SkinBuffer {
    mat4 skinMatrices[];
};

layout(location = 5) in ivec4 boneIDs;
layout(location = 6) in vec4 boneWeights;

uniform int skinSlot;  // negative for models without a skeleton

const int MAX_BONES_PER_ENTITY = 100;

mat4 skinMatrix() {
    if (skinSlot < 0) return mat4(1.0);
    int first = skinSlot * MAX_BONES_PER_ENTITY;
    return boneWeights.x * skinMatrices[first + boneIDs.x] +
           boneWeights.y * skinMatrices[first + boneIDs.y] +
           boneWeights.z * skinMatrices[first + boneIDs.z] +
           boneWeights.w * skinMatrices[first + boneIDs.w];
}
