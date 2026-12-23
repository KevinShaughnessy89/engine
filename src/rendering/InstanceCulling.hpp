#pragma once

#include "collision/TrunkGrid.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "rendering/InstancedMeshVertex.hpp"
#include "rendering/InstancedModel.hpp"

// Every pass culls instances the same way: a coarse X/Z area first, then its own exact test.

struct InstanceSphere {
    glm::vec3 center;
    float radius;
};

// One model's bounding sphere about an instance's placement, valid for any yaw of the instance.
struct InstanceBounds {
    float centerHeight = 0.0f;
    float radius = std::numeric_limits<float>::infinity();

    explicit InstanceBounds(InstancedModel& model);

    InstanceSphere of(const InstancedMeshVertex& instance) const {
        float scale = std::max({instance.size.x, instance.size.y, instance.size.z});
        return {instance.position + glm::vec3(0.0f, centerHeight * instance.size.y, 0.0f),
                radius * scale};
    }
};

struct GroundRect {
    glm::vec2 min;
    glm::vec2 max;
};

// The last frames' depth, brought back to the CPU to tell what nearer things hide.
namespace SceneDepth {
inline constexpr int blockSize = 8;  // scene pixels per texel each way

void init();
// Takes whatever depth has arrived, without waiting for any; call before the frame's culling.
void readBack();
// Sends off the depth drawn so far, then goes back to drawing into sceneFramebuffer.
void capture(GLuint sceneDepthTexture, GLuint sceneFramebuffer);
// Whether no more than visibleShare of the sphere shows; false whenever it can't tell.
bool hides(const InstanceSphere& sphere, float visibleShare = 0.0f);
}  // namespace SceneDepth

// The tree species whose trunk grid entries index this entity's instances, or null if none.
entt::entity instanceGridKey(entt::entity entity);

// Calls keep(instance, sphere) for each instance overlapping area; grid-backed when it can be.
template <typename Keep>
void restrictInstances(entt::entity entity, InstancedModel& model, const GroundRect& area,
                       Keep&& keep) {
    const InstanceBounds bounds(model);
    auto visit = [&](const InstancedMeshVertex& instance) {
        InstanceSphere sphere = bounds.of(instance);
        if (sphere.center.x + sphere.radius < area.min.x ||
            sphere.center.x - sphere.radius > area.max.x ||
            sphere.center.z + sphere.radius < area.min.y ||
            sphere.center.z - sphere.radius > area.max.y)
            return;
        keep(instance, sphere);
    };

    // The grid answers local areas; a species it lacks, or an area taking in most of it, is scanned.
    entt::entity key = instanceGridKey(entity);
    auto trunks = TrunkGrid::current();
    // A trunk's base sits within a radius of its sphere's center.
    float slack = 2.0f * bounds.radius * model.largestInstance;
    const size_t count = model.allInstances.size();
    bool answered = key != entt::null && trunks &&
                    trunks->forEachInstanceInRect(key, area.min - slack, area.max + slack,
                                                  [&](uint32_t index) {
                                                      if (index < count)
                                                          visit(model.allInstances[index]);
                                                  });
    if (answered) return;
    for (const InstancedMeshVertex& instance : model.allInstances) visit(instance);
}
