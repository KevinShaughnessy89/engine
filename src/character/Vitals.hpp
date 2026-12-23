#pragma once

// The player's health, hunger and warmth, as a component. CharacterController::updateVitals() runs it.
struct Vitals {
    static constexpr float maxHealth = 100.0f;
    static constexpr float maxHunger = 100.0f;
    static constexpr float healthyTemperature = 37.0f;  // degrees C, as are the two below
    static constexpr float harmfulTemperature = 32.0f;  // colder than this costs health
    static constexpr float lowestTemperature = 28.0f;

    float health = maxHealth;
    float hunger = 0.0f;  // percent; at 100 the player starves
    float coreTemperature = healthyTemperature;
    float soaked = 0.0f;  // 0 dry to 1 wet through, which ruins clothing's insulation
    float pace = 0.0f;    // m/s over the ground, smoothed
    float climb = 0.0f;   // m/s upwards, smoothed

    // Percent, for the HUD.
    float warmth() const {
        return 100.0f * (coreTemperature - lowestTemperature) /
               (healthyTemperature - lowestTemperature);
    }

    // Tuned live from the debug panel's Player tab.
    static inline bool hungerEnabled = true;
    static inline float hungerFillTime = 1200.0f;  // s, from 0 to 100%
    static inline float starvationDamage = 0.2f;   // health lost per minute at 100% hunger

    static inline bool coldEnabled = true;
    static inline float meanAirTemperature = 1.5f;   // degrees C at sea level
    static inline float dailySwing = 5.5f;           // degrees C either side of it in clear weather
    static inline float snowfallChill = 8.0f;        // degrees C a snowstorm takes off
    static inline float lodgeTemperature = 20.0f;    // degrees C inside, whatever the weather
    static inline float baseInsulation = 0.5f;       // clo without a coat; 1 clo is a business suit
    static inline float shiverPower = 150.0f;        // W at its hardest
    static inline float maxMovementHeat = 750.0f;    // W, however hard the going
    static inline float torchPower = 60.0f;          // W; far more than a real one gives
    static inline float thermalTimeScale = 12.0f;    // matches the 2 hour day
    static inline float freezingDamage = 1.0f;       // health lost per second at lowestTemperature
};
