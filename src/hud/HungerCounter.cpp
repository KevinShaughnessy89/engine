#include "HungerCounter.hpp"

#include <tracy/Tracy.hpp>

#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"

void HungerCounter::update() {
    ZoneScoped;
    const float margin = 40.0f * uiScale();
    position = glm::vec2(margin + 280.0f * uiScale(),
                         ImGui::GetIO().DisplaySize.y - margin - 28.0f * uiScale());
}

void HungerCounter::render() {
    ZoneScoped;
    if (!Vitals::hungerEnabled) return;

    const auto& vitals = Registry.get<Vitals>(CharacterController::activeCharacter);
    // Rounded down, so it only reads 100% once the player is starving.
    const std::string percent = std::to_string(static_cast<int>(vitals.hunger)) + "%";
    drawText(position, 56.0f * uiScale(), percent.c_str());
    drawText(position - glm::vec2(0.0f, 42.0f * uiScale()), 18.0f * uiScale(), "HUNGER");
}
