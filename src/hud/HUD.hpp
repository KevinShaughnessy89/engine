#pragma once
#include "core/PrecompiledHeader.hpp"

#include "Compass.hpp"

class HealthCounter : public HUDElement {

    public:
        HealthCounter() : HUDElement("") {}

        int health = 100;
        void update() override {
            const float margin = 40.0f * uiScale();
            position = glm::vec2(margin + 60.0f * uiScale(),
                                 ImGui::GetIO().DisplaySize.y - margin - 28.0f * uiScale());
        }
        void render() override {
            drawText(position, 56.0f * uiScale(), std::to_string(health).c_str());
        }

};

class HUD {

    public:
        // Call after the ImGui context and default font exist, so this font doesn't become default.
        void init() {
            ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(
                "C:/dev/Projects/engine/assets/gui/Orbitron.ttf", 56.0f);
            compass.font = font;
            healthCounter.font = font;
        }

        void render() {
            for (HUDElement* element : {static_cast<HUDElement*>(&compass),
                                        static_cast<HUDElement*>(&healthCounter)}) {
                if (!element->visible) continue;
                element->update();
                element->render();
            }
        }

    private:
        Compass compass;
        HealthCounter healthCounter;
};
