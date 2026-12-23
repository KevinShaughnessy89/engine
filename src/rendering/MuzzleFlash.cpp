#include "rendering/MuzzleFlash.hpp"

#include <glm/gtc/random.hpp>
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/ShaderProgram.hpp"

namespace {
struct FlashParticle {
    glm::vec3 position;
    glm::vec3 velocity;
    glm::vec3 color;       // emitted light, above 1 so it blooms
    float muzzleDistance;  // m ahead of the muzzle, for the flash
    float age;
    float lifetime;
    float size;    // m across
    float spikes;  // 0 for a round glow, 1 for a star
    float rotation;
    bool onMuzzle;
};

constexpr int flashPuffs = 5;
constexpr int sparksPerBurst = 14;
constexpr size_t maxParticles = 500;

std::vector<FlashParticle> particles;
}  // namespace

namespace MuzzleFlash {

void burst(const glm::vec3& muzzle, const glm::vec3& forward) {
    ZoneScoped;
    for (int i = 0; i < flashPuffs + sparksPerBurst; i++) {
        if (particles.size() >= maxParticles) return;
        const bool isFlash = i < flashPuffs;
        const float along = static_cast<float>(i) / flashPuffs;  // 0 at the muzzle, for the flash

        FlashParticle p;
        p.onMuzzle = isFlash;
        p.muzzleDistance = isFlash ? 0.01f + 0.16f * along : 0.0f;
        p.position = muzzle + forward * p.muzzleDistance;
        p.velocity = isFlash ? glm::vec3(0.0f)
                             : forward * glm::linearRand(4.0f, 14.0f) +
                                   glm::sphericalRand(1.0f) * glm::linearRand(0.3f, 2.5f);
        p.color = isFlash ? glm::vec3(14.0f, 7.0f, 2.0f) : glm::vec3(12.0f, 5.0f, 1.0f);
        p.age = -1.0f;  // not shown yet
        p.lifetime = isFlash ? glm::linearRand(0.04f, 0.07f) : glm::linearRand(0.08f, 0.25f);
        p.size = isFlash ? glm::mix(0.16f, 0.05f, along) * glm::linearRand(0.8f, 1.25f)
                         : glm::linearRand(0.006f, 0.014f);
        p.spikes = i == 0 ? 1.0f : 0.0f;
        p.rotation = glm::linearRand(0.0f, 6.2831853f);
        particles.push_back(p);
    }
}

void update(float deltaTime, const glm::vec3& muzzle, const glm::vec3& forward) {
    ZoneScoped;
    for (FlashParticle& p : particles) {
        // The first update only starts the clock, so a slow frame can't skip the flash entirely.
        const float step = p.age < 0.0f ? 0.0f : deltaTime;
        p.age = std::max(p.age, 0.0f) + step;
        if (p.onMuzzle) {
            p.position = muzzle + forward * p.muzzleDistance;
        } else {
            p.velocity.y += CameraConstants::gravity * step;
            p.position += p.velocity * step;
        }
    }
    std::erase_if(particles, [](const FlashParticle& p) { return p.age >= p.lifetime; });
}

void render() {
    ZoneScoped;
    if (particles.empty()) return;
    TracyGpuZone("MuzzleFlash");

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
    for (const FlashParticle& p : particles) {
        InstancedMeshVertex instance;
        instance.position = p.position;
        instance.size = glm::vec3(p.size);
        instance.color = p.color;
        instance.skew =
            glm::vec2(1.0f - std::max(p.age, 0.0f) / p.lifetime, p.spikes);  // opacity, spikes
        instance.rotation = p.rotation;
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

}  // namespace MuzzleFlash
