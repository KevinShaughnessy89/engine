#include "environment/Lodge.hpp"

#include <tracy/Tracy.hpp>

#include "collision/MeshCollider.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SpotLightSource.hpp"
#include "core/Core.hpp"
#include "environment/ChunkManager.hpp"
#include "items/Campfire.hpp"
#include "rendering/CameraConstants.hpp"
#include "rendering/Mesh.hpp"
#include "rendering/Model.hpp"
#include "rendering/ModelLoader.hpp"

namespace {
// In the model's own metres, before scaling. The doorway faces +Z and the door hangs at its min X.
constexpr glm::vec3 doorMin{-0.47f, 0.61f, 2.4f};
constexpr glm::vec3 doorMax{0.9f, 3.66f, 2.613f};
constexpr glm::vec4 room{-3.75f, -6.54f, 3.62f, 2.35f};  // min and max XZ, short of the door
constexpr float roomFloor = 0.23f;
constexpr float eaves = 4.55f;  // where the room's walls meet its sloping ceiling

// Opposite corners of each window, out to the edge of its frame. All stand upright along an axis.
constexpr std::array<std::array<glm::vec3, 2>, 6> windows{{
    {glm::vec3(-2.76f, 1.99f, 2.49f), glm::vec3(-1.25f, 4.05f, 2.49f)},
    {glm::vec3(-1.54f, 4.93f, 2.49f), glm::vec3(-0.77f, 5.7f, 2.49f)},
    {glm::vec3(1.52f, 4.93f, 2.49f), glm::vec3(2.3f, 5.7f, 2.49f)},
    {glm::vec3(-0.59f, 4.93f, -6.55f), glm::vec3(0.19f, 5.7f, -6.55f)},
    {glm::vec3(-3.756f, 2.79f, -4.28f), glm::vec3(-3.756f, 3.73f, -2.25f)},
    {glm::vec3(3.628f, 2.79f, -0.42f), glm::vec3(3.628f, 3.73f, 1.61f)},
}};

constexpr float openAngle = glm::radians(100.0f);
constexpr float swingSeconds = 0.8f;

// The fireplace, armchair and table are one model, and these are in its own units, 0.2 m each.
constexpr float furnitureScale = 0.2f;
constexpr glm::vec3 furnitureAnchor{-0.19f, -0.085f, -6.32f};  // stands at the back wall's foot
constexpr glm::vec3 hearthSpot{-0.24f, 2.2f, -5.25f};          // on the logs
constexpr glm::vec3 hearthLight{-0.24f, 3.3f, -5.4f};

// Opposite corners of what blocks the player; the model's 198k triangles are too many to walk into.
constexpr std::array<std::array<glm::vec3, 2>, 4> furnitureBoxes{{
    {glm::vec3(-3.6f, -0.085f, -6.32f), glm::vec3(3.2f, 7.4f, -2.91f)},   // fireplace
    {glm::vec3(0.9f, -0.085f, -1.0f), glm::vec3(5.5f, 5.2f, 3.8f)},       // armchair
    {glm::vec3(-0.26f, -0.085f, 3.64f), glm::vec3(2.55f, 2.57f, 6.45f)},  // table
    {glm::vec3(-5.4f, -0.085f, -5.4f), glm::vec3(-3.8f, 4.2f, -3.8f)},    // fire irons
}};

entt::entity hearth = entt::null;
entt::entity door = entt::null;
size_t doorCollider = 0;
bool opening = false;
float doorAngle = 0.0f;
glm::vec3 origin(0.0f);
glm::vec3 doorwayMiddle(0.0f);
}  // namespace

