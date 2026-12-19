// Poses a vertex by its bones.

layout(std430, binding = 0) readonly buffer SkinBuffer {
    mat4 skinMatrices[];
};

layout(location = 5) in ivec4 boneIDs;
layout(location = 6) in vec4 boneWeights;

uniform int skinSlot;  // index of this entity's first matrix, negative without a skeleton

mat4 skinMatrix() {
    if (skinSlot < 0) return mat4(1.0);
    return boneWeights.x * skinMatrices[skinSlot + boneIDs.x] +
           boneWeights.y * skinMatrices[skinSlot + boneIDs.y] +
           boneWeights.z * skinMatrices[skinSlot + boneIDs.z] +
           boneWeights.w * skinMatrices[skinSlot + boneIDs.w];
}
