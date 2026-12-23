#pragma once
#include "core/KeyObserver.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "items/Inventory.hpp"

class Model;
class TrunkGrid;

// Loads items.json and recipes.json, runs campfires and the items lying in the world, and lets the
// player pick up, gather, craft and use things.
class ItemManager : public KeyObserver {
   public:
    static constexpr int pickupKey = GLFW_KEY_E;
    static constexpr int inventoryKey = GLFW_KEY_I;
    static constexpr float reach = 2.5f;             // m from the middle of the character's body
    static constexpr float campfireDistance = 1.8f;  // m in front of the character
    static constexpr float minViewCosine = 0.5f;     // how near the view's center an item must be
    static constexpr float gatherReach = 1.3f;       // m from the character to a trunk's surface
    static constexpr float gatherInterval = 0.35f;   // s between swings
    static constexpr int swingsPerLog = 3;
    static constexpr int logsPerTree = 4;
    static constexpr int sticksPerTree = 4;
    static constexpr int stonesPerBoulder = 5;

    void init();
    void update(float deltaTime);
    // Main thread only, with the physics clock stopped. The UID is from items.json.
    void spawn(const std::string& UID, const glm::vec3& position, int count = 1);
    // Eats food, lights a torch, or burns wood to light a campfire. Main thread only.
    void use(ItemStack& stack);
    // The item the pickup key would take now, or null.
    entt::entity getTarget() const { return target; }
    const std::vector<Recipe>& getRecipes() const { return recipes; }
    static bool canCraft(const Recipe& recipe);
    void craft(const Recipe& recipe);
    float getTorchTime() const { return torchTime; }
    // What the pickup key would do to the campfire, door, tree or boulder in reach; empty for nothing.
    const std::string& getPrompt() const { return prompt; }
    const glm::vec3& getPromptPosition() const { return promptPosition; }
    // The latest message for the player; empty once it has had its time.
    const std::string& getNotice() const { return notice; }

    void onKeyEvent(int key, int scancode, int action, int mods) override;
    void onContinuousInput(double deltaTime, const KeyHandling& keyHandler) override {}

   private:
    std::unordered_map<std::string, Item> items;
    Model* campfireModel = nullptr;
    entt::entity target = entt::null;
    entt::entity torchLight = entt::null;
    bool pickupRequested = false;

    std::vector<Recipe> recipes;
    float torchTime = 0.0f;  // s left on the lit torch
    std::string prompt;
    glm::vec3 promptPosition{0.0f};
    std::string notice;
    float noticeTime = 0.0f;  // s left to show it

    // What has been taken from one tree or boulder.
    struct Gathered {
        int swings = 0;  // toward the next log
        int logs = 0;
        int loose = 0;  // sticks or stones
    };
    std::unordered_map<uint64_t, Gathered> gathered;  // by species entity and instance
    std::shared_ptr<const TrunkGrid> gatheredGrid;    // the planting those belong to
    float untilNextSwing = 0.0f;

    void showNotice(const std::string& text);
};
