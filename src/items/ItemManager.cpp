#include "items/ItemManager.hpp"

#include <glm/gtc/random.hpp>

#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/PointLightSource.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Config.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "environment/ChunkManager.hpp"
#include "imgui.h"
#include "items/Campfire.hpp"
#include "items/Inventory.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/Model.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/TextureManager.hpp"

void ItemManager::init() {
    Registry.emplace<Inventory>(CharacterController::activeCharacter);

    const std::string path = Config::ProjectRootDir + Config::ItemPath;
    std::ifstream file(path);
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    rapidjson::Document doc;
    doc.Parse(content.c_str(), content.length());
    if (!doc.IsArray()) {
        std::cout << "[ItemManager] " << path << " is missing or not a JSON array\n";
        return;
    }

    std::set<std::string> usedModels;
    for (const auto& entry : doc.GetArray()) {
        const std::string modelName = entry["model"].GetString();
        const auto& loaded = ModelRegistry.entities[modelName];
        if (loaded.empty()) {
            std::cout << "[ItemManager] model \"" << modelName
                      << "\" is not loaded; item skipped\n";
            continue;
        }
        usedModels.insert(modelName);

        Item item;
        item.UID = entry["UID"].GetString();
        item.name = entry["name"].GetString();
        item.maxStack = entry["maxStack"].GetInt();
        if (entry.HasMember("hungerRestored")) {
            item.hungerRestored = entry["hungerRestored"].GetFloat();
        }
        if (entry.HasMember("startsFires")) item.startsFires = entry["startsFires"].GetBool();
        item.model = Registry.get<Renderable>(loaded.front()).model;
        item.icon = Textures.getTexture(entry["icon"].GetString());
        // ImGui draws straight to the screen without encoding, so the icon must not be decoded.
        if (item.icon) item.icon->readAsData();
        items[item.UID] = item;
    }

    auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
    for (const auto& entry : doc.GetArray()) {
        auto item = items.find(entry["UID"].GetString());
        if (item == items.end()) continue;
        if (entry.HasMember("cooksInto")) {
            auto cooked = items.find(entry["cooksInto"].GetString());
            if (cooked != items.end()) item->second.cooksInto = &cooked->second;
        }
        if (entry.HasMember("startingCount")) {
            inventory.add(item->second, entry["startingCount"].GetInt());
        }
    }

    const auto& campfires = ModelRegistry.entities["Campfire"];
    if (campfires.empty()) {
        std::cout << "[ItemManager] no \"Campfire\" model loaded; fires can't be lit\n";
    } else {
        campfireModel = Registry.get<Renderable>(campfires.front()).model;
        usedModels.insert("Campfire");
    }

    // The loaded entities only supplied their models, and would otherwise draw at the origin.
    for (const std::string& modelName : usedModels) {
        for (entt::entity entity : ModelRegistry.entities[modelName]) Registry.destroy(entity);
        ModelRegistry.entities[modelName].clear();
    }
}

void ItemManager::spawn(const std::string& UID, const glm::vec3& position, int count) {
    auto found = items.find(UID);
    if (found == items.end()) {
        std::cout << "[ItemManager] no item with UID \"" << UID << "\"\n";
        return;
    }

    ItemPickup pickup;
    pickup.item = &found->second;
    pickup.count = count;
    const glm::vec2 toss = glm::circularRand(1.0f);
    pickup.velocity = glm::vec3(toss.x, 3.5f, toss.y);
    pickup.yaw = glm::linearRand(0.0f, glm::two_pi<float>());
    pickup.spin = glm::linearRand(-8.0f, 8.0f);

    entt::entity entity = Registry.create();
    Registry.emplace<Position>(entity, position, position);
    Registry.emplace<Orientation>(entity);
    Registry.emplace<Renderable>(entity, found->second.model, Display.getModelShaderID(),
                                 RenderLayer::Objects, true);
    Registry.emplace<ItemPickup>(entity, pickup);
}

void ItemManager::use(ItemStack& stack) {
    if (stack.count == 0 || Game::paused) return;

    if (stack.item->startsFires) {
        if (!campfireModel) return;
        const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
        const auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
        // Built from the view's right, which stays level even when looking straight down.
        const glm::vec3 ahead = glm::cross(CameraConstants::WORLD_UP_AXIS,
                                           view.orientation * CameraConstants::WORLD_RIGHT_AXIS);
        glm::vec3 position = body.position + ahead * campfireDistance;
        float groundHeight;
        if (!Chunks.sampleBakedHeight(position.x, position.z, groundHeight)) return;
        if (groundHeight < DebugState::seaLevel) return;  // no fires under water
        position.y = groundHeight;

        // The physics thread reads the same component pools, so it can't run while they grow.
        if (Game::clock240) Game::clock240->stop();
        entt::entity entity = Registry.create();
        Registry.emplace<Position>(entity, position, position);
        Registry.emplace<Orientation>(entity);
        Registry.emplace<Renderable>(entity, campfireModel, Display.getModelShaderID(),
                                     RenderLayer::Objects, true);
        Registry.emplace<PointLightSource>(entity);
        Registry.emplace<Campfire>(entity);
        if (Game::clock240) Game::clock240->start();
        Game::showInventory = false;  // it would hide the new fire
        return;
    }

    if (stack.item->hungerRestored > 0.0f && Vitals::hungerEnabled) {
        auto& vitals = Registry.get<Vitals>(CharacterController::activeCharacter);
        vitals.hunger = std::max(0.0f, vitals.hunger - stack.item->hungerRestored);
        if (--stack.count == 0) stack.item = nullptr;
    }
}

