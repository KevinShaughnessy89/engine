#pragma once

class InstancedModel;

// Lets an instanced model cast its distant shadows as a flat quad instead of its full geometry.
struct ShadowImposter {
    InstancedModel* quad = nullptr;  // textured with the baked view atlas
    glm::vec3 centerOffset{0.0f};    // model origin to the center the atlas was baked around
    float boundingRadius = 0.0f;
    int gridRes = 8;  // atlas is gridRes x gridRes views
};
