#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// Draws a box of lines around each nearby item, brighter and named on the one in reach.
class PickupHighlight : public HUDElement {

    public:
        PickupHighlight() : HUDElement("") {}

        static constexpr float maxDistance = 20.0f;  // m
        static constexpr float padding = 0.04f;      // m between the item and its box
        void update() override {}
        void render() override;

};
