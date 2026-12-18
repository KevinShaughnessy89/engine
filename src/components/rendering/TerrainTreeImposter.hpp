#pragma once

// Sidecar for the InstancedRenderable on the same entity -- carries the one piece of data that's
// specific to imposters and meaningless for every other instanced model.
#include <limits>

#include "entt-main/src/entt/entt.hpp"

struct TerrainTreeImposter {
    int gridRes = 8;
    int type = std::numeric_limits<int>::max();
    entt::entity tree = entt::null;  // the full tree species, whose instances these mirror
};
