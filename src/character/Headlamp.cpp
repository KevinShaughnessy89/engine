#include "character/Headlamp.hpp"

#include "character/AnimationRenderer.hpp"
#include "character/CharacterController.hpp"
#include "character/IKFootCorrector.hpp"
#include "components/rendering/BoneAttachment.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/SpotLightSource.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"

void Headlamp::init() {
    lamp = Registry.create();
    SpotLightSource light;
    light.color = color;
    light.intensity = intensity;
    light.range = range;
    light.innerAngle = innerAngle;
    light.outerAngle = outerAngle;
    light.castsShadow = true;
    light.enabled = false;
    Registry.emplace<SpotLightSource>(lamp, light);

    entt::entity character = CharacterController::activeCharacter;
    int head = AnimationRenderer::findBone(character, "Head");
    int headTop = AnimationRenderer::findBone(character, "HeadTop_End");
    if (head == -1 || headTop == -1) {
        std::cout << "[Headlamp] no Head/HeadTop_End bone on the character; lamp stays off\n";
        return;
    }

    // Work in the bind pose, where the mesh faces +Z with its head straight up, then express the
    // forehead point and the forward direction in the head bone's own space so they follow it.
    const auto& bones = Registry.get<SkeletonComponent>(character).bones;
    glm::mat4 headBind = IKFootCorrector::bindModelTransform(bones, head);
    glm::vec3 headPosition(headBind[3]);
    glm::vec3 headTopPosition(IKFootCorrector::bindModelTransform(bones, headTop)[3]);
    float headLength = glm::length(headTopPosition - headPosition);
    glm::vec3 up = (headTopPosition - headPosition) / headLength;
    glm::vec3 forward(0.0f, 0.0f, 1.0f);

    glm::vec3 forehead = headPosition + up * (foreheadHeight * headLength) +
                         forward * (foreheadDepth * headLength);
    glm::mat4 toBone = glm::inverse(headBind);

    BoneAttachment attachment;
    attachment.owner = character;
    attachment.boneID = head;
    attachment.localPosition = glm::vec3(toBone * glm::vec4(forehead, 1.0f));
    // Pitch the beam up about the head's right axis so it lands on the crosshair, not the ground.
    glm::vec3 right = glm::normalize(glm::mat3(toBone) * glm::vec3(1.0f, 0.0f, 0.0f));
    glm::vec3 boneForward = glm::normalize(glm::mat3(toBone) * forward);
    attachment.localDirection = glm::angleAxis(-pitchUp, right) * boneForward;
    Registry.emplace<BoneAttachment>(lamp, attachment);
}

void Headlamp::toggle() {
    auto& light = Registry.get<SpotLightSource>(lamp);
    light.enabled = !light.enabled;
}

void Headlamp::onKeyEvent(int key, int scancode, int action, int mods) {
    if (key != toggleKey || action != GLFW_PRESS) return;
    if (Game::state != GameState::RUNNING) return;
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    toggle();
}
