#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// The player's inventory as a grid of slots, shown while Game::showInventory is set.
class InventoryPanel : public HUDElement {

    public:
        InventoryPanel() : HUDElement("") {}

        void update() override;
        void render() override;

};
