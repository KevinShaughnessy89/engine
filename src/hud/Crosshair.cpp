#include "Crosshair.hpp"

#include <glm/gtc/constants.hpp>
#include <tracy/Tracy.hpp>

#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "rendering/CameraController.hpp"
#include "vehicle/VehicleManager.hpp"
#include "weapon/Weapon.hpp"

void Crosshair::update() {
    ZoneScoped;
    const ImVec2& display = ImGui::GetIO().DisplaySize;
    position = glm::vec2(display.x, display.y) * 0.5f;
    spread = Weapon::recoil * 10.0f * uiScale();
}

void Crosshair::render() {
    ZoneScoped;
    if (!CameraController::isFirstPerson() || Vehicles.isRiding()) return;

    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const float scale = uiScale();
    const ImVec2 center(position.x, position.y);
    const float ringRadius = 24.0f * scale + spread;
    const float tickInner = 8.0f * scale + spread;
    const float tickOuter = 15.0f * scale + spread;
    const float arcHalfAngle = glm::radians(28.0f);

    // Dark first, so the blue still reads against a bright sky.
    struct Stroke {
        ImU32 color;
        float thickness;
    };
    const Stroke strokes[] = {{IM_COL32(5, 15, 30, 130), 4.5f * scale},
                              {hudGlow, 7.0f * scale},
                              {hudBlue, 2.0f * scale}};

    for (const Stroke& stroke : strokes) {
        for (int i = 0; i < 4; ++i) {
            const float tickAngle = glm::half_pi<float>() * static_cast<float>(i);
            const glm::vec2 dir(std::cos(tickAngle), std::sin(tickAngle));
            const glm::vec2 inner = position + dir * tickInner;
            const glm::vec2 outer = position + dir * tickOuter;
            drawList->AddLine(ImVec2(inner.x, inner.y), ImVec2(outer.x, outer.y), stroke.color,
                              stroke.thickness);

            // The ring's arcs sit on the diagonals, leaving gaps in line with the ticks.
            const float arcAngle = tickAngle + glm::quarter_pi<float>();
            drawList->PathArcTo(center, ringRadius, arcAngle - arcHalfAngle,
                                arcAngle + arcHalfAngle, 16);
            drawList->PathStroke(stroke.color, 0, stroke.thickness);
        }
    }

    drawList->AddCircleFilled(center, 3.5f * scale, IM_COL32(5, 15, 30, 130), 16);
    drawList->AddCircleFilled(center, 2.0f * scale, hudBlue, 16);
}