void Lodge::place() {
    ZoneScoped;
    const auto& loaded = ModelRegistry.entities["Lodge"];
    if (loaded.empty()) {
        std::cout << "[Lodge] no \"Lodge\" model loaded; nothing to place\n";
        return;
    }
    glm::vec3 position(center.x, 0.0f, center.y);
    if (!Chunks.sampleBakedHeight(center.x, center.y, position.y)) return;
    position.y -= sunk;
    origin = position;
    doorwayMiddle = origin + scale * 0.5f * (doorMin + doorMax);

    const entt::entity entity = loaded.front();
    Model& model = *Registry.get<Renderable>(entity).model;

    if (door == entt::null) {
        // Once only: scale the model, take out its glass and move its door to one that swings.
        std::vector<std::unique_ptr<Mesh>> kept;
        std::unique_ptr<Mesh> doorMesh;
        for (auto& mesh : model.meshes) {
            // Only the glass has no texture, and models are drawn opaque, so it would be white.
            if (!mesh->hasDiffuseMap) continue;
            constexpr float slack = 0.01f;
            const bool isDoor = std::ranges::all_of(mesh->vertices, [](const MeshVertex& vertex) {
                const glm::vec3 at(vertex.position);
                return glm::all(glm::greaterThan(at, doorMin - slack)) &&
                       glm::all(glm::lessThan(at, doorMax + slack));
            });
            // The door hangs by the edge nearest the room, so it swings in clear of its frame.
            const glm::vec3 pivot = isDoor ? doorMin : glm::vec3(0.0f);
            for (MeshVertex& vertex : mesh->vertices) {
                vertex.position = glm::vec4(scale * (glm::vec3(vertex.position) - pivot), 1.0f);
            }
            mesh->meshSetup = false;
            mesh->setupMesh();
            if (isDoor) {
                doorMesh = std::move(mesh);
            } else {
                kept.push_back(std::move(mesh));
            }
        }
        model.meshes = std::move(kept);
        for (int axis = 0; axis < 3; axis++) {
            model.min[axis] *= scale;
            model.max[axis] *= scale;
        }
        // Its walls are single sheets that face out, so from inside only their backs show.
        Registry.get<Renderable>(entity).glStateFlags.cullFace = false;

        if (!doorMesh) {
            std::cout << "[Lodge] the model has no door where one was expected\n";
        } else {
            auto doorModel = std::make_unique<Model>();
            doorModel->name = "Lodge door";
            for (int axis = 0; axis < 3; axis++) {
                doorModel->min[axis] = 0.0f;
                doorModel->max[axis] = scale * (doorMax[axis] - doorMin[axis]);
            }
            doorModel->meshes.push_back(std::move(doorMesh));

            const Renderable lodge = Registry.get<Renderable>(entity);
            door = Registry.create();
            auto& renderable = Registry.emplace<Renderable>(door, doorModel.get(), lodge.shaderID,
                                                            lodge.layer, true);
            renderable.glStateFlags.cullFace = false;
            Registry.emplace<Position>(door);
            Registry.emplace<Orientation>(door);
            ModelRegistry.models.push_back(std::move(doorModel));
        }
    }

    // Runs again after the ground is regenerated, which can change its height.
    Registry.emplace_or_replace<Position>(entity, position, position);
    Registry.emplace_or_replace<Orientation>(entity);
    MeshCollider::clear();
    MeshCollider::add(model, glm::translate(glm::mat4(1.0f), position));

    const auto& furniture = ModelRegistry.entities["Fireplace"];
    if (furniture.empty()) {
        std::cout << "[Lodge] no \"Fireplace\" model loaded; the lodge stays unfurnished\n";
    } else {
        if (hearth == entt::null) {
            auto& renderable = Registry.get<Renderable>(furniture.front());
            Model& scene = *renderable.model;
            // Its glass is the only untextured black, and would be drawn opaque.
            std::erase_if(scene.meshes, [](const std::unique_ptr<Mesh>& mesh) {
                return !mesh->hasDiffuseMap && mesh->baseColor == glm::vec3(0.0f);
            });
            for (auto& mesh : scene.meshes) {
                for (MeshVertex& vertex : mesh->vertices) {
                    vertex.position = glm::vec4(
                        furnitureScale * (glm::vec3(vertex.position) - furnitureAnchor), 1.0f);
                }
                mesh->meshSetup = false;
                mesh->setupMesh();
            }
            for (int axis = 0; axis < 3; axis++) {
                scene.min[axis] = furnitureScale * (scene.min[axis] - furnitureAnchor[axis]);
                scene.max[axis] = furnitureScale * (scene.max[axis] - furnitureAnchor[axis]);
            }
            renderable.glStateFlags.cullFace = false;
            renderable.maxDistance = 50.0f;  // only seen through the windows and the door

            Campfire fire;
            fire.isHearth = true;
            fire.flameScale = 0.45f;
            fire.fuel = Campfire::maxFuel;
            // Lights cast no shadow here, so it points away from the back wall to not shine through.
            SpotLightSource light;
            light.direction = glm::vec3(0.0f, 0.0f, 1.0f);
            light.range = 9.0f;
            light.innerAngle = glm::radians(60.0f);
            light.outerAngle = glm::radians(89.0f);
            light.coneFalloff = 1.0f;
            hearth = Registry.create();
            Registry.emplace<Position>(hearth);
            Registry.emplace<SpotLightSource>(hearth, light);
            Registry.emplace<Campfire>(hearth, fire);
        }

        const glm::vec3 foot =
            origin + scale * glm::vec3(0.5f * (room.x + room.z), roomFloor, room.y);
        auto toWorld = [&foot](const glm::vec3& point) {
            return foot + furnitureScale * (point - furnitureAnchor);
        };
        Registry.emplace_or_replace<Position>(furniture.front(), foot, foot);
        Registry.emplace_or_replace<Orientation>(furniture.front());
        Registry.replace<Position>(hearth, toWorld(hearthSpot), toWorld(hearthSpot));
        Registry.get<SpotLightSource>(hearth).position = toWorld(hearthLight);

        std::vector<glm::vec3> corners;
        for (const auto& box : furnitureBoxes) {
            for (int face = 0; face < 6; face++) {
                const int axis = face / 2;
                auto corner = [&](int u, int v) {
                    glm::vec3 point;
                    point[axis] = box[face % 2][axis];
                    point[(axis + 1) % 3] = box[u][(axis + 1) % 3];
                    point[(axis + 2) % 3] = box[v][(axis + 2) % 3];
                    return toWorld(point);
                };
                corners.insert(corners.end(), {corner(0, 0), corner(1, 0), corner(1, 1),
                                               corner(0, 0), corner(1, 1), corner(0, 1)});
            }
        }
        MeshCollider::add(MeshCollider(corners));
    }
    if (door == entt::null) return;
    const glm::vec3 hinge = position + scale * doorMin;
    Registry.replace<Position>(door, hinge, hinge);
    doorCollider = MeshCollider::add(*Registry.get<Renderable>(door).model,
                                     glm::translate(glm::mat4(1.0f), hinge));
    MeshCollider::setSolid(doorCollider, !opening);
}

