#pragma once
#include "core/PrecompiledHeader.hpp"

#include "HUDElement.hpp"
#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "core/Core.hpp"

// Shows the player's body warmth to the right of the hunger, hidden while the cold is disabled.
class WarmthCounter : public HUDElement {

    public:
        WarmthCounter() : HUDElement("") {}

        void update() override {
            const float margin = 40.0f * uiScale();
            position = glm::vec2(margin + 500.0f * uiScale(),
                                 ImGui::GetIO().DisplaySize.y - margin - 28.0f * uiScale());
        }

        void render() override {
            if (!Vitals::coldEnabled) return;
            const auto& vitals = Registry.get<Vitals>(CharacterController::activeCharacter);
            const std::string percent =
                std::to_string(static_cast<int>(std::ceil(vitals.warmth()))) + "%";
            drawText(position, 56.0f * uiScale(), percent.c_str());
            drawText(position - glm::vec2(0.0f, 42.0f * uiScale()), 18.0f * uiScale(),
                     vitals.soaked > 0.3f ? "WARMTH (WET)" : "WARMTH");
        }

};
