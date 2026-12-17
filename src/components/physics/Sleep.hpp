#pragma once

struct Sleep {
    bool isAwake = true;
    float sleepTimer = 0.0f;
    bool isSupported = false;  // touching the ground or another body

    // Starts the timer over, or the body would fall straight back to sleep.
    void wake() {
        if (!isAwake) sleepTimer = 0.0f;
        isAwake = true;
    }
};
