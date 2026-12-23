#include "weapon/Weapon.hpp"

#include "audio/AudioController.hpp"
#include "collision/shapes/Ray.hpp"
#include "components/collision/HitBox.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/ViewModel.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "environment/ChunkManager.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/Model.hpp"
#include "rendering/ModelLoader.hpp"
#include "rendering/MuzzleFlash.hpp"
#include "rendering/UniformUpdater.hpp"
#include "vehicle/VehicleManager.hpp"

void Weapon::init() {
    const auto& loaded = ModelRegistry.entities["AssaultRifle"];
    if (loaded.empty()) {
        std::cout << "[Weapon] no \"AssaultRifle\" model loaded; the gun stays off\n";
        return;
    }
    gun = loaded.front();

    Model* model = Registry.get<Renderable>(gun).model;
    glm::vec3 boundsMin = model->getMinCoordinates();
    glm::vec3 boundsMax = model->getMaxCoordinates();
    glm::vec3 size = boundsMax - boundsMin;
    modelLength = std::max({size.x, size.y, size.z});

    ViewModel viewModel;
    viewModel.pivot = 0.5f * (boundsMin + boundsMax);
    Registry.emplace<ViewModel>(gun, viewModel);

    // The muzzle is the middle of whatever reaches furthest along the way the gun points.
    float yaw = glm::radians(Registry.get<Renderable>(gun).forwardOffsetDegrees);
    glm::vec3 modelForward =
        glm::angleAxis(-yaw, CameraConstants::WORLD_UP_AXIS) * CameraConstants::WORLD_FORWARD_AXIS;
    const std::vector<MeshVertex> vertices = model->getMeshVertices();
    float furthest = -std::numeric_limits<float>::infinity();
    for (const MeshVertex& vertex : vertices) {
        furthest = std::max(furthest, glm::dot(glm::vec3(vertex.position), modelForward));
    }
    glm::vec3 tipMin(std::numeric_limits<float>::infinity());
    glm::vec3 tipMax(-std::numeric_limits<float>::infinity());
    for (const MeshVertex& vertex : vertices) {
        glm::vec3 position(vertex.position);
        if (glm::dot(position, modelForward) < furthest - 0.01f * modelLength) continue;
        tipMin = glm::min(tipMin, position);
        tipMax = glm::max(tipMax, position);
    }
    muzzle = 0.5f * (tipMin + tipMax);
    update(0.0f);
}

void Weapon::update(float deltaTime) {
    if (gun == entt::null) return;

    cooldown = std::max(0.0f, cooldown - deltaTime);

    // Exact step of a critically damped spring, so a long frame can't make the recoil blow up.
    float decay = std::exp(-recoilSpeed * deltaTime);
    float change = (recoilVelocity + recoilSpeed * recoil) * deltaTime;
    recoil = (recoil + change) * decay;
    recoilVelocity = (recoilVelocity - recoilSpeed * change) * decay;

    auto& viewModel = Registry.get<ViewModel>(gun);
    viewModel.offset = offset;
    viewModel.scale = length / modelLength;
    viewModel.recoilBack = recoil * recoilDistance;
    viewModel.recoilPitch = recoil * glm::radians(recoilPitchDegrees);

    glm::vec3 worldMuzzle(UniformUpdater::calculateModelMatrix(gun) * glm::vec4(muzzle, 1.0f));
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    MuzzleFlash::update(deltaTime, worldMuzzle, view.forward);
}

void Weapon::fire() {
    if (gun == entt::null || cooldown > 0.0f) return;
    cooldown = fireInterval;
    AudioController::playSound("rifleShot");
    // The push that takes this spring from rest to a peak of exactly 1.
    recoilVelocity = recoilSpeed * std::exp(1.0f);

    // From the eye through the crosshair; only the nearest box along it takes the hit.
    const auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    MuzzleFlash::burst(
        glm::vec3(UniformUpdater::calculateModelMatrix(gun) * glm::vec4(muzzle, 1.0f)),
        view.forward);
    float nearestDistance = range;

    // The ground stops the shot: step along it until it dips below the terrain.
    constexpr float stepLength = 0.5f;
    float previousClearance = 0.0f;
    for (float distance = 0.0f; distance < range; distance += stepLength) {
        glm::vec3 point = view.position + view.forward * distance;
        float groundHeight;
        if (!Chunks.sampleBakedHeight(point.x, point.z, groundHeight)) break;
        float clearance = point.y - groundHeight;
        if (clearance <= 0.0f) {
            // The crossing lies between this step and the last, in proportion to their clearances.
            float overshoot = clearance / (clearance - previousClearance);
            nearestDistance = distance > 0.0f ? distance - stepLength * overshoot : 0.0f;
            break;
        }
        previousClearance = clearance;
    }

    HitBox* nearest = nullptr;
    for (auto entity : Registry.view<HitBox>()) {
        auto& hitBox = Registry.get<HitBox>(entity);
        // Testing in model space lets the box turn with the entity.
        glm::mat4 toModel = glm::inverse(UniformUpdater::calculateModelMatrix(entity));
        RayData ray;
        ray.origin = glm::vec3(toModel * glm::vec4(view.position, 1.0f));
        ray.direction = glm::mat3(toModel) * view.forward;
        CollisionResult hit = Ray::intersectAABB(ray, hitBox.min, hitBox.max);
        if (!hit.collided || hit.t > nearestDistance) continue;
        nearestDistance = hit.t;
        nearest = &hitBox;
    }
    if (nearest) nearest->pendingDamage += damage;
}

void Weapon::mouseButtonEvent(int button, int action, int mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT || action != GLFW_PRESS) return;
    if (Game::state != GameState::RUNNING || Game::paused || Game::showInventory) return;
    if (ImGui::GetIO().WantCaptureMouse) return;
    if (!CameraController::isFirstPerson() || Vehicles.isRiding()) return;
    fire();
}
