#pragma once

#include "core/Config.hpp"
#include "core/PrecompiledHeader.hpp"
#include "entt-main/src/entt/entt.hpp"
#include "vehicle/TireCurve.hpp"

// How a vehicle is built, from vehicles.json. Points are in the model's space, whose origin is the
// center of mass: x right, y up, -z forward. Wheels go front left, front right, rear left, rear right.
struct VehicleSpec {
    std::string name;
    float mass = 400.0f;  // kg, with a rider
    glm::vec3 inertiaHalfExtents{0.45f, 0.35f, 0.85f};  // of a solid box that is as hard to turn
    glm::vec3 boxMin{0.0f};                             // the part that hits things
    glm::vec3 boxMax{0.0f};
    std::array<glm::vec3, 4> hubs{};  // where the wheels sit with the vehicle at rest

    float wheelRadius = 0.345f;
    float wheelInertia = 0.6f;  // kg m^2, for one wheel
    float springRate = 12000.0f;     // N/m at each wheel
    float bumpDamping = 700.0f;      // N s/m while compressing
    float reboundDamping = 1000.0f;  // N s/m while extending
    float travel = 0.2f;             // m from hanging free to the bump stop
    float antiRoll = 4000.0f;        // N/m of difference between left and right

    TireCurve longitudinal;           // against slip ratio
    TireCurve lateral;                // against the tangent of the slip angle
    float cornerGrip = 2.5f;          // sideways grip as a multiple of driving and braking grip
    float loadSensitivity = 0.08f;    // share of grip lost when a tire's load doubles

    float power = 55000.0f;       // W
    float maxTorque = 1150.0f;    // N m at the wheels
    float topSpeed = 31.0f;       // m/s
    float reverseSpeed = 6.0f;    // m/s
    float engineBraking = 150.0f;  // N m on the rear axle off the throttle
    float frontBrake = 900.0f;    // N m on each front wheel
    float rearBrake = 1260.0f;    // N m on the rear axle
    float brakeGrip = 3.0f;       // grip while braking, as a multiple; at 1 those brakes just lock up
    float handbrake = 700.0f;     // N m on the rear axle
    float drag = 0.48f;           // N per (m/s)^2

    float maxSteer = 0.61f;   // radians
    float steerRate = 3.5f;   // radians/s
    float turnInRate = 8.0f;      // full steer per second towards a held key
    float straightenRate = 2.0f;  // and back once it's let go
    float stability = 2000.0f;  // N m per radian/s that the turn rate is off; 0 turns it off
    float riderLean = 200.0f;  // N m the rider's weight adds against a hard turn

    glm::vec3 steeringPivot{0.0f};
    glm::vec3 steeringAxis{0.0f, 1.0f, 0.0f};
    glm::vec3 hips{0.0f};  // of the rider
    glm::vec3 eye{0.0f};

    float restCompression() const {
        return 0.25f * mass * -Config::GRAVITY / springRate;
    }
};

struct Wheel {
    // Set by the main thread.
    float surfaceGrip = 1.0f;
    float rollingDrag = 0.03f;  // share of the load

    // Set by the physics thread.
    float spinSpeed = 0.0f;  // radians/s, positive rolls forward
    float spin = 0.0f;       // radians turned
    float compression = 0.0f;
    float slipRatio = 0.0f;  // both slips lag behind the wheel's motion, see TireCurve::relaxation
    float slipTangent = 0.0f;
    float load = 0.0f;       // N, 0 in the air
    float gripUsed = 0.0f;   // combined slip as a multiple of the peak; above 1 it's sliding
};

// Physics state of one vehicle, on an entity that is never drawn: the parts that are drawn follow
// it. Everything here is guarded by VehicleManager's mutex except where noted.
struct Vehicle {
    int spec = 0;
    entt::entity rider = entt::null;  // only changed while the physics clock is stopped

    float throttle = 0.0f;  // what the rider asks for, 0 to 1
    float brake = 0.0f;     // reverses once stopped
    float wantedSteer = 0.0f;  // -1 left to 1 right
    bool handbrake = false;

    float steer = 0.0f;       // eases towards wantedSteer
    float steerAngle = 0.0f;  // radians, positive to the right
    float lean = 0.0f;        // -1 to 1, the rider's weight shift; positive to the right
    int groundedWheels = 0;
    bool isPlaced = false;  // put down at its spawn point
    bool isFrozen = true;   // no ground loaded under it yet
    std::array<Wheel, 4> wheels{};

    bool wantsPlacing = false;  // asks the physics thread to put it down somewhere, upright
    glm::vec3 placeAt{0.0f};
    float placeYaw = 0.0f;

    // The state after the latest tick, for drawing.
    glm::vec3 position{0.0f};
    glm::mat3 rotation{1.0f};
    glm::vec3 velocity{0.0f};
    glm::vec3 angularVelocity{0.0f};
    std::chrono::steady_clock::time_point tickTime{};

    // Main thread only.
    entt::entity body = entt::null;
    entt::entity steering = entt::null;
    std::array<entt::entity, 4> wheelEntities{entt::null, entt::null, entt::null, entt::null};
    glm::vec2 spawnPosition{0.0f};  // world x and z
    float spawnYaw = 0.0f;
};
