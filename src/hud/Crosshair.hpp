#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// First-person aiming reticle: a broken ring and inner ticks that spread as the gun recoils.
class Crosshair : public HUDElement {

    public:
        Crosshair() : HUDElement("") {}

        float spread = 0.0f;  // pixels the ring and ticks are pushed out from rest
        void update() override;
        void render() override;

};
