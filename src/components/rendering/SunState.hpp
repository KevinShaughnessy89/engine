#pragma once

struct SunState {
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f};
    glm::vec3 sunColor{0.0f};
    float lightStrength = 1.0f;  // scales the light on surfaces, not the sun's disc or glow
    glm::vec3 topColor{0.0f};
    glm::vec3 horizonColor{0.0f};
    glm::vec3 bottomColor{0.0f};
    glm::vec3 skyColorAverage{0.0f};
    float intensity = 10.f;
    float ambientStrength = 0.0f;
    float time = 0.0f;
    float elevation = 0.0f;
    // Set by Weather, apart from the values above so the debug panel's edits survive the weather.
    float cloudDimming = 1.0f;  // share of direct sunlight that gets through the clouds
    float cloudAmbient = 1.0f;  // boost to sky light, since clouds spread the sun across the sky

    glm::vec3 directLight() const { return sunColor * lightStrength * cloudDimming; }
    float ambientLight() const { return ambientStrength * cloudAmbient; }
};