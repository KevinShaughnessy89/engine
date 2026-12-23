#include "items/ItemManager.hpp"

#include <glm/gtc/random.hpp>

#include "audio/AudioController.hpp"
#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "collision/TrunkGrid.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/PointLightSource.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SpotLightSource.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Config.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/Lodge.hpp"
#include "environment/Weather.hpp"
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
#include "vehicle/VehicleManager.hpp"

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
        if (entry.HasMember("burnTime")) item.burnTime = entry["burnTime"].GetFloat();
        if (entry.HasMember("torchTime")) item.torchTime = entry["torchTime"].GetFloat();
        if (entry.HasMember("insulation")) item.insulation = entry["insulation"].GetFloat();
        if (entry.HasMember("chopsTrees")) item.chopsTrees = entry["chopsTrees"].GetBool();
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

    const std::string recipePath = Config::ProjectRootDir + Config::RecipePath;
    std::ifstream recipeFile(recipePath);
    std::string recipeText((std::istreambuf_iterator<char>(recipeFile)),
                           std::istreambuf_iterator<char>());
    rapidjson::Document recipeDoc;
    recipeDoc.Parse(recipeText.c_str(), recipeText.length());
    if (!recipeDoc.IsArray()) {
        std::cout << "[ItemManager] " << recipePath << " is missing or not a JSON array\n";
    } else {
        for (const auto& entry : recipeDoc.GetArray()) {
            Recipe recipe;
            auto result = items.find(entry["makes"].GetString());
            bool isComplete = result != items.end();
            if (isComplete) recipe.result = &result->second;
            if (entry.HasMember("count")) recipe.count = entry["count"].GetInt();
            const auto& from = entry["from"];
            for (auto it = from.MemberBegin(); it != from.MemberEnd(); ++it) {
                auto ingredient = items.find(it->name.GetString());
                if (ingredient == items.end()) {
                    isComplete = false;
                    break;
                }
                recipe.ingredients.push_back({&ingredient->second, it->value.GetInt()});
            }
            if (isComplete) {
                recipes.push_back(recipe);
            } else {
                std::cout << "[ItemManager] recipe for \"" << entry["makes"].GetString()
                          << "\" uses an unknown item; skipped\n";
            }
        }
    }

    torchLight = Registry.create();
    Registry.emplace<PointLightSource>(torchLight).enabled = false;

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

void ItemManager::showNotice(const std::string& text) {
    notice = text;
    noticeTime = 2.5f;
}

bool ItemManager::canCraft(const Recipe& recipe) {
    const auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
    return std::all_of(recipe.ingredients.begin(), recipe.ingredients.end(),
                       [&](const ItemStack& needed) {
                           return inventory.countOf(*needed.item) >= needed.count;
                       });
}

void ItemManager::craft(const Recipe& recipe) {
    if (Game::paused || !canCraft(recipe)) return;
    auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
    Inventory after = inventory;
    for (const ItemStack& needed : recipe.ingredients) after.remove(*needed.item, needed.count);
    if (after.add(*recipe.result, recipe.count) > 0) {
        showNotice("Inventory full");
        return;
    }
    inventory = after;
    AudioController::playSound("gravelStepRight", 0.5f, 1.3f);
}

