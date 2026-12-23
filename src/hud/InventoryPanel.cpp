#include "InventoryPanel.hpp"

#include <tracy/Tracy.hpp>

#include "character/CharacterController.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "core/PrecompiledHeader.hpp"
#include "items/Inventory.hpp"
#include "items/ItemManager.hpp"
#include "rendering/Texture.hpp"

namespace {
// Of the crafting list and the space before it, at 1080p.
constexpr float craftWidth = 440.0f;
constexpr float craftGap = 20.0f;
}  // namespace

void InventoryPanel::update() {
    ZoneScoped;
    const ImVec2& display = ImGui::GetIO().DisplaySize;
    // Left of the middle, so that it and the crafting list are centered together.
    position = glm::vec2(0.5f * display.x - 0.5f * (craftWidth + craftGap) * uiScale(),
                         0.5f * display.y);
}

void InventoryPanel::render() {
    ZoneScoped;
    if (!Game::showInventory) return;

    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const float scale = uiScale();
    const float slotSize = 96.0f * scale;
    const float gap = 10.0f * scale;
    const float margin = 30.0f * scale;
    const float titleHeight = 60.0f * scale;
    const float footerHeight = 40.0f * scale;  // where the name of the hovered item goes

    const glm::vec2 grid(Inventory::columns * (slotSize + gap) - gap,
                         Inventory::rows * (slotSize + gap) - gap);
    size = grid + glm::vec2(2.0f * margin, 2.0f * margin + titleHeight + footerHeight);
    const glm::vec2 topLeft = position - size * 0.5f;
    const ImVec2 panelMin(topLeft.x, topLeft.y);
    const ImVec2 panelMax(topLeft.x + size.x, topLeft.y + size.y);
    const float rounding = 8.0f * scale;
    drawList->AddRectFilled(panelMin, panelMax, IM_COL32(5, 15, 30, 215), rounding);
    drawList->AddRect(panelMin, panelMax, hudGlow, rounding, 0, 6.0f * scale);
    drawList->AddRect(panelMin, panelMax, hudBlue, rounding, 0, 2.0f * scale);
    drawText(glm::vec2(position.x, topLeft.y + margin + 0.3f * titleHeight), 34.0f * scale,
             "INVENTORY");

    auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    for (int i = 0; i < static_cast<int>(inventory.slots.size()); ++i) {
        const glm::vec2 slotMin =
            topLeft + glm::vec2(margin, margin + titleHeight) +
            glm::vec2(i % Inventory::columns, i / Inventory::columns) * (slotSize + gap);
        const ImVec2 a(slotMin.x, slotMin.y);
        const ImVec2 b(slotMin.x + slotSize, slotMin.y + slotSize);
        const bool isHovered = mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        const ImU32 fill = isHovered ? IM_COL32(30, 80, 130, 160) : IM_COL32(10, 30, 55, 160);
        drawList->AddRectFilled(a, b, fill, 4.0f * scale);
        drawList->AddRect(a, b, isHovered ? hudBlue : hudGlow, 4.0f * scale, 0, 1.5f * scale);

        ItemStack& stack = inventory.slots[i];
        if (stack.count == 0) continue;
        if (stack.item->icon) {
            // Textures load bottom row first, so v runs upward.
            const float inset = 6.0f * scale;
            drawList->AddImage((ImTextureID)(intptr_t)stack.item->icon->textureID,
                               ImVec2(a.x + inset, a.y + inset), ImVec2(b.x - inset, b.y - inset),
                               ImVec2(0, 1), ImVec2(1, 0));
        }
        if (stack.count > 1) {
            drawText(slotMin + slotSize - glm::vec2(18.0f, 16.0f) * scale, 22.0f * scale,
                     std::to_string(stack.count).c_str());
        }
        if (isHovered) {
            drawText(glm::vec2(position.x, panelMax.y - margin - 0.3f * footerHeight),
                     24.0f * scale, stack.item->name.c_str());

            // The debug panel can cover the slots, and its clicks are not meant for them.
            const bool isDoubleClicked = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                                         !ImGui::GetIO().WantCaptureMouse;
            if (isDoubleClicked) Items.use(stack);
        }
    }

    const ImVec2 craftMin(panelMax.x + craftGap * scale, panelMin.y);
    const ImVec2 craftMax(craftMin.x + craftWidth * scale, panelMax.y);
    drawList->AddRectFilled(craftMin, craftMax, IM_COL32(5, 15, 30, 215), rounding);
    drawList->AddRect(craftMin, craftMax, hudGlow, rounding, 0, 6.0f * scale);
    drawList->AddRect(craftMin, craftMax, hudBlue, rounding, 0, 2.0f * scale);
    drawText(glm::vec2(0.5f * (craftMin.x + craftMax.x), craftMin.y + margin + 0.3f * titleHeight),
             34.0f * scale, "CRAFTING");

    float rowTop = craftMin.y + margin + titleHeight;
    for (const Recipe& recipe : Items.getRecipes()) {
        const ImVec2 a(craftMin.x + 0.6f * margin, rowTop);
        const ImVec2 b(craftMax.x - 0.6f * margin, rowTop + slotSize);
        rowTop += slotSize + gap;
        const bool isMakeable = ItemManager::canCraft(recipe);
        const bool isLit =
            isMakeable && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        const ImU32 fill = isLit ? IM_COL32(30, 80, 130, 160) : IM_COL32(10, 30, 55, 160);
        drawList->AddRectFilled(a, b, fill, 4.0f * scale);
        drawList->AddRect(a, b, isLit ? hudBlue : hudGlow, 4.0f * scale, 0, 1.5f * scale);

        const float inset = 10.0f * scale;
        if (recipe.result->icon) {
            drawList->AddImage((ImTextureID)(intptr_t)recipe.result->icon->textureID,
                               ImVec2(a.x + inset, a.y + inset),
                               ImVec2(a.x + slotSize - inset, b.y - inset), ImVec2(0, 1),
                               ImVec2(1, 0));
        }
        std::string label = recipe.result->name;
        if (recipe.count > 1) label += " x" + std::to_string(recipe.count);
        std::string needs;
        for (const ItemStack& needed : recipe.ingredients) {
            if (!needs.empty()) needs += "  +  ";
            needs += std::to_string(inventory.countOf(*needed.item)) + "/" +
                     std::to_string(needed.count) + " " + needed.item->name;
        }
        const float textMiddle = 0.5f * (a.x + slotSize + b.x);
        drawText(glm::vec2(textMiddle, a.y + 0.34f * slotSize), 24.0f * scale, label.c_str());
        drawText(glm::vec2(textMiddle, a.y + 0.7f * slotSize), 16.0f * scale, needs.c_str());
        if (!isMakeable) drawList->AddRectFilled(a, b, IM_COL32(5, 15, 30, 150), 4.0f * scale);

        const bool isClicked = isLit && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                               !ImGui::GetIO().WantCaptureMouse;
        if (isClicked) Items.craft(recipe);
    }
}
