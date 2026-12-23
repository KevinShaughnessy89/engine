#include "vehicle/VehicleManager.hpp"

#include <tracy/Tracy.hpp>

#include "audio/AudioController.hpp"
#include "character/CharacterController.hpp"
#include "collision/MeshCollider.hpp"
#include "collision/TrunkGrid.hpp"
#include "collision/shapes/ColliderFactory.hpp"
#include "collision/shapes/OBB.hpp"
#include "components/collision/ShapeData.hpp"
#include "components/physics/KinematicBody.hpp"
#include "components/physics/PhysicsComponents.hpp"
#include "components/rendering/CameraState.hpp"
#include "components/rendering/Renderable.hpp"
#include "components/rendering/SkeletonComponent.hpp"
#include "components/rendering/ViewState.hpp"
#include "core/Config.hpp"
#include "core/Core.hpp"
#include "core/Game.hpp"
#include "core/KeyHandling.hpp"
#include "environment/ChunkManager.hpp"
#include "environment/SnowTrail.hpp"
#include "environment/Weather.hpp"
#include "imgui.h"
#include "items/ItemManager.hpp"
#include "physics/PhysicsManager.hpp"
#include "rendering/CameraController.hpp"
#include "rendering/DebugState.hpp"
#include "rendering/DisplayManager.hpp"
#include "rendering/ModelLoader.hpp"

void VehicleManager::init() {
    const std::string path = Config::ProjectRootDir + Config::VehiclePath;
    std::ifstream file(path);
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    rapidjson::Document doc;
    doc.Parse(content.c_str(), content.length());
    if (!doc.IsArray()) {
        std::cout << "[VehicleManager] " << path << " is missing or not a JSON array\n";
        return;
    }

    // Whatever an entry leaves out keeps its default.
    auto read = [](const rapidjson::Value& from, const char* key, float& value) {
        if (from.HasMember(key)) value = from[key].GetFloat();
    };
    auto readPoint = [](const rapidjson::Value& from, const char* key, glm::vec3& value) {
        if (!from.HasMember(key)) return;
        for (int i = 0; i < 3; i++) value[i] = from[key][i].GetFloat();
    };
    auto readCurve = [&read](const rapidjson::Value& from, const char* key, TireCurve& curve) {
        if (from.HasMember(key)) {
            read(from[key], "stiffness", curve.stiffness);
            read(from[key], "shape", curve.shape);
            read(from[key], "curvature", curve.curvature);
            read(from[key], "relaxation", curve.relaxation);
        }
        curve.findPeak();
    };

    std::set<std::string> usedModels;
    for (const auto& entry : doc.GetArray()) {
        const std::string modelName = entry["model"].GetString();
        const auto& loaded = ModelRegistry.entities[modelName];
        // One each for the body, the steering, a front wheel and a rear wheel, all left ones.
        if (loaded.size() < 4) {
            std::cout << "[VehicleManager] model \"" << modelName
                      << "\" is not loaded or lacks parts; vehicle skipped\n";
            continue;
        }
        usedModels.insert(modelName);

        VehicleSpec spec;
        spec.name = entry["name"].GetString();
        read(entry, "mass", spec.mass);
        readPoint(entry, "inertiaHalfExtents", spec.inertiaHalfExtents);
        readPoint(entry, "boxMin", spec.boxMin);
        readPoint(entry, "boxMax", spec.boxMax);
        for (int i = 0; i < 4; i++) {
            for (int axis = 0; axis < 3; axis++) {
                spec.hubs[i][axis] = entry["hubs"][i][axis].GetFloat();
            }
        }
        read(entry, "wheelRadius", spec.wheelRadius);
        read(entry, "wheelInertia", spec.wheelInertia);
        read(entry, "springRate", spec.springRate);
        read(entry, "bumpDamping", spec.bumpDamping);
        read(entry, "reboundDamping", spec.reboundDamping);
        read(entry, "travel", spec.travel);
        read(entry, "antiRoll", spec.antiRoll);
        readCurve(entry, "longitudinal", spec.longitudinal);
        readCurve(entry, "lateral", spec.lateral);
        read(entry, "cornerGrip", spec.cornerGrip);
        read(entry, "loadSensitivity", spec.loadSensitivity);
        read(entry, "power", spec.power);
        read(entry, "maxTorque", spec.maxTorque);
        read(entry, "topSpeed", spec.topSpeed);
        read(entry, "reverseSpeed", spec.reverseSpeed);
        read(entry, "engineBraking", spec.engineBraking);
        read(entry, "frontBrake", spec.frontBrake);
        read(entry, "rearBrake", spec.rearBrake);
        read(entry, "brakeGrip", spec.brakeGrip);
        read(entry, "handbrake", spec.handbrake);
        read(entry, "drag", spec.drag);
        if (entry.HasMember("maxSteerDegrees")) {
            spec.maxSteer = glm::radians(entry["maxSteerDegrees"].GetFloat());
        }
        read(entry, "steerRate", spec.steerRate);
        read(entry, "turnInRate", spec.turnInRate);
        read(entry, "straightenRate", spec.straightenRate);
        read(entry, "riderLean", spec.riderLean);
        read(entry, "stability", spec.stability);
        readPoint(entry, "steeringPivot", spec.steeringPivot);
        readPoint(entry, "steeringAxis", spec.steeringAxis);
        spec.steeringAxis = glm::normalize(spec.steeringAxis);
        readPoint(entry, "hips", spec.hips);
        readPoint(entry, "eye", spec.eye);

        Vehicle vehicle;
        vehicle.spec = static_cast<int>(specs.size());
        vehicle.spawnPosition =
            glm::vec2(entry["position"][0].GetFloat(), entry["position"][2].GetFloat());
        vehicle.spawnYaw = glm::radians(entry["yawDegrees"].GetFloat());
        // Out of sight until the ground is there to stand it on.
        vehicle.position =
            glm::vec3(vehicle.spawnPosition.x, -1000.0f, vehicle.spawnPosition.y);

        std::vector<Model*> models;
        for (entt::entity part : loaded) models.push_back(Registry.get<Renderable>(part).model);
        auto createPart = [&vehicle](Model* model) {
            entt::entity part = Registry.create();
            Registry.emplace<Position>(part, vehicle.position, vehicle.position);
            Registry.emplace<Orientation>(part);
            Registry.emplace<Renderable>(part, model, Display.getModelShaderID(),
                                         RenderLayer::Objects, true);
            return part;
        };
        vehicle.body = createPart(models[0]);
        vehicle.steering = createPart(models[1]);
        for (int i = 0; i < 4; i++) vehicle.wheelEntities[i] = createPart(models[i < 2 ? 2 : 3]);

        entt::entity chassis = Registry.create();
        Registry.emplace<ShapeData>(chassis);
        Registry.emplace<Position>(chassis, vehicle.position, vehicle.position);
        Registry.emplace<Orientation>(chassis);
        Registry.emplace<Velocity>(chassis);
        Registry.emplace<Acceleration>(chassis);
        Registry.emplace<InverseMass>(chassis, 1.0f / spec.mass);
        Registry.emplace<Force>(chassis);
        Registry.emplace<Torque>(chassis);
        Registry.emplace<Damping>(chassis, 1.0f, 0.6f);
        Registry.emplace<Sleep>(chassis);
        Registry.emplace<Inertia>(
            chassis, PhysicsManager::boxInertia(spec.inertiaHalfExtents, spec.mass));
        Registry.emplace<ContactMaterial>(chassis, 0.1f, 0.4f, 0.0f);
        OBBData& box = ColliderFactory::addOBB(Registry, chassis);
        GeometricData bounds;
        bounds.min = spec.boxMin;
        bounds.max = spec.boxMax;
        OBB::defineBoundingVolume(box, bounds);
        // That centers the box on the origin, but this one stands off its center of mass.
        box.initialCenter = 0.5f * (spec.boxMin + spec.boxMax);
        for (glm::vec3& corner : box.initialCorners) corner += box.initialCenter;
        Registry.emplace<Vehicle>(chassis, vehicle);

        specs.push_back(spec);
    }

    // The loaded entities only supplied their models, and would otherwise draw at the origin.
    for (const std::string& modelName : usedModels) {
        for (entt::entity entity : ModelRegistry.entities[modelName]) Registry.destroy(entity);
        ModelRegistry.entities[modelName].clear();
    }
}

