#pragma once

// The player's health and hunger, as a component. CharacterController::updateVitals() runs it.
struct Vitals {
    static constexpr float maxHealth = 100.0f;
    static constexpr float maxHunger = 100.0f;

    float health = maxHealth;
    float hunger = 0.0f;  // percent; at 100 the player starves

    // Tuned live from the debug panel's Player tab.
    static inline bool hungerEnabled = true;
    static inline float hungerFillTime = 600.0f;  // s, from 0 to 100%
    static inline float starvationDamage = 1.0f;  // health lost per second at 100% hunger
};