void Lodge::update(float deltaTime) {
    ZoneScoped;
    if (door == entt::null) return;
    const float target = opening ? openAngle : 0.0f;
    const float swing = openAngle / swingSeconds * deltaTime;
    doorAngle += glm::clamp(target - doorAngle, -swing, swing);
    Registry.get<Orientation>(door).rotationMatrix = glm::mat3(
        glm::rotate(glm::mat4(1.0f), doorAngle, CameraConstants::WORLD_UP_AXIS));
}

const glm::vec3* Lodge::doorway() {
    return door == entt::null ? nullptr : &doorwayMiddle;
}

bool Lodge::isDoorOpen() {
    return opening;
}

void Lodge::toggleDoor(const glm::vec3& feet) {
    constexpr float clearance = 0.5f;  // a little more than the body's radius
    const float halfWidth = 0.5f * scale * (doorMax.x - doorMin.x);
    if (opening && std::abs(feet.x - doorwayMiddle.x) < halfWidth + clearance &&
        std::abs(feet.z - doorwayMiddle.z) < clearance)
        return;
    opening = !opening;
    MeshCollider::setSolid(doorCollider, !opening);
}

bool Lodge::contains(const glm::vec3& point) {
    if (door == entt::null) return false;
    const glm::vec3 local = (point - origin) / scale;
    return local.x > room.x && local.z > room.y && local.x < room.z && local.z < room.w &&
           local.y > roomFloor && local.y < eaves;
}

bool Lodge::overlaps(const glm::vec3& boxMin, const glm::vec3& boxMax) {
    return boxMax.x > parts[0].x && boxMin.x < parts[0].z && boxMax.z > parts[0].y &&
           boxMin.z < parts[1].w;
}

std::vector<std::array<glm::vec3, 4>> Lodge::openings() {
    std::vector<std::array<glm::vec3, 4>> result;
    auto add = [&result](const glm::vec3& low, const glm::vec3& high) {
        result.push_back({origin + scale * low, origin + scale * glm::vec3(high.x, low.y, high.z),
                          origin + scale * high, origin + scale * glm::vec3(low.x, high.y, low.z)});
    };
    for (const auto& [low, high] : windows) add(low, high);
    // Even shut, the door leaves a sliver open down one side.
    const float right = doorAngle > 0.0f ? doorMax.x : doorMin.x;
    add(doorMin - glm::vec3(0.04f, 0.0f, 0.0f), glm::vec3(right + 0.02f, doorMax.y, doorMin.z));
    return result;
}
