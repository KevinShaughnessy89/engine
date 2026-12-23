#include "PickupHighlight.hpp"

#include <tracy/Tracy.hpp>

#include "character/CharacterController.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "items/Inventory.hpp"
#include "items/ItemManager.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/Model.hpp"
#include "rendering/UniformUpdater.hpp"
#include "vehicle/VehicleManager.hpp"

void PickupHighlight::render() {
    ZoneScoped;
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    const glm::mat4 toClip =
        DisplayState::perspectiveMatrix * glm::lookAtRH(view.position, view.position + view.forward,
                                                        CameraConstants::WORLD_UP_AXIS);
    const ImVec2& display = ImGui::GetIO().DisplaySize;
    const auto toScreen = [&display](const glm::vec4& clip) {
        return ImVec2((clip.x / clip.w * 0.5f + 0.5f) * display.x,
                      (0.5f - clip.y / clip.w * 0.5f) * display.y);
    };
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();
    const float scale = uiScale();

    for (auto entity : Registry.view<ItemPickup>()) {
        const auto& pickup = Registry.get<ItemPickup>(entity);
        const glm::mat4 model = UniformUpdater::calculateModelMatrix(entity);
        const float distance = glm::distance(glm::vec3(model[3]), view.position);
        if (distance > maxDistance) continue;

        const bool isTarget = entity == Items.getTarget();
        const float strength = isTarget ? 1.0f : 0.6f * (1.0f - distance / maxDistance);
        const ImU32 glow = IM_COL32(0, 120, 255, static_cast<int>(90 * strength));
        const ImU32 line = IM_COL32(70, 195, 255, static_cast<int>(255 * strength));

        const glm::vec3 boxMin = glm::make_vec3(pickup.item->model->min) - padding;
        const glm::vec3 boxMax = glm::make_vec3(pickup.item->model->max) + padding;
        glm::vec4 corners[8];
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner((i & 1) ? boxMax.x : boxMin.x, (i & 2) ? boxMax.y : boxMin.y,
                                   (i & 4) ? boxMax.z : boxMin.z);
            corners[i] = toClip * model * glm::vec4(corner, 1.0f);
        }

        // Corners one bit apart share an edge.
        for (int i = 0; i < 8; ++i) {
            for (int bit : {1, 2, 4}) {
                if (i & bit) continue;
                glm::vec4 a = corners[i];
                glm::vec4 b = corners[i | bit];
                // Cut the edge where it passes behind the eye, or it would project mirrored.
                constexpr float nearest = 0.05f;
                if (a.w < nearest && b.w < nearest) continue;
                if (a.w < nearest) {
                    a = glm::mix(a, b, (nearest - a.w) / (b.w - a.w));
                } else if (b.w < nearest) {
                    b = glm::mix(b, a, (nearest - b.w) / (a.w - b.w));
                }
                drawList->AddLine(toScreen(a), toScreen(b), glow, 6.0f * scale);
                drawList->AddLine(toScreen(a), toScreen(b), line, 1.5f * scale);
            }
        }

        if (!isTarget) continue;
        const glm::vec3 top = glm::vec3(model * glm::vec4(0.5f * (boxMin + boxMax), 1.0f)) +
                              CameraConstants::WORLD_UP_AXIS * 0.25f;
        const glm::vec4 clip = toClip * glm::vec4(top, 1.0f);
        if (clip.w <= 0.0f) continue;  // behind the camera
        const auto& inventory = Registry.get<Inventory>(CharacterController::activeCharacter);
        std::string label = "[E] " + pickup.item->name;
        if (pickup.count > 1) label += " x" + std::to_string(pickup.count);
        if (!inventory.hasRoomFor(*pickup.item)) label = "Inventory full";
        const ImVec2 screen = toScreen(clip);
        drawText(glm::vec2(screen.x, screen.y), 22.0f * scale, label.c_str());
    }

    if (!Items.getNotice().empty()) {
        drawText(glm::vec2(0.5f * display.x, 0.72f * display.y), 26.0f * scale,
                 Items.getNotice().c_str());
    }
    const bool isItemPrompt = !Items.getPrompt().empty();
    const std::string& prompt = isItemPrompt ? Items.getPrompt() : Vehicles.getPrompt();
    if (prompt.empty()) return;
    const glm::vec4 clip =
        toClip * glm::vec4(isItemPrompt ? Items.getPromptPosition() : Vehicles.getPromptPosition(),
                           1.0f);
    if (clip.w <= 0.0f) return;  // behind the camera
    const ImVec2 screen = toScreen(clip);
    drawText(glm::vec2(screen.x, screen.y), 22.0f * scale, prompt.c_str());
}
