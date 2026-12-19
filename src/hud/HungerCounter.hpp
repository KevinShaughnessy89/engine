#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// Shows the player's hunger to the right of the health, hidden while hunger is disabled.
class HungerCounter : public HUDElement {

    public:
        HungerCounter() : HUDElement("") {}

        void update() override;
        void render() override;

};