void VehicleManager::applyForces(float deltaTime) {
    ZoneScoped;
    std::lock_guard lock(mutex);
    std::shared_lock meshLock(MeshCollider::mutex);
    const float gravity = -Config::GRAVITY;

    for (auto [entity, vehicle] : Registry.view<Vehicle>().each()) {
        const VehicleSpec& spec = specs[vehicle.spec];
        auto& position = Registry.get<Position>(entity);
        auto& orientation = Registry.get<Orientation>(entity);
        auto& velocity = Registry.get<Velocity>(entity);
        auto& sleep = Registry.get<Sleep>(entity);

        if (vehicle.wantsPlacing) {
            vehicle.wantsPlacing = false;
            position.current = position.previous = vehicle.position = vehicle.placeAt;
            orientation.rotationMatrix =
                glm::mat3_cast(glm::angleAxis(vehicle.placeYaw, glm::vec3(0.0f, 1.0f, 0.0f)));
            vehicle.rotation = orientation.rotationMatrix;
            Physics.updateIitw(orientation, Registry.get<Inertia>(entity));
            velocity = Velocity{};
            for (Wheel& wheel : vehicle.wheels) wheel.spinSpeed = 0.0f;
            sleep.wake();
        }
        // Its Renderable-less entity is skipped by ShapeUpdater.
        OBB::update(std::get<OBBData>(Registry.get<ShapeData>(entity).data), position, orientation);

        const glm::mat3& axes = orientation.rotationMatrix;
        const glm::vec3 right = axes[0], up = axes[1], forward = -axes[2];
        const float restCompression = spec.restCompression();

        struct Contact {
            bool isTouching = false;
            glm::vec3 normal{0.0f};
            glm::vec3 top{0.0f};  // the hub with the wheel hanging free
            float compression = 0.0f;
            float alignment = 0.0f;  // of the suspension with the normal
            glm::vec3 arm{0.0f};     // from the center of mass to the ground under the wheel
            glm::vec3 along{0.0f}, across{0.0f};  // the way the wheel rolls, and to its right
            float alongSpeed = 0.0f, acrossSpeed = 0.0f;
            float grip = 0.0f;  // N
            glm::vec2 force{0.0f};
        };
        std::array<Contact, 4> contacts{};

        bool hasGround = vehicle.isPlaced;
        for (int i = 0; i < 4 && hasGround; i++) {
            Contact& contact = contacts[i];
            contact.top = position.current +
                          axes * (spec.hubs[i] - glm::vec3(0.0f, restCompression, 0.0f));
            float height;
            hasGround = Chunks.sampleBakedHeight(contact.top.x, contact.top.z, height);
            if (!hasGround) break;
            contact.normal = Chunks.sampleBakedNormal(contact.top.x, contact.top.z);
            float floor;
            if (MeshCollider::findFloor(contact.top, contact.top.y - spec.wheelRadius - spec.travel,
                                        contact.top.y + 0.1f, floor) &&
                floor > height) {
                height = floor;
                contact.normal = glm::vec3(0.0f, 1.0f, 0.0f);
            }
            contact.alignment = glm::dot(contact.normal, up);
            const glm::vec3 ground(contact.top.x, height, contact.top.z);
            if (contact.alignment > 0.3f) {
                contact.compression =
                    (spec.wheelRadius - glm::dot(contact.normal, contact.top - ground)) /
                    contact.alignment;
            }
        }
        if (!hasGround) {
            vehicle.isFrozen = true;
            velocity = Velocity{};
            sleep.isAwake = false;
            continue;
        }
        if (vehicle.isFrozen || vehicle.rider != entt::null) sleep.wake();
        if (vehicle.rider != entt::null) sleep.sleepTimer = 0.0f;
        vehicle.isFrozen = false;
        if (!sleep.isAwake) {
            for (Wheel& wheel : vehicle.wheels) wheel.spinSpeed = 0.0f;
            continue;
        }

        const float speed = glm::dot(velocity.linear, forward);
        float throttle = 0.0f, brake = 0.0f, gear = 1.0f;
        if (speed < 1.0f && vehicle.brake > 0.0f && vehicle.throttle == 0.0f) {
            gear = -1.0f;
            if (speed > -spec.reverseSpeed) throttle = 0.6f * vehicle.brake;
        } else if (speed < -0.5f && vehicle.throttle > 0.0f) {
            brake = vehicle.throttle;
        } else {
            brake = vehicle.brake;
            if (speed < spec.topSpeed) throttle = vehicle.throttle;
        }

        // A key lets go at once, and a turn that ends that suddenly looks like a sideways jolt.
        const float easeStep =
            (vehicle.wantedSteer == 0.0f ? spec.straightenRate : spec.turnInRate) * deltaTime;
        vehicle.steer += glm::clamp(vehicle.wantedSteer - vehicle.steer, -easeStep, easeStep);

        // At speed the bars turn only as far as the front tires can use, plus some to slide with.
        const float wheelbase = spec.hubs[2].z - spec.hubs[0].z;
        const float frontGrip = 0.5f * spec.cornerGrip *
                                (vehicle.wheels[0].surfaceGrip + vehicle.wheels[1].surfaceGrip);
        const float steerLimit = std::min(
            spec.maxSteer, std::atan(wheelbase * gravity * frontGrip / std::max(speed * speed, 1.0f)) +
                               0.8f * std::atan(spec.lateral.peakSlip));
        const float steerStep = spec.steerRate * deltaTime;
        vehicle.steerAngle += glm::clamp(vehicle.steer * steerLimit - vehicle.steerAngle,
                                         -steerStep, steerStep);

        const float restLoad = 0.25f * spec.mass * gravity;
        glm::vec3 force(0.0f), torque(0.0f);
        for (int i = 0; i < 4; i++) {
            vehicle.wheels[i].compression =
                glm::clamp(contacts[i].compression, 0.0f, spec.travel + 0.05f);
        }
        for (int i = 0; i < 4; i++) {
            Contact& contact = contacts[i];
            Wheel& wheel = vehicle.wheels[i];
            wheel.load = 0.0f;
            if (contact.compression <= 0.0f) continue;
            contact.isTouching = true;

            contact.arm = contact.top + up * wheel.compression - contact.normal * spec.wheelRadius -
                          position.current;
            const glm::vec3 pointVelocity =
                velocity.linear + glm::cross(velocity.angular, contact.arm);
            const float compressionSpeed =
                -glm::dot(pointVelocity, contact.normal) / contact.alignment;
            const float damping = compressionSpeed > 0.0f ? spec.bumpDamping : spec.reboundDamping;
            constexpr float bumpStopRate = 80000.0f;  // N/m
            const float opposite = vehicle.wheels[i ^ 1].compression;
            wheel.load = spec.springRate * contact.compression + damping * compressionSpeed +
                         spec.antiRoll * (wheel.compression - opposite) +
                         bumpStopRate * std::max(contact.compression - spec.travel, 0.0f);
            wheel.load = glm::clamp(wheel.load, 0.0f, 12.0f * restLoad);

            const float turn = i < 2 ? vehicle.steerAngle : 0.0f;
            const glm::vec3 heading = forward * std::cos(turn) + right * std::sin(turn);
            contact.along = glm::normalize(heading - contact.normal * glm::dot(heading, contact.normal));
            contact.across = glm::cross(contact.along, contact.normal);
            contact.alongSpeed = glm::dot(pointVelocity, contact.along);
            contact.acrossSpeed = glm::dot(pointVelocity, contact.across);
            // Tires grip a little less per newton the harder they're pressed down.
            const float share = glm::clamp(
                1.0f - spec.loadSensitivity * (wheel.load / restLoad - 1.0f), 0.5f, 1.15f);
            contact.grip = wheel.surfaceGrip * share * wheel.load;
        }

        // A differential: on one rigid axle the rear tires would fight each other in tight turns.
        if (contacts[2].isTouching && contacts[3].isTouching) {
            contacts[2].alongSpeed = contacts[3].alongSpeed =
                0.5f * (contacts[2].alongSpeed + contacts[3].alongSpeed);
        }

        // Wheels are far lighter than the chassis, so they need shorter steps to stay stable.
        constexpr int substeps = 4;
        // A key can't ease off the throttle, and rear tires spinning at full power can't corner.
        constexpr float turningShare = 0.5f;
        const float mostTurningTorque =
            turningShare * (contacts[2].grip + contacts[3].grip) * spec.wheelRadius;
        const float brakeGrip = glm::mix(1.0f, spec.brakeGrip, brake);
        // The same goes for braking.
        constexpr float turningBrakeShare = 0.3f;
        auto easeBrake = [&](float torque, float grip) {
            return glm::mix(torque,
                            std::min(torque, turningBrakeShare * brakeGrip * grip *
                                                 spec.wheelRadius),
                            std::abs(vehicle.steer));
        };
        const float step = deltaTime / substeps;
        auto& wheels = vehicle.wheels;
        for (int substep = 0; substep < substeps; substep++) {
            // Both rear wheels share one axle, driven at constant power by the CVT.
            float axleSpeed = 0.5f * (wheels[2].spinSpeed + wheels[3].spinSpeed);
            float axleTorque =
                gear * throttle *
                std::min(spec.maxTorque, spec.power / std::max(std::abs(axleSpeed), 1.0f));
            axleTorque = glm::mix(axleTorque,
                                  glm::clamp(axleTorque, -mostTurningTorque, mostTurningTorque),
                                  std::abs(vehicle.steer));
            // The front hubs overrun, and only lock in once the rear wheels spin faster.
            glm::vec2 frontTorque(0.0f);
            if (throttle > 0.0f) {
                for (int i = 0; i < 2; i++) {
                    const float overspeed = gear * (0.98f * axleSpeed - wheels[i].spinSpeed);
                    frontTorque[i] = gear * glm::clamp(60.0f * overspeed, 0.0f, 350.0f);
                    axleTorque -= frontTorque[i];
                }
            }

            for (int i = 0; i < 4; i++) {
                Contact& contact = contacts[i];
                Wheel& wheel = wheels[i];
                if (!contact.isTouching) {
                    wheel.slipRatio = wheel.slipTangent = wheel.gripUsed = 0.0f;
                    continue;
                }
                const TireCurve& longitudinal = spec.longitudinal;
                const TireCurve& lateral = spec.lateral;
                const float rollSpeed = wheel.spinSpeed * spec.wheelRadius;
                const float slipSpeed = rollSpeed - contact.alongSpeed;
                const float travelSpeed = std::max(std::abs(contact.alongSpeed), std::abs(rollSpeed));

                // Implicit, so slip settles at its steady value at speed and at a standstill
                // winds up like a spring, which is what holds a parked vehicle on a slope.
                wheel.slipRatio = (wheel.slipRatio + step * slipSpeed / longitudinal.relaxation) /
                                  (1.0f + step * travelSpeed / longitudinal.relaxation);
                wheel.slipTangent =
                    (wheel.slipTangent + step * contact.acrossSpeed / lateral.relaxation) /
                    (1.0f + step * travelSpeed / lateral.relaxation);
                // A sliding tire can't wind up any further.
                const float slowest = std::max(travelSpeed, 1.0f);
                const float mostRatio =
                    std::max(longitudinal.peakSlip, std::abs(slipSpeed) / slowest);
                const float mostTangent =
                    std::max(lateral.peakSlip, std::abs(contact.acrossSpeed) / slowest);
                wheel.slipRatio = glm::clamp(wheel.slipRatio, -mostRatio, mostRatio);
                wheel.slipTangent = glm::clamp(wheel.slipTangent, -mostTangent, mostTangent);

                // Damps that spring at walking pace, or a parked vehicle would rock on its tires.
                const float slowness = 1.0f - glm::smoothstep(0.0f, 3.0f, travelSpeed);
                // Both directions draw on the same grip, each measured against its own peak.
                const glm::vec2 slip(
                    (wheel.slipRatio + 0.08f * slowness * slipSpeed) / longitudinal.peakSlip,
                    wheel.slipTangent / lateral.peakSlip + 0.4f * slowness * contact.acrossSpeed);
                wheel.gripUsed = glm::length(slip);
                const float combined = std::max(wheel.gripUsed, 1e-6f);
                const glm::vec2 tireForce(
                    brakeGrip * contact.grip * longitudinal.at(combined * longitudinal.peakSlip) *
                        slip.x / combined,
                    -contact.grip * spec.cornerGrip * lateral.at(combined * lateral.peakSlip) *
                        slip.y / combined);
                contact.force += tireForce / static_cast<float>(substeps);
                (i < 2 ? frontTorque[i] : axleTorque) -= tireForce.x * spec.wheelRadius;
            }

            // Brakes and drag take off speed but never turn a wheel backwards.
            auto slow = [](float spinSpeed, float most) {
                return spinSpeed - glm::clamp(spinSpeed, -most, most);
            };
            auto dragTorque = [&](int i) {
                return wheels[i].rollingDrag * wheels[i].load * spec.wheelRadius;
            };
            for (int i = 0; i < 2; i++) {
                const float turned =
                    wheels[i].spinSpeed + frontTorque[i] * step / spec.wheelInertia;
                const float frontBrake = easeBrake(spec.frontBrake * brake, contacts[i].grip);
                wheels[i].spinSpeed =
                    slow(turned, (frontBrake + dragTorque(i)) * step / spec.wheelInertia);
            }
            const float axleInertia = 3.0f * spec.wheelInertia;  // two wheels and the drivetrain
            float axleBrake = spec.rearBrake * brake;
            if (throttle == 0.0f) axleBrake += spec.engineBraking;
            axleBrake = easeBrake(axleBrake, contacts[2].grip + contacts[3].grip);
            axleBrake += dragTorque(2) + dragTorque(3);
            if (vehicle.handbrake) axleBrake += spec.handbrake;
            axleSpeed = slow(axleSpeed + axleTorque * step / axleInertia,
                             axleBrake * step / axleInertia);
            wheels[2].spinSpeed = wheels[3].spinSpeed = axleSpeed;
        }

        float sideForce = 0.0f;
        vehicle.groundedWheels = 0;
        for (int i = 0; i < 4; i++) {
            const Contact& contact = contacts[i];
            wheels[i].spin = std::fmod(wheels[i].spin + wheels[i].spinSpeed * deltaTime,
                                       glm::two_pi<float>());
            if (!contact.isTouching) continue;
            vehicle.groundedWheels++;
            const glm::vec3 normalForce = contact.normal * wheels[i].load;
            const glm::vec3 tireForce =
                contact.along * contact.force.x + contact.across * contact.force.y;
            force += normalForce + tireForce;
            torque += glm::cross(contact.arm, normalForce);
            // The suspension arms carry the tires' push in higher up than the ground.
            constexpr float rollCenterHeight = 0.4f;
            torque += glm::cross(contact.arm + up * rollCenterHeight, tireForce);
            sideForce += contact.force.y;
        }
        force -= spec.drag * glm::length(velocity.linear) * velocity.linear;

        // Turning faster than the tires can sustain washes out the front ones and stalls the turn.
        if (vehicle.rider != entt::null && !vehicle.handbrake && vehicle.groundedWheels > 0) {
            const float pace = std::abs(speed);
            float grip = 0.0f;
            for (const Wheel& wheel : wheels) grip += 0.25f * wheel.surfaceGrip;
            const float mostTurnRate =
                std::min(0.95f * grip * spec.cornerGrip * gravity / std::max(pace, 1.0f),
                         pace * std::tan(spec.maxSteer) / wheelbase);
            const float wantedRate = (speed < 0.0f ? -1.0f : 1.0f) * vehicle.steer * mostTurnRate;
            const float turnRate = -glm::dot(velocity.angular, up);  // positive to the right
            const float mostTorque = 0.5f * spec.stability * grip;
            const float share = glm::smoothstep(3.0f, 8.0f, pace) * 0.25f * vehicle.groundedWheels;
            torque -= up * (share * glm::clamp(spec.stability * (wantedRate - turnRate),
                                               -mostTorque, mostTorque));
        }

        const float lean =
            vehicle.rider != entt::null && vehicle.groundedWheels > 0
                ? glm::clamp(sideForce / (0.6f * spec.mass * gravity), -1.0f, 1.0f)
                : 0.0f;
        vehicle.lean += (lean - vehicle.lean) * (1.0f - std::exp(-6.0f * deltaTime));
        torque += forward * (spec.riderLean * vehicle.lean);

        Registry.get<Force>(entity).accumulated += force;
        Registry.get<Torque>(entity).worldTorqueAccumulated += torque;
    }
}

