#pragma once
#include "core/PrecompiledHeader.hpp"

#include "Compass.hpp"
#include "Crosshair.hpp"
#include "EnemyHealthCounter.hpp"
#include "HealthCounter.hpp"
#include "HungerCounter.hpp"
#include "InventoryPanel.hpp"
#include "PickupHighlight.hpp"
#include "WarmthCounter.hpp"

class HUD {

    public:
        // Call after the ImGui context and default font exist, so this font doesn't become default.
        void init() {
            ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(
                "C:/dev/Projects/engine/assets/gui/Orbitron.ttf", 56.0f);
            compass.font = font;
            healthCounter.font = font;
            hungerCounter.font = font;
            warmthCounter.font = font;
            enemyHealthCounter.font = font;
            pickupHighlight.font = font;
            inventoryPanel.font = font;
        }

        void render() {
            for (HUDElement* element : {static_cast<HUDElement*>(&compass),
                                        static_cast<HUDElement*>(&healthCounter),
                                        static_cast<HUDElement*>(&hungerCounter),
                                        static_cast<HUDElement*>(&warmthCounter),
                                        static_cast<HUDElement*>(&enemyHealthCounter),
                                        static_cast<HUDElement*>(&pickupHighlight),
                                        static_cast<HUDElement*>(&crosshair),
                                        static_cast<HUDElement*>(&inventoryPanel)}) {
                if (!element->visible) continue;
                element->update();
                element->render();
            }
        }

    private:
        Compass compass;
        HealthCounter healthCounter;
        HungerCounter hungerCounter;
        WarmthCounter warmthCounter;
        EnemyHealthCounter enemyHealthCounter;
        PickupHighlight pickupHighlight;
        Crosshair crosshair;
        InventoryPanel inventoryPanel;
};