void ItemManager::onKeyEvent(int key, int scancode, int action, int mods) {
    if (action != GLFW_PRESS || Game::state != GameState::RUNNING) return;
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    if (key == inventoryKey) Game::showInventory = !Game::showInventory;
    if (key == pickupKey && !Game::paused) pickupRequested = true;
}

void ItemManager::update(float deltaTime) {
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    const auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    const glm::vec3 bodyMiddle = body.position + CameraConstants::WORLD_UP_AXIS;
    // The free camera leaves the character behind, so it has nobody to pick things up with.
    const bool canPickUp =
        Registry.get<CameraState>(CameraController::activeCamera).cameraMode != CameraMode::FREE;

    target = entt::null;
    float bestCosine = minViewCosine;
    for (auto entity : Registry.view<ItemPickup>()) {
        auto& pickup = Registry.get<ItemPickup>(entity);
        auto& position = Registry.get<Position>(entity);
        position.previous = position.current;

        glm::vec3 next = position.current;
        if (!pickup.landed) {
            pickup.velocity.y += CameraConstants::gravity * deltaTime;
            pickup.yaw += pickup.spin * deltaTime;
            next += pickup.velocity * deltaTime;
        }
        // Sampled even after landing, since the ground can be regenerated.
        float groundHeight;
        if (Chunks.sampleBakedHeight(next.x, next.z, groundHeight)) {
            pickup.landed = pickup.landed || next.y <= groundHeight;
            if (pickup.landed) next.y = groundHeight;
            position.current = next;
        }

        // Lies flat against the slope under it.
        const glm::vec3 up = Chunks.sampleBakedNormal(next.x, next.z);
        const glm::vec3 right = glm::normalize(
            glm::cross(up, glm::vec3(std::sin(pickup.yaw), 0.0f, std::cos(pickup.yaw))));
        Registry.get<Orientation>(entity).rotationMatrix =
            glm::mat3(right, up, glm::cross(right, up));

        if (!canPickUp || glm::distance(position.current, bodyMiddle) > reach) continue;
        const float cosine =
            glm::dot(view.forward, glm::normalize(position.current - view.position));
        if (cosine < bestCosine) continue;
        bestCosine = cosine;
        target = entity;
    }

    targetCampfire = entt::null;
    bestCosine = minViewCosine;
    for (auto entity : Registry.view<Campfire>()) {
        auto& fire = Registry.get<Campfire>(entity);
        auto& position = Registry.get<Position>(entity);
        auto& light = Registry.get<PointLightSource>(entity);
        fire.age += deltaTime;

        // Sampled every frame, since the ground can be regenerated.
        Chunks.sampleBakedHeight(position.current.x, position.current.z, position.current.y);
        position.previous = position.current;
        const glm::vec3 up = Chunks.sampleBakedNormal(position.current.x, position.current.z);
        const glm::vec3 right = glm::normalize(glm::cross(up, glm::vec3(0.0f, 0.0f, 1.0f)));
        Registry.get<Orientation>(entity).rotationMatrix =
            glm::mat3(right, up, glm::cross(right, up));

        // Sines of unrelated speeds, so the flicker never visibly repeats.
        const float wave = (std::sin(fire.age * 9.1f) + std::sin(fire.age * 14.7f + 1.3f) +
                            std::sin(fire.age * 23.9f + 4.1f)) / 3.0f;
        light.position = position.current + CameraConstants::WORLD_UP_AXIS * Campfire::lightHeight;
        light.color = Campfire::lightColor;
        light.intensity =
            Campfire::lightIntensity * (1.0f - Campfire::flicker * (0.5f + 0.5f * wave));
        light.range = Campfire::lightRange;
        light.sourceRadius = 0.5f;

        if (!canPickUp || target != entt::null) continue;
        const glm::vec3 middle = position.current + CameraConstants::WORLD_UP_AXIS * 0.4f;
        if (glm::distance(middle, bodyMiddle) > reach) continue;
        const float cosine = glm::dot(view.forward, glm::normalize(middle - view.position));
        if (cosine < bestCosine) continue;
        bestCosine = cosine;
        targetCampfire = entity;
    }

    if (!pickupRequested) return;
    pickupRequested = false;

    if (targetCampfire != entt::null) {
        auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
        ItemStack* raw = inventory.findCookable();
        if (!raw) return;
        const Item* rawItem = raw->item;
        // The raw one leaves first, since the slot it empties may be the only room there is.
        if (--raw->count == 0) raw->item = nullptr;
        if (inventory.add(*rawItem->cooksInto, 1) > 0) inventory.add(*rawItem, 1);
        return;
    }
    if (target == entt::null) return;

    auto& pickup = Registry.get<ItemPickup>(target);
    auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
    pickup.count = inventory.add(*pickup.item, pickup.count);
    if (pickup.count > 0) return;

    // The physics thread reads the same component pools, so it can't run while entities go away.
    if (Game::clock240) Game::clock240->stop();
    Registry.destroy(target);
    target = entt::null;
    if (Game::clock240 && !Game::paused) Game::clock240->start();
}
