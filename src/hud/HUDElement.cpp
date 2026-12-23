#include "HUDElement.hpp"

#include <tracy/Tracy.hpp>

#include "core/PrecompiledHeader.hpp"
#include "rendering/Texture.hpp"

HUDElement::HUDElement(const std::string& xmlData) {}

void HUDElement::parseXML() {

}

void HUDElement::drawText(glm::vec2 center, float fontSize, const char* text) const {
    ZoneScoped;
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const ImVec2 extent = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
    const ImVec2 origin(center.x - extent.x * 0.5f, center.y - extent.y * 0.5f);

    const float spread = fontSize * 0.05f;
    for (const glm::vec2 offset : {glm::vec2(-1, 0), glm::vec2(1, 0), glm::vec2(0, -1), glm::vec2(0, 1)}) {
        drawList->AddText(font, fontSize,
                          ImVec2(origin.x + offset.x * spread, origin.y + offset.y * spread),
                          hudGlow, text);
    }
    drawList->AddText(font, fontSize, origin, hudBlue, text);
}
