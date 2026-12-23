#pragma once
#include "core/PrecompiledHeader.hpp"

class Model;
class Texture;

// One kind of item, from items.json. ItemManager keeps these for the whole run.
struct Item {
    std::string UID;
    std::string name;  // shown to the player
    Model* model = nullptr;
    Texture* icon = nullptr;
    int maxStack = 1;
    bool startsFires = false;         // using it lights a campfire
    const Item* cooksInto = nullptr;  // what a campfire turns it into; null can't be cooked
    float hungerRestored = 0.0f;  // percentage points eating one takes off; 0 is not food
    float burnTime = 0.0f;        // s one keeps a campfire going; 0 is not fuel
    float torchTime = 0.0f;       // s it gives light once used; 0 is not a torch
    float insulation = 0.0f;      // clo it adds while carried
    bool chopsTrees = false;
};

// An item lying in the world, as a component.
struct ItemPickup {
    const Item* item = nullptr;
    int count = 1;
    glm::vec3 velocity{0.0f};  // while it's still in the air
    float yaw = 0.0f;
    float spin = 0.0f;  // rad/s, while it's still in the air
    bool landed = false;
};
