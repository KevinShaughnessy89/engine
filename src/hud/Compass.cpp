#include "Compass.hpp"

#include <glm/gtc/constants.hpp>
#include <tracy/Tracy.hpp>

#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "environment/Lodge.hpp"
#include "rendering/CameraController.hpp"

void Compass::update() {
    ZoneScoped;
    const glm::vec3& forward = Registry.get<ViewState>(CameraController::activeCamera).forward;
    radians = std::atan2(forward.x, -forward.z);

    const float radius = 70.0f * uiScale();
    const float margin = 30.0f * uiScale();
    size = glm::vec2(radius * 2.0f);
    position = glm::vec2(ImGui::GetIO().DisplaySize.x - margin - radius, margin + radius);
}

void Compass::render() {
    ZoneScoped;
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

    if (Lodge::doorway()) {
        const glm::vec3& eye = Registry.get<ViewState>(CameraController::activeCamera).position;
        const glm::vec2 toLodge = Lodge::center - glm::vec2(eye.x, eye.z);
        const glm::vec2 at = position + direction(std::atan2(toLodge.x, -toLodge.y)) *
                                            (radius - 43.0f * scale);  // inside the letters
        const ImU32 amber = IM_COL32(255, 190, 70, 255);
        const float half = 6.0f * scale;
        drawList->AddTriangleFilled(ImVec2(at.x, at.y - 1.5f * half),
                                    ImVec2(at.x + 1.5f * half, at.y),
                                    ImVec2(at.x - 1.5f * half, at.y), amber);
        drawList->AddRectFilled(ImVec2(at.x - half, at.y), ImVec2(at.x + half, at.y + 1.3f * half),
                                amber);
        const std::string distance = std::to_string(std::lround(glm::length(toLodge))) + " m";
        drawText(position + glm::vec2(0.0f, radius + 16.0f * scale), 18.0f * scale,
                 distance.c_str());
    }

    // Fixed pointer marking the direction the camera faces.
    drawList->AddTriangleFilled(ImVec2(center.x, center.y - radius + 6.0f * scale),
                                ImVec2(center.x - 7.0f * scale, center.y - radius - 8.0f * scale),
                                ImVec2(center.x + 7.0f * scale, center.y - radius - 8.0f * scale),
                                hudBlue);
}
