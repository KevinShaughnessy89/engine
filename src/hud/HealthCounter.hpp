#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// Shows the player's health in the bottom left corner.
class HealthCounter : public HUDElement {

    public:
        HealthCounter() : HUDElement("") {}

        void update() override;
        void render() override;

};
