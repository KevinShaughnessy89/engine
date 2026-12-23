#pragma once

#include <cmath>
#include <numbers>

#include "components/rendering/SunState.hpp"
#include "entt-main/src/entt/entt.hpp"

class SunHelper {
   public:
    static float radius;
    static float intensity;
    static float distance;

    // 0 to 1 through the day: 0 is midnight, 0.5 is noon.
    inline static float timeOfDay = 0.3f;
    static constexpr float dayDuration = 7200.0f;  // seconds for a full day/night cycle; slower means fewer shadow redraws

    static void advanceTime(float deltaTime) {
        timeOfDay = std::fmod(timeOfDay + deltaTime / dayDuration, 1.0f);
    }

    static void updateSunState(SunState& sunState) {
        updateSunPosition(sunState.position, sunState.elevation);
        calculateSunOrientation(sunState.elevation, sunState.direction);
        calculateSunColor(sunState.sunColor, sunState.elevation);
        calculateSkyColors(sunState.topColor, sunState.horizonColor, sunState.bottomColor,
                           sunState.skyColorAverage, sunState.position);
        calculateAmbientStrength(sunState.ambientStrength, sunState.elevation);
        // Outshines the sky by day. Sky light comes from all around, so too much of it flattens
        // every slope.
        sunState.lightStrength =
            glm::mix(1.0f, 2.0f, glm::smoothstep(0.1f, 0.5f, sunState.elevation));
        sunState.intensity = intensity;
        sunState.time = timeOfDay;
    }

    static void calculateSunOrientation(float& elevation, glm::vec3& sunDirection) {
        float sunAngle = timeOfDay * 2.0f * 3.14159f - 3.14159f / 2.0f;

        float heightComponent = sin(sunAngle);
        float horizontalComponent = cos(sunAngle);

        sunDirection = glm::vec3(heightComponent * 0.80f, elevation, horizontalComponent * 0.3f);
    }

    static void calculateSunColor(glm::vec3& color, float elevation) {
        static const glm::vec3 horizonColor(1.0f, 0.32f, 0.08f);
        static const glm::vec3 goldenColor(1.0f, 0.62f, 0.32f);
        static const glm::vec3 dayColor(1.0f, 0.95f, 0.8f);

        // Low sun crosses more air and reddens; fades out below the horizon instead of popping.
        glm::vec3 hue =
            glm::mix(horizonColor, goldenColor, glm::smoothstep(-0.02f, 0.1f, elevation));
        hue = glm::mix(hue, dayColor, glm::smoothstep(0.1f, 0.3f, elevation));
        color = hue * glm::smoothstep(-0.1f, 0.02f, elevation);
    }

    static void calculateAmbientStrength(float& ambientStrength, float elevation) {
        // Lower by day because the day sky itself is far brighter.
        float dayAmbient = 0.2f;
        float nightAmbient = 0.35f;

        ambientStrength =
            glm::mix(nightAmbient, dayAmbient, glm::smoothstep(0.1f, 0.5f, elevation));
    }

    static void calculateSkyColors(glm::vec3& top, glm::vec3& horizon, glm::vec3& bottom,
                                   glm::vec3& average, const glm::vec3& sunPosition) {
        struct SkyKey {
            float altitude;  // sun altitude in degrees
            glm::vec3 top, horizon, bottom;
        };
        // Kept cool and muted: sky.frag adds the warm sunrise/sunset glow on the sun's side only.
        static const SkyKey keys[] = {
            {-18.0f, {0.005f, 0.005f, 0.015f}, {0.015f, 0.015f, 0.04f}, {0.0f, 0.0f, 0.02f}},
            {-10.0f, {0.012f, 0.018f, 0.05f}, {0.035f, 0.04f, 0.085f}, {0.01f, 0.012f, 0.035f}},
            {-4.0f, {0.035f, 0.065f, 0.16f}, {0.16f, 0.15f, 0.24f}, {0.05f, 0.06f, 0.11f}},
            {0.0f, {0.08f, 0.15f, 0.34f}, {0.4f, 0.37f, 0.42f}, {0.15f, 0.17f, 0.24f}},
            {6.0f, {0.13f, 0.3f, 0.62f}, {0.62f, 0.64f, 0.7f}, {0.32f, 0.42f, 0.55f}},
            {15.0f, {0.15f, 0.42f, 0.85f}, {0.56f, 0.73f, 0.92f}, {0.39f, 0.62f, 0.86f}},
            {22.0f, {0.15f, 0.45f, 0.9f}, {0.55f, 0.75f, 0.95f}, {0.4f, 0.65f, 0.9f}},
        };
        constexpr int keyCount = static_cast<int>(std::size(keys));

        float altitude = glm::degrees(std::asin(glm::normalize(sunPosition).y));
        int i = 0;
        while (i < keyCount - 2 && altitude > keys[i + 1].altitude) i++;
        float t = glm::smoothstep(keys[i].altitude, keys[i + 1].altitude, altitude);

        top = glm::mix(keys[i].top, keys[i + 1].top, t);
        horizon = glm::mix(keys[i].horizon, keys[i + 1].horizon, t);
        bottom = glm::mix(keys[i].bottom, keys[i + 1].bottom, t);
        average = (top + horizon + bottom) / 3.0f;
    }

    static void updateSunPosition(glm::vec3& sunPosition, float& elevation) {
        float theta = timeOfDay * 2.0f * std::numbers::pi_v<float> - 3.14159f / 2;

        float a = distance;         // horizontal range (east-west)
        float b = distance * 0.8f;  // depth range (north-south), optional for tilt
        // 33 degrees up at noon: low enough for slopes to stay half lit, half shaded all day.
        float h = distance * 0.52f;

        sunPosition.x = a * cos(theta);
        sunPosition.y = h * sin(theta);  // highest at noon
        sunPosition.z = b * sin(theta);

        // Only sets the colors and ambient light, so it follows the time of day and not the height.
        elevation = 0.8f * sin(theta);
    }

    static glm::mat4 calculateModelMatrix(const glm::vec3& sunPosition) {
        glm::mat4 model = glm::mat4(1.0f);
        model = glm::translate(model, sunPosition);
        model = glm::scale(model, glm::vec3(radius));

        return model;
    }
};

inline float SunHelper::intensity = 10.0f;
inline float SunHelper::distance = 1000.f;
inline float SunHelper::radius = 50.f;
