#include "rendering/Flames.hpp"

#include <glm/gtc/random.hpp>
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "items/Campfire.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/ShaderProgram.hpp"

namespace {
struct FlameParticle {
    glm::vec3 position;
    glm::vec3 velocity;
    float age;
    float lifetime;
    float size;  // m across at birth
    bool isEmber;
};

constexpr float particlesPerSecond = 90.0f;  // per fire
constexpr float emberShare = 0.06f;
constexpr float maxDistance = 200.0f;  // m, fires past this make no particles
constexpr size_t maxParticles = 1500;

std::vector<FlameParticle> particles;
}  // namespace

namespace Flames {

void update(float deltaTime) {
    ZoneScoped;
    const glm::vec3 eye = Registry.get<ViewState>(CameraController::activeCamera).position;
    for (auto entity : Registry.view<Campfire>()) {
        auto& fire = Registry.get<Campfire>(entity);
        const glm::vec3 base = Registry.get<Position>(entity).current;
        if (glm::distance(base, eye) > maxDistance) continue;

        fire.unspawnedFlames += fire.strength() * particlesPerSecond * std::min(deltaTime, 0.1f);
        for (; fire.unspawnedFlames >= 1.0f; fire.unspawnedFlames -= 1.0f) {
            if (particles.size() >= maxParticles) continue;
            const float scale = fire.flameScale;
            const glm::vec2 offset = scale * glm::diskRand(0.2f);
            FlameParticle p;
            p.isEmber = glm::linearRand(0.0f, 1.0f) < emberShare;
            p.position = base + glm::vec3(offset.x, scale * glm::linearRand(0.08f, 0.2f), offset.y);
            // Drifts toward the middle as it climbs, which draws the fire to a point.
            p.velocity =
                glm::vec3(-0.9f * offset.x, scale * glm::linearRand(0.7f, 1.4f), -0.9f * offset.y);
            if (p.isEmber) p.velocity += scale * glm::sphericalRand(0.5f);
            p.age = 0.0f;
            p.lifetime = p.isEmber ? glm::linearRand(0.8f, 2.0f) : glm::linearRand(0.35f, 0.85f);
            p.size = p.isEmber ? glm::linearRand(0.008f, 0.018f)
                               : scale * glm::linearRand(0.16f, 0.32f);
            particles.push_back(p);
        }
    }

    for (FlameParticle& p : particles) {
        p.age += deltaTime;
        p.position += p.velocity * deltaTime;
    }
    std::erase_if(particles, [](const FlameParticle& p) { return p.age >= p.lifetime; });
}

void render() {
    ZoneScoped;
    if (particles.empty()) return;
    TracyGpuZone("Flames");

    // Never freed: static teardown would run after the GL context is gone.
    static InstancedModel* quad = [] {
        std::vector<MeshVertex> vertices = {
            {{-0.5f, 0.5f, 0.0f, 1.0f}, {0, 0, 0}, {0, 1}, {0, 0, 0}, {0, 0, 0}},
            {{0.5f, 0.5f, 0.0f, 1.0f}, {0, 0, 0}, {1, 1}, {0, 0, 0}, {0, 0, 0}},
            {{-0.5f, -0.5f, 0.0f, 1.0f}, {0, 0, 0}, {0, 0}, {0, 0, 0}, {0, 0, 0}},
            {{0.5f, -0.5f, 0.0f, 1.0f}, {0, 0, 0}, {1, 0}, {0, 0, 0}, {0, 0, 0}},
        };
        std::vector<unsigned int> indices = {0, 2, 3, 0, 3, 1};
        return new InstancedModel(std::move(vertices), std::move(indices));
    }();

    static std::vector<InstancedMeshVertex> instances;  // reused to avoid reallocating
    instances.clear();
    for (const FlameParticle& p : particles) {
        const float life = p.age / p.lifetime;
        InstancedMeshVertex instance;
        instance.position = p.position;
        instance.size = glm::vec3(p.isEmber ? p.size : p.size * (1.0f - 0.7f * life));
        // Emitted light above 1 blooms: yellow at the base, cooling to red at the tips.
        instance.color = p.isEmber ? glm::vec3(8.0f, 2.5f, 0.4f)
                                   : glm::mix(glm::vec3(6.0f, 2.8f, 0.6f),
                                              glm::vec3(2.0f, 0.3f, 0.03f), life);
        // Fades in quickly so flames don't pop into view, then out as they rise.
        const float opacity = std::min(life * 8.0f, 1.0f) * (1.0f - life);
        instance.skew = glm::vec2(p.isEmber ? opacity : 0.55f * opacity, 0.0f);  // opacity, spikes
        instance.rotation = 0.0f;
        instances.push_back(instance);
    }
    quad->updateVisibleInstances(instances);

    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    ShaderProgram* shader = Display.getMuzzleFlashShader();
    shader->use();
    shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                          CameraConstants::WORLD_UP_AXIS));
    shader->setMat4("projection", DisplayState::perspectiveMatrix);

    GLStateFlags flags;
    flags.cullFace = false;
    flags.depthMask = false;  // the glows overlap, and none may hide another
    GLState::applyState(flags);
    quad->render(shader, 0);
    GLState::setDepthMask(true);
    GLState::setCullFace(true);
}

}  // namespace Flames
