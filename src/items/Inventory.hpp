#pragma once
#include <array>

#include "core/PrecompiledHeader.hpp"
#include "items/Item.hpp"

struct ItemStack {
    const Item* item = nullptr;
    int count = 0;
};

// From recipes.json. Every ingredient is used up.
struct Recipe {
    const Item* result = nullptr;
    int count = 1;
    std::vector<ItemStack> ingredients;
};

// What an entity carries, as a component.
struct Inventory {
    static constexpr int columns = 6;
    static constexpr int rows = 4;

    std::array<ItemStack, columns * rows> slots;

    bool hasRoomFor(const Item& item) const {
        return std::any_of(slots.begin(), slots.end(), [&](const ItemStack& slot) {
            return slot.count == 0 || (slot.item == &item && slot.count < item.maxStack);
        });
    }

    // The first stack a campfire can cook, or null.
    ItemStack* findCookable() {
        for (ItemStack& slot : slots) {
            if (slot.count > 0 && slot.item->cooksInto) return &slot;
        }
        return nullptr;
    }

    // The stack whose item burns longest, or null.
    ItemStack* findFuel() {
        ItemStack* best = nullptr;
        for (ItemStack& slot : slots) {
            if (slot.count == 0 || slot.item->burnTime <= 0.0f) continue;
            if (!best || slot.item->burnTime > best->item->burnTime) best = &slot;
        }
        return best;
    }

    int countOf(const Item& item) const {
        int count = 0;
        for (const ItemStack& slot : slots) {
            if (slot.count > 0 && slot.item == &item) count += slot.count;
        }
        return count;
    }

    void remove(const Item& item, int count) {
        for (ItemStack& slot : slots) {
            if (slot.count == 0 || slot.item != &item) continue;
            const int taken = std::min(count, slot.count);
            count -= taken;
            slot.count -= taken;
            if (slot.count == 0) slot.item = nullptr;
        }
    }

    // Tops up stacks of the same item before starting new ones; returns how many didn't fit.
    int add(const Item& item, int count) {
        for (bool startNewStacks : {false, true}) {
            for (ItemStack& slot : slots) {
                if (count == 0) return 0;
                const bool isEmpty = slot.count == 0;
                if (isEmpty != startNewStacks || (!isEmpty && slot.item != &item)) continue;
                int moved = std::min(count, item.maxStack - slot.count);
                slot.item = &item;
                slot.count += moved;
                count -= moved;
            }
        }
        return count;
    }
};
