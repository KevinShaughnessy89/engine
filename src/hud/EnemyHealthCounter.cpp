#include "EnemyHealthCounter.hpp"

#include <tracy/Tracy.hpp>

#include "ai/Enemy.hpp"
#include "components/collision/HitBox.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/PrecompiledHeader.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/UniformUpdater.hpp"

void EnemyHealthCounter::render() {
    ZoneScoped;
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    const glm::mat4 toClip =
        DisplayState::perspectiveMatrix * glm::lookAtRH(view.position, view.position + view.forward,
                                                        CameraConstants::WORLD_UP_AXIS);
    const ImVec2& display = ImGui::GetIO().DisplaySize;

    for (auto entity : Registry.view<Enemy, HitBox>()) {
        const auto& hitBox = Registry.get<HitBox>(entity);
        const glm::vec3 top(0.5f * (hitBox.min.x + hitBox.max.x), hitBox.max.y,
                            0.5f * (hitBox.min.z + hitBox.max.z));
        glm::vec3 world(UniformUpdater::calculateModelMatrix(entity) * glm::vec4(top, 1.0f));
        world.y += 0.3f;
        if (glm::distance(world, view.position) > maxDistance) continue;

        const glm::vec4 clip = toClip * glm::vec4(world, 1.0f);
        if (clip.w <= 0.0f) continue;  // behind the camera
        const glm::vec2 screen((clip.x / clip.w * 0.5f + 0.5f) * display.x,
                               (0.5f - clip.y / clip.w * 0.5f) * display.y);
        const int health = static_cast<int>(std::ceil(Registry.get<Enemy>(entity).health));
        drawText(screen, 28.0f * uiScale(), std::to_string(health).c_str());
    }
}
