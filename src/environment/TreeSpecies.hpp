#pragma once

#include <glm/vec3.hpp>
#include <string>

class InstancedModel;

struct TreeSpecies {
    std::string modelName;     // entry in models.json
    int modelIndex = 0;        // which of that entry's models
    std::string imposterName;  // baked atlas file, without extension
    float weight = 1.0f;       // how often it's planted, relative to the other species
    float minScale = 0.8f;
    float maxScale = 1.2f;
    float sink = 0.5f;            // meters of its base hidden underground, at scale 1
    float drawDistance = 0.0f;    // ground cover only: nothing is drawn beyond it
    bool blocksMovement = false;  // ground cover only: trees measure their trunks instead
    bool liesAlongSlope = false;

    InstancedModel* model = nullptr;
    InstancedModel* closeUpModel = nullptr;  // has all its branches
    InstancedModel* imposterModel = nullptr;
    glm::vec3 trunkOffset{0.0f};  // model origin to the foot of the trunk
    float trunkRadius = 0.0f;
    float trunkHeight = 0.0f;
    glm::vec3 imposterCenterOffset{0.0f};  // model origin to the center its atlas was baked around
};
