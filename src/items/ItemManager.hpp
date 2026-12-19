#pragma once
#include "core/KeyObserver.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "items/Item.hpp"

class Model;
struct ItemStack;

// Loads the items in items.json, runs the ones lying in the world and lets the player pick them up.
class ItemManager : public KeyObserver {
   public:
    static constexpr int pickupKey = GLFW_KEY_E;
    static constexpr int inventoryKey = GLFW_KEY_I;
    static constexpr float reach = 2.5f;             // m from the middle of the character's body
    static constexpr float campfireDistance = 1.8f;  // m in front of the character
    static constexpr float minViewCosine = 0.5f;     // how near the view's center an item must be

    void init();
    void update(float deltaTime);
    // Main thread only, with the physics clock stopped. The UID is from items.json.
    void spawn(const std::string& UID, const glm::vec3& position, int count = 1);
    // Eats food or lights a campfire with a fire starter. Main thread only.
    void use(ItemStack& stack);
    // The item the pickup key would take now, or null.
    entt::entity getTarget() const { return target; }
    // The campfire the pickup key would cook on now, or null. An item in reach comes first.
    entt::entity getTargetCampfire() const { return targetCampfire; }

    void onKeyEvent(int key, int scancode, int action, int mods) override;
    void onContinuousInput(double deltaTime, const KeyHandling& keyHandler) override {}

   private:
    std::unordered_map<std::string, Item> items;
    Model* campfireModel = nullptr;
    entt::entity target = entt::null;
    entt::entity targetCampfire = entt::null;
    bool pickupRequested = false;
};
