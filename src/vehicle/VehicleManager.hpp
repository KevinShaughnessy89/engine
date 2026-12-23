#pragma once

#include <mutex>

#include "core/KeyObserver.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "vehicle/Vehicle.hpp"

// Loads vehicles.json, drives vehicles on the physics thread, and lets the player ride them.
class VehicleManager : public KeyObserver {
   public:
    static constexpr int interactKey = GLFW_KEY_E;
    static constexpr int handbrakeKey = GLFW_KEY_SPACE;
    static constexpr float reach = 2.0f;  // m from the character to the vehicle's middle

    void init();
    // Once a frame, after input and before the camera and the character move.
    void update(float deltaTime);

    // Physics thread only. applyForces goes before the velocities are integrated, publish after the
    // positions are.
    void applyForces(float deltaTime);
    void publish();

    bool isRiding() const { return riddenVehicle != entt::null; }
    bool isRider(entt::entity character) const;
    // The rider's viewpoint in world space.
    const glm::vec3& getEye() const { return eye; }

    // Moves an upright body out of any vehicle in its way. position is of its feet.
    void pushOut(glm::vec3& position, float radius, float height) const;

    // What the interact key would do now; empty for nothing.
    const std::string& getPrompt() const { return prompt; }
    const glm::vec3& getPromptPosition() const { return promptPosition; }

    void renderDebugTab();

    void onKeyEvent(int key, int scancode, int action, int mods) override;
    void onContinuousInput(double deltaTime, const KeyHandling& keyHandler) override;

   private:
    std::vector<VehicleSpec> specs;
    std::mutex mutex;  // guards specs after init, and the parts of Vehicle both threads use
    entt::entity riddenVehicle = entt::null;
    bool interactRequested = false;
    glm::vec2 driveInput{0.0f};  // x right and y forward
    bool handbrakeHeld = false;
    float engineVolume = 0.0f;
    float lastYaw = 0.0f;  // of the ridden vehicle, so the view turns along with it
    glm::vec3 eye{0.0f};
    std::string prompt;
    glm::vec3 promptPosition{0.0f};

    void mount(entt::entity entity);
    void dismount();
};