void ItemManager::use(ItemStack& stack) {
    if (stack.count == 0 || Game::paused) return;

    if (stack.item->torchTime > 0.0f) {
        torchTime = stack.item->torchTime;
        if (--stack.count == 0) stack.item = nullptr;
        Game::showInventory = false;
        return;
    }

    if (stack.item->startsFires) {
        if (!campfireModel) return;
        auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
        float wood = 0.0f;
        for (const ItemStack& slot : inventory.slots) {
            if (slot.count > 0) wood += slot.count * slot.item->burnTime;
        }
        if (wood < Campfire::kindling) {
            showNotice("A fire needs more wood");
            return;
        }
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

        // The quickest-burning wood goes first, which saves the logs for later.
        Campfire fire;
        while (fire.fuel < Campfire::kindling) {
            const Item* quickest = nullptr;
            for (const ItemStack& slot : inventory.slots) {
                if (slot.count == 0 || slot.item->burnTime <= 0.0f) continue;
                if (!quickest || slot.item->burnTime < quickest->burnTime) quickest = slot.item;
            }
            fire.fuel += quickest->burnTime;
            inventory.remove(*quickest, 1);
        }

        // The physics thread reads the same component pools, so it can't run while they grow.
        if (Game::clock240) Game::clock240->stop();
        entt::entity entity = Registry.create();
        Registry.emplace<Position>(entity, position, position);
        Registry.emplace<Orientation>(entity);
        Registry.emplace<Renderable>(entity, campfireModel, Display.getModelShaderID(),
                                     RenderLayer::Objects, true);
        Registry.emplace<PointLightSource>(entity);
        Registry.emplace<Campfire>(entity, fire);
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
    if (key == pickupKey && !Game::paused && !Vehicles.isRiding()) pickupRequested = true;
}

void ItemManager::update(float deltaTime) {
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    const auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    const glm::vec3 bodyMiddle = body.position + CameraConstants::WORLD_UP_AXIS;
    // The free camera leaves the character behind, so it has nobody to pick things up with.
    const bool canPickUp =
        Registry.get<CameraState>(CameraController::activeCamera).cameraMode != CameraMode::FREE &&
        !Vehicles.isRiding();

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

    entt::entity targetCampfire = entt::null;
    bestCosine = minViewCosine;
    for (auto entity : Registry.view<Campfire>()) {
        auto& fire = Registry.get<Campfire>(entity);
        auto& position = Registry.get<Position>(entity);
        fire.age += deltaTime;
        if (!fire.isHearth) {
            fire.fuel = std::max(0.0f, fire.fuel - (1.0f + Weather::rain) * deltaTime);
        }
        const float strength = fire.strength();

        // Sines of unrelated speeds, so the flicker never visibly repeats.
        const float wave = (std::sin(fire.age * 9.1f) + std::sin(fire.age * 14.7f + 1.3f) +
                            std::sin(fire.age * 23.9f + 4.1f)) / 3.0f;
        const float intensity =
            strength * Campfire::lightIntensity * (1.0f - Campfire::flicker * (0.5f + 0.5f * wave));
        if (fire.isHearth) {
            auto& light = Registry.get<SpotLightSource>(entity);
            light.color = Campfire::lightColor;
            light.intensity = intensity;
        } else {
            const float melting = 0.015f * strength * deltaTime;
            fire.meltRadius = std::max(
                fire.meltRadius, std::min(fire.meltRadius + melting, Campfire::widestMelt));

            // Sampled every frame, since the ground can be regenerated.
            Chunks.sampleBakedHeight(position.current.x, position.current.z, position.current.y);
            position.previous = position.current;
            const glm::vec3 up = Chunks.sampleBakedNormal(position.current.x, position.current.z);
            const glm::vec3 right = glm::normalize(glm::cross(up, glm::vec3(0.0f, 0.0f, 1.0f)));
            Registry.get<Orientation>(entity).rotationMatrix =
                glm::mat3(right, up, glm::cross(right, up));

            auto& light = Registry.get<PointLightSource>(entity);
            light.position =
                position.current + CameraConstants::WORLD_UP_AXIS * Campfire::lightHeight;
            light.color = Campfire::lightColor;
            light.enabled = strength > 0.0f;
            light.intensity = intensity;
            light.range = Campfire::lightRange;
            light.sourceRadius = 0.5f;
        }

        if (!canPickUp || target != entt::null) continue;
        if (fire.isHearth && !Lodge::contains(bodyMiddle)) continue;  // not through the wall
        const glm::vec3 middle = position.current + CameraConstants::WORLD_UP_AXIS * 0.4f;
        if (glm::distance(middle, bodyMiddle) > reach) continue;
        const float cosine = glm::dot(view.forward, glm::normalize(middle - view.position));
        if (cosine < bestCosine) continue;
        bestCosine = cosine;
        targetCampfire = entity;
    }

    noticeTime -= deltaTime;
    if (noticeTime <= 0.0f) notice.clear();

    torchTime = std::max(0.0f, torchTime - deltaTime);
    auto& torch = Registry.get<PointLightSource>(torchLight);
    torch.enabled = torchTime > 0.0f;
    if (torch.enabled) {
        const glm::vec3 right = view.orientation * CameraConstants::WORLD_RIGHT_AXIS;
        const glm::vec3 ahead = glm::cross(CameraConstants::WORLD_UP_AXIS, right);
        torch.position =
            body.position + 1.7f * CameraConstants::WORLD_UP_AXIS + 0.4f * ahead + 0.35f * right;
        torch.color = Campfire::lightColor;
        // Flickers, and dies down over its last 20 s.
        torch.intensity = 7.0f * std::min(torchTime / 20.0f, 1.0f) *
                          (0.92f + 0.08f * std::sin(torchTime * 11.3f) * std::sin(torchTime * 7.1f));
        torch.range = 22.0f;
        torch.sourceRadius = 0.4f;
    }

    const bool wantsAction = pickupRequested;
    pickupRequested = false;
    untilNextSwing -= deltaTime;
    prompt.clear();
    auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);

    if (targetCampfire != entt::null) {
        auto& fire = Registry.get<Campfire>(targetCampfire);
        promptPosition = Registry.get<Position>(targetCampfire).current +
                         (fire.isHearth ? 0.3f : 1.1f) * CameraConstants::WORLD_UP_AXIS;
        ItemStack* raw = fire.fuel > 0.0f ? inventory.findCookable() : nullptr;
        if (raw) {
            prompt = "[E] Cook " + raw->item->name;
            if (!wantsAction) return;
            const Item* rawItem = raw->item;
            // The raw one leaves first, since the slot it empties may be the only room there is.
            if (--raw->count == 0) raw->item = nullptr;
            if (inventory.add(*rawItem->cooksInto, 1) > 0) inventory.add(*rawItem, 1);
            return;
        }
        ItemStack* wood = inventory.findFuel();
        if (!wood) {
            if (fire.fuel < 90.0f) prompt = "Needs wood";
            return;
        }
        if (fire.fuel + wood->item->burnTime > Campfire::maxFuel) return;
        prompt = (fire.fuel > 0.0f ? "[E] Add " : "[E] Relight with ") + wood->item->name;
        if (!wantsAction) return;
        fire.fuel += wood->item->burnTime;
        if (--wood->count == 0) wood->item = nullptr;
        return;
    }

    if (const glm::vec3* doorway = Lodge::doorway();
        doorway && target == entt::null && canPickUp &&
        glm::distance(*doorway, bodyMiddle) < reach &&
        glm::dot(view.forward, glm::normalize(*doorway - view.position)) > minViewCosine) {
        promptPosition = *doorway;
        prompt = Lodge::isDoorOpen() ? "[E] Close" : "[E] Open";
        if (wantsAction) Lodge::toggleDoor(body.position);
        return;
    }

    const std::shared_ptr<const TrunkGrid> grid = TrunkGrid::current();
    const glm::vec2 facing(view.forward.x, view.forward.z);
    if (target == entt::null && canPickUp && grid && glm::length(facing) > 0.1f) {
        if (grid != gatheredGrid) {
            gathered.clear();  // replanting numbers the trees afresh
            gatheredGrid = grid;
        }
        const auto& trees = ModelRegistry.entities["tree"];
        const auto& boulders = ModelRegistry.entities["boulder"];
        Trunk nearest;
        bool isTree = false;
        float bestFacing = 0.7f;
        for (const Trunk& trunk : grid->findNear(body.position, gatherReach)) {
            const bool tree = std::find(trees.begin(), trees.end(), trunk.tree) != trees.end();
            if (!tree && std::find(boulders.begin(), boulders.end(), trunk.tree) == boulders.end())
                continue;
            const glm::vec2 offset(trunk.base.x - body.position.x, trunk.base.z - body.position.z);
            if (glm::length(offset) < 0.01f) continue;
            const float cosine = glm::dot(glm::normalize(facing), glm::normalize(offset));
            if (cosine <= bestFacing) continue;
            bestFacing = cosine;
            nearest = trunk;
            isTree = tree;
        }
        if (nearest.tree == entt::null) return;

        Gathered taken;
        const uint64_t key = (static_cast<uint64_t>(entt::to_integral(nearest.tree)) << 32) |
                             nearest.instance;
        if (auto found = gathered.find(key); found != gathered.end()) taken = found->second;
        const bool hasAxe =
            std::any_of(inventory.slots.begin(), inventory.slots.end(), [](const ItemStack& slot) {
                return slot.count > 0 && slot.item->chopsTrees;
            });
        const bool hasLogs = isTree && taken.logs < logsPerTree;
        const bool chops = hasLogs && hasAxe;
        const bool hasLoose = taken.loose < (isTree ? sticksPerTree : stonesPerBoulder);
        const glm::vec2 toPlayer = glm::normalize(glm::vec2(body.position.x - nearest.base.x,
                                                            body.position.z - nearest.base.z));
        promptPosition =
            glm::vec3(nearest.base.x + nearest.radius * toPlayer.x, body.position.y + 1.3f,
                      nearest.base.z + nearest.radius * toPlayer.y);
        if (!chops && !hasLoose) {
            prompt = hasLogs ? "Needs an axe" : "Nothing left";
            return;
        }
        prompt = chops ? "[E] Chop wood" : isTree ? "[E] Gather sticks" : "[E] Gather stone";
        if (!wantsAction || untilNextSwing > 0.0f) return;

        auto found = items.find(chops ? "Log" : isTree ? "Stick" : "Stone");
        if (found == items.end()) return;
        if (!inventory.hasRoomFor(found->second)) {
            showNotice("Inventory full");
            return;
        }
        untilNextSwing = gatherInterval;
        const float pitch = glm::linearRand(0.9f, 1.1f);
        if (isTree && !chops) {
            AudioController::playSound("grassStepLeft", 0.8f, 1.2f * pitch);
        } else {
            AudioController::playSound("gravelStepLeft", 0.9f, (chops ? 0.55f : 0.8f) * pitch);
        }
        if (chops && ++taken.swings < swingsPerLog) {
            gathered[key] = taken;
            return;
        }
        taken.swings = 0;
        (chops ? taken.logs : taken.loose)++;
        gathered[key] = taken;
        inventory.add(found->second, 1);
        showNotice("+1 " + found->second.name);
        return;
    }
    if (!wantsAction) return;
    if (target == entt::null) return;

    auto& pickup = Registry.get<ItemPickup>(target);
    pickup.count = inventory.add(*pickup.item, pickup.count);
    if (pickup.count > 0) return;

    // The physics thread reads the same component pools, so it can't run while entities go away.
    if (Game::clock240) Game::clock240->stop();
    Registry.destroy(target);
    target = entt::null;
    if (Game::clock240 && !Game::paused) Game::clock240->start();
}