void VehicleManager::publish() {
    std::lock_guard lock(mutex);
    for (auto [entity, vehicle] : Registry.view<Vehicle>().each()) {
        const auto& velocity = Registry.get<Velocity>(entity);
        vehicle.position = Registry.get<Position>(entity).current;
        vehicle.rotation = Registry.get<Orientation>(entity).rotationMatrix;
        vehicle.velocity = velocity.linear;
        vehicle.angularVelocity = velocity.angular;
        vehicle.tickTime = std::chrono::steady_clock::now();
    }
}

void VehicleManager::update(float deltaTime) {
    ZoneScoped;
    bool wantsInteraction = std::exchange(interactRequested, false);
    prompt.clear();

    auto& view = Registry.get<ViewState>(CameraController::activeCamera);
    auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    const bool isFree =
        Registry.get<CameraState>(CameraController::activeCamera).cameraMode == CameraMode::FREE;
    if (isRiding() && wantsInteraction && !isFree) {
        dismount();
        wantsInteraction = false;  // or it would get straight back on
    }

    entt::entity nearest = entt::null;
    bool isNearestUpright = true;
    float nearestDistance = reach;
    float wantedVolume = 0.0f;
    for (auto [entity, vehicle] : Registry.view<Vehicle>().each()) {
        const VehicleSpec& spec = specs[vehicle.spec];
        const float restHeight = spec.wheelRadius - spec.hubs[0].y;
        glm::vec3 position, velocity, angularVelocity;
        glm::mat3 rotation;
        std::array<Wheel, 4> wheels;
        float steerAngle, age;
        {
            std::lock_guard lock(mutex);
            // Stands it on the ground at first, and again if new terrain comes up over it.
            float ground;
            const glm::vec2 spot = vehicle.isPlaced
                                       ? glm::vec2(vehicle.position.x, vehicle.position.z)
                                       : vehicle.spawnPosition;
            if (!vehicle.wantsPlacing && Chunks.sampleBakedHeight(spot.x, spot.y, ground) &&
                (!vehicle.isPlaced || vehicle.position.y < ground - 0.3f)) {
                const glm::vec3 facing = -vehicle.rotation[2];
                vehicle.placeYaw =
                    vehicle.isPlaced ? std::atan2(-facing.x, -facing.z) : vehicle.spawnYaw;
                vehicle.placeAt = glm::vec3(spot.x, ground + restHeight + 0.15f, spot.y);
                vehicle.wantsPlacing = true;
                vehicle.isPlaced = true;
            }

            const bool isRidden = entity == riddenVehicle;
            vehicle.throttle = isRidden ? std::max(driveInput.y, 0.0f) : 0.0f;
            vehicle.brake = isRidden ? std::max(-driveInput.y, 0.0f) : 0.0f;
            vehicle.wantedSteer = isRidden ? driveInput.x : 0.0f;
            vehicle.handbrake = !isRidden || handbrakeHeld;  // left parked

            for (int i = 0; i < 4; i++) {
                const glm::vec3 hub = vehicle.position + vehicle.rotation * spec.hubs[i];
                if (!Chunks.sampleBakedHeight(hub.x, hub.z, ground)) continue;
                const float aboveSea =
                    DebugState::showWater ? ground - DebugState::seaLevel : 1.0e9f;
                // Scree starts at about that slope, as for footsteps.
                const bool isStony = Chunks.sampleBakedNormal(hub.x, hub.z).y < 0.81f;
                const float snow = SnowTrail::fallenDepth(hub.x, hub.z, ground);
                Wheel& wheel = vehicle.wheels[i];
                wheel.surfaceGrip = (isStony ? 1.13f : 1.0f) - 0.27f * Weather::wetness;
                wheel.surfaceGrip =
                    glm::mix(wheel.surfaceGrip, 0.43f, glm::smoothstep(0.0f, 0.08f, snow));
                wheel.rollingDrag = 0.03f + 0.3f * snow;
                if (aboveSea < 0.0f) {
                    wheel.surfaceGrip = 0.67f;
                    wheel.rollingDrag = 0.03f + 0.5f * std::min(-aboveSea, 1.0f);
                }
            }

            position = vehicle.position;
            rotation = vehicle.rotation;
            velocity = vehicle.velocity;
            angularVelocity = vehicle.angularVelocity;
            wheels = vehicle.wheels;
            steerAngle = vehicle.steerAngle;
            age = std::chrono::duration<float>(std::chrono::steady_clock::now() - vehicle.tickTime)
                      .count();
        }

        // Carried forward from the last tick to now, or it would judder against the frame rate.
        age = glm::clamp(age, 0.0f, 1.0f / 60.0f);
        position += velocity * age;
        const float turnRate = glm::length(angularVelocity);
        if (turnRate > 1e-4f) {
            rotation =
                glm::mat3_cast(glm::angleAxis(turnRate * age, angularVelocity / turnRate)) * rotation;
        }

        auto placePart = [](entt::entity part, const glm::vec3& at, const glm::mat3& turned) {
            auto& partPosition = Registry.get<Position>(part);
            partPosition.previous = partPosition.current;
            partPosition.current = at;
            Registry.get<Orientation>(part).rotationMatrix = turned;
        };
        const glm::mat3 barTurn = glm::mat3_cast(glm::angleAxis(-steerAngle, spec.steeringAxis));
        placePart(vehicle.body, position, rotation);
        placePart(vehicle.steering, position + rotation * spec.steeringPivot, rotation * barTurn);
        for (int i = 0; i < 4; i++) {
            glm::vec3 hub = spec.hubs[i];
            hub.y += wheels[i].compression - spec.restCompression();
            const glm::quat steered =
                glm::angleAxis(i < 2 ? -steerAngle : 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::quat rolled = glm::angleAxis(
                -(wheels[i].spin + wheels[i].spinSpeed * age), glm::vec3(1.0f, 0.0f, 0.0f));
            // The model is a left wheel, so the right ones are turned to face outwards.
            const glm::quat outward =
                glm::angleAxis(hub.x > 0.0f ? glm::pi<float>() : 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
            placePart(vehicle.wheelEntities[i], position + rotation * hub,
                      rotation * glm::mat3_cast(steered * rolled * outward));
        }

        if (entity == riddenVehicle) {
            const glm::vec3 facing = -rotation[2];
            // Holding the brake drives it backwards once it has stopped, as in applyForces.
            const bool isReversing = driveInput.y < 0.0f && glm::dot(velocity, facing) < 1.0f;
            if (driveInput.y > 0.0f) wantedVolume = 0.5f;
            if (isReversing) wantedVolume = 0.3f;
            if (glm::length(glm::vec2(facing.x, facing.z)) > 0.2f) {
                const float yaw = std::atan2(-facing.x, -facing.z);
                if (!isFree) view.yaw += std::remainder(yaw - lastYaw, glm::two_pi<float>());
                lastYaw = yaw;
            }

            // Feet level with the tires' bottoms puts a standing character's hips on the seat.
            body.position = position + rotation * glm::vec3(spec.hips.x, -restHeight, spec.hips.z);
            body.previousPosition = body.targetPosition = body.position;
            body.velocity = velocity;
            body.orientation = glm::normalize(glm::quat_cast(rotation));
            body.deltaPos = glm::vec3(0.0f);
            body.moveInput = glm::ivec2(0);
            body.jumpRequested = false;
            body.isGrounded = body.wasGrounded = true;
            Registry.get<SkeletonComponent>(CharacterController::activeCharacter)
                .pendingRootMotion = glm::vec3(0.0f);

            eye = position + rotation * spec.eye;
            continue;
        }

        const glm::vec3 away = position - body.position;
        const glm::vec2 level(away.x, away.z);
        const glm::vec2 ahead(view.forward.x, view.forward.z);
        const float distance = glm::length(level);
        if (isRiding() || isFree || distance > nearestDistance || std::abs(away.y) > 2.0f) continue;
        if (glm::dot(ahead, level) < 0.3f * distance * glm::length(ahead)) continue;
        if (glm::length(velocity) > 3.0f) continue;
        nearest = entity;
        nearestDistance = distance;
        isNearestUpright = rotation[1].y > 0.4f;
        promptPosition = position + glm::vec3(0.0f, 1.0f, 0.0f);
    }

    // Comes in fast and dies away slower, so tapping the throttle doesn't chop the sound up.
    const float volumeStep = deltaTime * (wantedVolume > engineVolume ? 5.0f : 1.2f);
    engineVolume += glm::clamp(wantedVolume - engineVolume, -volumeStep, volumeStep);
    AudioController::setLoopVolume("engine", engineVolume);

    // Items share the key, and go first.
    if (nearest == entt::null || Items.getTarget() != entt::null || !Items.getPrompt().empty()) {
        return;
    }
    auto& vehicle = Registry.get<Vehicle>(nearest);
    prompt = isNearestUpright ? "E (drive)" : "E (flip)";
    if (!wantsInteraction) return;
    if (isNearestUpright) {
        mount(nearest);
        return;
    }
    std::lock_guard lock(mutex);
    const glm::vec3 facing = -vehicle.rotation[2];
    vehicle.placeYaw = std::atan2(-facing.x, -facing.z);
    vehicle.placeAt = vehicle.position + glm::vec3(0.0f, 0.5f, 0.0f);
    vehicle.wantsPlacing = true;
}

void VehicleManager::mount(entt::entity entity) {
    auto& vehicle = Registry.get<Vehicle>(entity);
    // Collision reads the rider to keep the two apart.
    if (Game::clock240) Game::clock240->stop();
    vehicle.rider = CharacterController::activeCharacter;
    if (Game::clock240 && !Game::paused) Game::clock240->start();
    riddenVehicle = entity;
    prompt.clear();

    const glm::vec3 facing = -vehicle.rotation[2];
    lastYaw = std::atan2(-facing.x, -facing.z);
    Registry.get<ViewState>(CameraController::activeCamera).yaw = lastYaw;

    auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    body.airVelocity = body.landingVelocity = glm::vec3(0.0f);
    body.landingCarryRemaining = body.verticalVelocity = 0.0f;
    body.travelYaw = body.travelYawTarget = 0.0f;
    body.leftFootContact = body.rightFootContact = false;
    // The rest of the riding state is filled in by the next update, from the vehicle's position.
    update(0.0f);
}

void VehicleManager::dismount() {
    auto& vehicle = Registry.get<Vehicle>(riddenVehicle);
    if (Game::clock240) Game::clock240->stop();
    vehicle.rider = entt::null;
    if (Game::clock240 && !Game::paused) Game::clock240->start();
    riddenVehicle = entt::null;

    auto& body = Registry.get<KinematicBody>(CharacterController::activeCharacter);
    const glm::mat3 turn =
        glm::mat3_cast(glm::angleAxis(lastYaw, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 from = Registry.get<Position>(vehicle.body).current;
    const std::shared_ptr<const TrunkGrid> trunks = TrunkGrid::current();
    glm::vec3 best = body.position;
    // Left as you'd get off an ATV, or wherever there's room.
    for (const glm::vec3& side : {glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f),
                                  glm::vec3(0.0f, 0.0f, 1.5f), glm::vec3(0.0f, 0.0f, -1.5f)}) {
        glm::vec3 spot = from + turn * side;
        float ground;
        if (!Chunks.sampleBakedHeight(spot.x, spot.z, ground)) continue;
        float floor;
        if (MeshCollider::findFloor(spot, spot.y - 1.0f, spot.y + 0.3f, floor)) {
            ground = std::max(ground, floor);
        }
        if (std::abs(ground - body.position.y) > 1.5f) continue;
        spot.y = ground + 0.05f;
        if (trunks && !trunks->findNear(spot, body.colliderRadius).empty()) continue;
        const glm::vec3 reached = MeshCollider::slide(glm::vec3(from.x, spot.y, from.z), spot,
                                                      body.colliderRadius, body.colliderHeight, true)
                                      .position;
        if (glm::distance(glm::vec2(reached.x, reached.z), glm::vec2(spot.x, spot.z)) > 0.2f) {
            continue;
        }
        best = spot;
        break;
    }
    body.position = body.previousPosition = body.targetPosition = best;
    body.airVelocity = glm::vec3(vehicle.velocity.x, 0.0f, vehicle.velocity.z);
    const float speed = glm::length(body.airVelocity);
    if (speed > 6.0f) body.airVelocity *= 6.0f / speed;
    body.verticalVelocity = 0.0f;
    body.isGrounded = body.wasGrounded = false;
}

bool VehicleManager::isRider(entt::entity character) const {
    return isRiding() && Registry.get<Vehicle>(riddenVehicle).rider == character;
}

void VehicleManager::pushOut(glm::vec3& position, float radius, float height) const {
    for (auto [entity, vehicle] : Registry.view<Vehicle>().each()) {
        const VehicleSpec& spec = specs[vehicle.spec];
        const glm::vec3& origin = Registry.get<Position>(vehicle.body).current;
        const glm::mat3& axes = Registry.get<Orientation>(vehicle.body).rotationMatrix;
        const glm::vec3 center = origin + axes * (0.5f * (spec.boxMin + spec.boxMax));
        const glm::vec3 middle(position.x,
                               glm::clamp(center.y, position.y + radius,
                                          std::max(position.y + height - radius, position.y + radius)),
                               position.z);
        const glm::vec3 local = glm::transpose(axes) * (middle - origin);
        const glm::vec3 closest = glm::clamp(local, spec.boxMin, spec.boxMax);
        glm::vec3 away = middle - (origin + axes * closest);
        float overlap = radius - glm::length(away);
        if (overlap <= 0.0f) continue;
        if (closest == local) {
            // Inside the box, so out through whichever side is nearest.
            const glm::vec3 boxCenter = 0.5f * (spec.boxMin + spec.boxMax);
            const glm::vec3 inside = 0.5f * (spec.boxMax - spec.boxMin) - glm::abs(local - boxCenter);
            const int axis = inside.x < inside.z ? 0 : 2;
            away = axes[axis] * (local[axis] < boxCenter[axis] ? -1.0f : 1.0f);
            overlap = inside[axis] + radius;
        }
        const glm::vec2 level(away.x, away.z);
        if (glm::length(level) < 1e-4f) continue;
        const glm::vec2 push = glm::normalize(level) * overlap;
        position.x += push.x;
        position.z += push.y;
    }
}

void VehicleManager::onKeyEvent(int key, int scancode, int action, int mods) {
    if (key != interactKey || action != GLFW_PRESS) return;
    if (Game::state != GameState::RUNNING || Game::paused) return;
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    interactRequested = true;
}

void VehicleManager::onContinuousInput(double deltaTime, const KeyHandling& keyHandler) {
    driveInput = glm::vec2(0.0f);
    handbrakeHeld = false;
    // The free camera uses the same keys.
    if (!isRiding() || ImGui::GetIO().WantCaptureKeyboard ||
        Registry.get<CameraState>(CameraController::activeCamera).cameraMode == CameraMode::FREE) {
        return;
    }
    driveInput.x = static_cast<float>(keyHandler.isKeyPressed(GLFW_KEY_D)) -
                   static_cast<float>(keyHandler.isKeyPressed(GLFW_KEY_A));
    driveInput.y = static_cast<float>(keyHandler.isKeyPressed(GLFW_KEY_W)) -
                   static_cast<float>(keyHandler.isKeyPressed(GLFW_KEY_S));
    handbrakeHeld = keyHandler.isKeyPressed(handbrakeKey);
}

void VehicleManager::renderDebugTab() {
    std::lock_guard lock(mutex);
    for (auto [entity, vehicle] : Registry.view<Vehicle>().each()) {
        VehicleSpec& spec = specs[vehicle.spec];
        ImGui::PushID(static_cast<int>(entt::to_integral(entity)));
        ImGui::SeparatorText(spec.name.c_str());
        ImGui::Text("Speed: %.0f km/h", 3.6f * glm::length(vehicle.velocity));
        if (ImGui::BeginTable("wheels", 6, ImGuiTableFlags_Borders)) {
            for (const char* heading :
                 {"Wheel", "Load (N)", "Slip Ratio", "Slip Angle", "Grip Used", "Surface Grip"}) {
                ImGui::TableSetupColumn(heading);
            }
            ImGui::TableHeadersRow();
            const char* names[] = {"Front left", "Front right", "Rear left", "Rear right"};
            for (int i = 0; i < 4; i++) {
                const Wheel& wheel = vehicle.wheels[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(names[i]);
                ImGui::TableNextColumn();
                ImGui::Text("%.0f", wheel.load);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", wheel.slipRatio);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f", glm::degrees(std::atan(wheel.slipTangent)));
                ImGui::TableNextColumn();
                ImGui::Text("%.0f%%%s", 100.0f * wheel.gripUsed,
                            wheel.gripUsed > 1.0f ? " sliding" : "");
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", wheel.surfaceGrip);
            }
            ImGui::EndTable();
        }

        for (bool isLongitudinal : {true, false}) {
            TireCurve& curve = isLongitudinal ? spec.longitudinal : spec.lateral;
            ImGui::PushID(isLongitudinal);
            std::array<float, 101> samples;
            for (int i = 0; i <= 100; i++) samples[i] = curve.at(0.01f * i);
            ImGui::Text("%s, peak at %.2f", isLongitudinal ? "Slip ratio 0 to 1"
                                                           : "Tangent of slip angle 0 to 1",
                        curve.peakSlip);
            ImGui::PlotLines("##curve", samples.data(), static_cast<int>(samples.size()), 0, nullptr,
                             0.0f, 1.1f, ImVec2(0.0f, 80.0f));
            bool changed = ImGui::SliderFloat("Stiffness", &curve.stiffness, 2.0f, 40.0f);
            changed |= ImGui::SliderFloat("Shape", &curve.shape, 1.0f, 2.0f);
            changed |= ImGui::SliderFloat("Curvature", &curve.curvature, -2.0f, 0.95f);
            if (changed) curve.findPeak();
            ImGui::SliderFloat("Relaxation (m)", &curve.relaxation, 0.1f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::PopID();
        }
        ImGui::SliderFloat("Corner Grip", &spec.cornerGrip, 0.5f, 4.0f);
        ImGui::SliderFloat("Turn-in Rate (1/s)", &spec.turnInRate, 1.0f, 20.0f);
        ImGui::SliderFloat("Straighten Rate (1/s)", &spec.straightenRate, 0.5f, 20.0f);
        ImGui::SliderFloat("Stability", &spec.stability, 0.0f, 5000.0f, "%.0f");
        ImGui::SliderFloat("Power (W)", &spec.power, 5000.0f, 100000.0f, "%.0f");
        ImGui::SliderFloat("Brake Grip", &spec.brakeGrip, 1.0f, 5.0f);
        ImGui::SliderFloat("Top Speed (m/s)", &spec.topSpeed, 5.0f, 45.0f);
        ImGui::SliderFloat("Bump Damping", &spec.bumpDamping, 100.0f, 3000.0f, "%.0f");
        ImGui::SliderFloat("Rebound Damping", &spec.reboundDamping, 100.0f, 3000.0f, "%.0f");
        ImGui::SliderFloat("Anti-roll (N/m)", &spec.antiRoll, 0.0f, 15000.0f, "%.0f");
        ImGui::SliderFloat("Rider Lean (N m)", &spec.riderLean, 0.0f, 500.0f, "%.0f");
        ImGui::PopID();
    }
}
