#pragma once
#include "core/PrecompiledHeader.hpp"

#include <imgui.h>

class Texture;

class HUDElement {

    public:
        HUDElement(const std::string& xmlData);
        ~HUDElement() = default;

        // data members
        std::string id;
        glm::vec2 position{0.0f};
        glm::vec2 size{0.0f};  // UVector2 for size as it can handle different types of measurements
        bool visible = true;
        std::string type;
        std::map<std::string, std::string> properties;
        Texture* texture = nullptr;
        ImFont* font = nullptr;

        // functions
        void parseXML();
        virtual void update() = 0;
        virtual void render() = 0;
        void setSize(glm::vec2 size) { this->size = size; }
        void setPosition(glm::vec2 position) { this->position = position; }
        void setVisibility(bool visibility) { this->visible = visibility; }

    protected:
        static constexpr ImU32 hudBlue = IM_COL32(70, 195, 255, 255);
        static constexpr ImU32 hudGlow = IM_COL32(0, 120, 255, 60);

        // HUD sizes are authored at 1080p and scaled with the window height.
        static float uiScale() { return ImGui::GetIO().DisplaySize.y / 1080.0f; }

        void drawText(glm::vec2 center, float fontSize, const char* text) const;
};
