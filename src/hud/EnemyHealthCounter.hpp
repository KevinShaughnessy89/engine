#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"

// Floats each nearby enemy's health above its head.
class EnemyHealthCounter : public HUDElement {

    public:
        EnemyHealthCounter() : HUDElement("") {}

        static constexpr float maxDistance = 60.0f;  // m
        void update() override {}
        void render() override;

};
