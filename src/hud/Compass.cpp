#include "core/PrecompiledHeader.hpp"
#include "Compass.hpp"

#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "rendering/CameraController.hpp"

#include <glm/gtc/constants.hpp>

void Compass::update() {
    const glm::vec3& forward = Registry.get<ViewState>(CameraController::activeCamera).forward;
    radians = std::atan2(forward.x, -forward.z);

    const float radius = 70.0f * uiScale();
    const float margin = 30.0f * uiScale();
    size = glm::vec2(radius * 2.0f);
    position = glm::vec2(ImGui::GetIO().DisplaySize.x - margin - radius, margin + radius);
}

void Compass::render() {
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const float scale = uiScale();
    const float radius = size.x * 0.5f;
    const ImVec2 center(position.x, position.y);

    // Screen-space direction for a world bearing; the current heading points up.
    const auto direction = [this](float bearing) {
        const float angle = bearing - radians;
        return glm::vec2(std::sin(angle), -std::cos(angle));
    };

    drawList->AddCircleFilled(center, radius, IM_COL32(5, 15, 30, 140), 64);
    drawList->AddCircle(center, radius, hudGlow, 64, 6.0f * scale);
    drawList->AddCircle(center, radius, hudBlue, 64, 2.0f * scale);

    for (int degrees = 0; degrees < 360; degrees += 15) {
        const glm::vec2 dir = direction(glm::radians(static_cast<float>(degrees)));
        const float length = (degrees % 45 == 0 ? 10.0f : 5.0f) * scale;
        const glm::vec2 outer = position + dir * radius;
        const glm::vec2 inner = position + dir * (radius - length);
        drawList->AddLine(ImVec2(inner.x, inner.y), ImVec2(outer.x, outer.y), hudBlue,
                          1.5f * scale);
    }

    const char* cardinals[] = {"N", "E", "S", "W"};
    for (int i = 0; i < 4; ++i) {
        const glm::vec2 dir = direction(glm::half_pi<float>() * static_cast<float>(i));
        drawText(position + dir * (radius - 24.0f * scale), 20.0f * scale, cardinals[i]);
    }

    // Fixed pointer marking the direction the camera faces.
    drawList->AddTriangleFilled(ImVec2(center.x, center.y - radius + 6.0f * scale),
                                ImVec2(center.x - 7.0f * scale, center.y - radius - 8.0f * scale),
                                ImVec2(center.x + 7.0f * scale, center.y - radius - 8.0f * scale),
                                hudBlue);
}
