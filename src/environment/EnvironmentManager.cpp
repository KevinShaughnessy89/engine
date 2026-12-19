#include "EnvironmentManager.hpp"

#include <memory>
#include <tracy/Tracy.hpp>

#include "components/environment/SkyState.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SunState.hpp"
#include "core/Config.hpp"
#include "core/Core.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/ModelLoader.hpp"

EnvironmentManager::EnvironmentManager() {
}

EnvironmentManager::~EnvironmentManager() {
}

void EnvironmentManager::init() {
    if (!ModelRegistry.entities["sun"].empty()) {
        Registry.emplace<SunState>(ModelRegistry.getEntity("sun"));
    }
    if (!ModelRegistry.entities["skybox"].empty()) {
        Registry.emplace<SkyState>(ModelRegistry.getEntity("skybox"));
    }

    Chunks.genPipeline.terrainAssetFactory.bakeTreeImposters();
}

void EnvironmentManager::update(double deltaTime) {
    ZoneScoped;
    Weather::update(static_cast<float>(deltaTime));
    SnowTrail::update(static_cast<float>(deltaTime));
}