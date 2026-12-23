#pragma once

#include "core/PrecompiledHeader.hpp"

// The hunting lodge near the spawn. Its model stands on its own origin, with the porch to +Z.
namespace Lodge {
// Away from chunk borders (multiples of 512 m), whose heights are only set every 64 m.
inline constexpr glm::vec2 center{56.0f, -40.0f};
// Any larger and the step from its sunken floor up to the door is too high to walk (0.35 m).
inline constexpr float scale = 0.8f;

// The ground is level across these, in world XZ; whole 16 m terrain cells, so it covers the walls.
inline constexpr glm::vec2 levelMin{48.0f, -48.0f};
inline constexpr glm::vec2 levelMax{64.0f, -32.0f};
inline constexpr float levelFade = 48.0f;  // metres over which the ground eases back to its slope

// Keeps the bottom of the stairs from showing above the ground.
inline constexpr float sunk = 0.03f;

// Min and max world XZ of the roof and the stairs; must match LODGE_PARTS in lodge.glsl.
inline constexpr std::array<glm::vec4, 2> parts{glm::vec4(52.58f, -45.43f, 59.31f, -36.14f),
                                                glm::vec4(55.4f, -36.54f, 56.93f, -35.29f)};

inline bool covers(float x, float z, float margin = 0.0f) {
    return std::ranges::any_of(parts, [&](const glm::vec4& part) {
        return x > part.x - margin && z > part.y - margin && x < part.z + margin &&
               z < part.w + margin;
    });
}

// Stands the lodge and its fireplace on the finished ground, solid. Main thread only.
void place();
// Swings the door.
void update(float deltaTime);

// The middle of the doorway, or null if there's no lodge.
const glm::vec3* doorway();
bool isDoorOpen();
// Does nothing if someone stands where the door would close.
void toggleDoor(const glm::vec3& feet);

// Whether a point is in its room, which shows nothing of the outside but through its openings.
bool contains(const glm::vec3& point);
bool overlaps(const glm::vec3& boxMin, const glm::vec3& boxMax);
// The corners, in order around each, of every window and of as much of the doorway as is open.
std::vector<std::array<glm::vec3, 4>> openings();
}  // namespace Lodge
