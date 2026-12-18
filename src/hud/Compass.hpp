#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

class Compass : public HUDElement {

    public:
        Compass() : HUDElement("") {}

        float radians = 0.0f;  // heading clockwise from north (-Z)
        void update() override;
        void render() override;

};
