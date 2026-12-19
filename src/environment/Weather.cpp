#include "environment/Weather.hpp"

#include <glm/gtc/random.hpp>

#include "audio/AudioController.hpp"
#include "components/rendering/SunState.hpp"
#include "core/Core.hpp"
#include "rendering/ModelLoader.hpp"

namespace Weather {

void setType(Type newType) {
    type = newType;
    timeUntilChange =
        type == Type::Sunny ? glm::linearRand(180.0f, 400.0f) : glm::linearRand(120.0f, 250.0f);
}

void update(float deltaTime) {
    deltaTime = std::min(deltaTime, 0.1f);  // one long frame shouldn't skip a transition
    time = std::fmod(time + deltaTime, 3600.0f);

    if (changesOnItsOwn) {
        timeUntilChange -= deltaTime;
        if (timeUntilChange <= 0.0f) {
            const Type next = glm::linearRand(0.0f, 1.0f) < 0.5f ? Type::Rain : Type::Snow;
            setType(type == Type::Sunny ? next : Type::Sunny);
        }
    }

    const float overcastStep = deltaTime / transitionTime;
    overcast += type == Type::Sunny ? -overcastStep : overcastStep;
    overcast = glm::clamp(overcast, 0.0f, 1.0f);
    // Rain turns to snow through sleet, and before anything falls if the sky was clear.
    if (type != Type::Sunny) {
        snowShare += type == Type::Snow ? 2.0f * overcastStep : -2.0f * overcastStep;
        snowShare = glm::clamp(snowShare, 0.0f, 1.0f);
    }
    // The clouds close over before the first drops, and break up only after the last.
    const float falling = glm::smoothstep(0.6f, 1.0f, overcast);
    rain = rainStrength * falling * (1.0f - snowShare);
    snow = snowStrength * falling * snowShare;

    const bool melting = snow <= 0.0f && snowDepth > 0.0f;
    const float depthPerMinute =
        snow > 0.0f ? snow * snowfallRate : -(1.0f + 2.0f * rain) * meltRate;
    snowDepth = glm::clamp(snowDepth + depthPerMinute * deltaTime / 60.0f, 0.0f, deepestSnow);
    snowCover = std::min(snowDepth / 0.06f, 1.0f);

    // Melting snow soaks the ground too.
    const float soaking = std::max(rain, melting ? 0.4f : 0.0f);
    wetness += soaking > 0.0f ? soaking * deltaTime / wettingTime : -deltaTime / dryingTime;
    wetness = glm::clamp(wetness, 0.0f, 1.0f);

    // Blows the way the grass leans (WIND_DIRECTION in grassBlades.comp), in slow gusts.
    const glm::vec2 windDirection = glm::normalize(glm::vec2(1.0f, 0.4f));
    const float gust = 1.0f + 0.35f * std::sin(time * 0.7f) + 0.2f * std::sin(time * 1.9f);
    const glm::vec2 wind = windDirection * windSpeed * gust;
    rainVelocity = glm::vec3(wind.x, -9.0f, wind.y);
    const glm::vec3 snowVelocity(wind.x, -1.4f, wind.y);
    const float wrap = fallBoxSize * fallSpeedFractions;
    rainFallen = glm::mod(rainFallen + rainVelocity * deltaTime, wrap);
    snowFallen = glm::mod(snowFallen + snowVelocity * deltaTime, wrap);

    AudioController::setLoopVolume("rain", rain * rainVolume);
    AudioController::setLoopVolume("snow", snow * snowVolume);

    SunState& sun = Registry.get<SunState>(ModelRegistry.getEntity("sun"));
    sun.cloudDimming = glm::mix(1.0f, 0.08f, overcast);
    sun.cloudAmbient = glm::mix(1.0f, 2.0f, overcast);
}

}  // namespace Weather
