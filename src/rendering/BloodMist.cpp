#include "rendering/BloodMist.hpp"

#include <glm/gtc/random.hpp>
#include <tracy/Tracy.hpp>
#include <tracy/TracyOpenGL.hpp>

#include "components/rendering/SunState.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/DisplayState.hpp"
#include "rendering/GLState.hpp"
#include "rendering/InstancedModel.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/ShaderProgram.hpp"
#include "rendering/UniformUpdater.hpp"

namespace {
struct MistParticle {
    glm::vec3 position;
    glm::vec3 velocity;
    float age;
    float lifetime;
    float size;      // m across
    float growth;    // m/s
    float drag;      // 1/s
    float gravity;   // m/s^2
    float opacity;   // at birth
    float softness;  // share of the radius its edge fades over
    float rotation;
};

constexpr int puffsPerBurst = 220;
constexpr int dropletsPerBurst = 400;
constexpr size_t maxParticles = 4000;

std::vector<MistParticle> particles;
}  // namespace

namespace BloodMist {

void burst(const glm::vec3& boxMin, const glm::vec3& boxMax, const glm::mat4& modelMatrix) {
    ZoneScoped;
    const glm::vec3 boxCenter = 0.5f * (boxMin + boxMax);
    const glm::vec3 worldCenter(modelMatrix * glm::vec4(boxCenter, 1.0f));

    for (int i = 0; i < puffsPerBurst + dropletsPerBurst; i++) {
        if (particles.size() >= maxParticles) return;
        const bool isPuff = i < puffsPerBurst;

        // The box reaches out to the antlers, so pull the start in to where the body is.
        glm::vec3 local = glm::mix(boxCenter, glm::linearRand(boxMin, boxMax), 0.6f);
        MistParticle p;
        p.position = glm::vec3(modelMatrix * glm::vec4(local, 1.0f));
        glm::vec3 outward =
            glm::normalize(p.position - worldCenter + 0.3f * glm::sphericalRand(1.0f));
        float speed = isPuff ? glm::linearRand(0.5f, 5.0f) : glm::linearRand(2.0f, 9.0f);
        float lift = isPuff ? glm::linearRand(0.0f, 1.5f) : glm::linearRand(0.5f, 4.0f);
        p.velocity = outward * speed + CameraConstants::WORLD_UP_AXIS * lift;
        p.age = 0.0f;
        p.lifetime = isPuff ? glm::linearRand(1.5f, 4.0f) : 3.0f;
        p.size = isPuff ? glm::linearRand(0.4f, 0.9f) : glm::linearRand(0.02f, 0.07f);
        p.growth = isPuff ? glm::linearRand(0.3f, 0.8f) : 0.0f;
        p.drag = isPuff ? 2.5f : 0.3f;
        p.gravity = isPuff ? -0.3f : CameraConstants::gravity;
        p.opacity = isPuff ? 0.35f : 0.95f;
        p.softness = isPuff ? 1.0f : 0.3f;
        p.rotation = glm::linearRand(0.0f, 6.2831853f);
        particles.push_back(p);
    }
}

void update(float deltaTime) {
    ZoneScoped;
    for (MistParticle& p : particles) {
        p.age += deltaTime;
        p.velocity.y += p.gravity * deltaTime;
        p.velocity *= std::exp(-p.drag * deltaTime);
        p.position += p.velocity * deltaTime;
        p.size += p.growth * deltaTime;

        float groundHeight;
        if (Chunks.sampleBakedHeight(p.position.x, p.position.z, groundHeight) &&
            p.position.y < groundHeight) {
            p.age = p.lifetime;
        }
    }
    std::erase_if(particles, [](const MistParticle& p) { return p.age >= p.lifetime; });
}

void render() {
    ZoneScoped;
    if (particles.empty()) return;
    TracyGpuZone("BloodMist");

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
    for (const MistParticle& p : particles) {
        float remaining = 1.0f - p.age / p.lifetime;
        InstancedMeshVertex instance;
        instance.position = p.position;
        instance.size = glm::vec3(p.size);
        instance.color = glm::vec3(0.45f, 0.008f, 0.008f);
        instance.skew = glm::vec2(p.opacity * remaining, p.softness);  // what the shader reads here
        instance.rotation = p.rotation;
        instances.push_back(instance);
    }
    quad->updateVisibleInstances(instances);

    const ViewState& view = Registry.get<ViewState>(CameraController::activeCamera);
    const SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    ShaderProgram* shader = Display.getBloodMistShader();
    shader->use();
    shader->setMat4("view", glm::lookAtRH(view.position, view.position + view.forward,
                                          CameraConstants::WORLD_UP_AXIS));
    shader->setMat4("projection", DisplayState::perspectiveMatrix);
    shader->setVec3("lightColor", sun.directLight());
    shader->setFloat("ambientStrength", sun.ambientLight());
    UniformUpdater::updateTextureUniform(shader, entt::null);

    GLStateFlags flags;
    flags.cullFace = false;
    flags.depthMask = false;  // the puffs overlap, and none may hide another
    GLState::applyState(flags);
    quad->render(shader, 0);
    GLState::setDepthMask(true);
    GLState::setCullFace(true);
}

}  // namespace BloodMist
