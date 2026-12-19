#include "core/PrecompiledHeader.hpp"
#include "HealthCounter.hpp"

#include "character/CharacterController.hpp"
#include "character/Vitals.hpp"
#include "core/Core.hpp"

void HealthCounter::update() {
    const float margin = 40.0f * uiScale();
    position = glm::vec2(margin + 60.0f * uiScale(),
                         ImGui::GetIO().DisplaySize.y - margin - 28.0f * uiScale());
}

void HealthCounter::render() {
    const auto& vitals = Registry.get<Vitals>(CharacterController::activeCharacter);
    const int health = static_cast<int>(std::ceil(vitals.health));
    drawText(position, 56.0f * uiScale(), std::to_string(health).c_str());
}
