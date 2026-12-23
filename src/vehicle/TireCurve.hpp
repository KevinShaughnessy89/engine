#pragma once

#include "core/PrecompiledHeader.hpp"

// Pacejka's Magic Formula: grip as a share of its maximum against slip. It rises to a peak and then
// falls off as the tire slides.
struct TireCurve {
    float stiffness = 8.0f;   // B, how fast grip builds with slip
    float shape = 1.5f;       // C, higher loses more grip once sliding
    float curvature = 0.1f;   // E, how sharp the peak is
    float relaxation = 0.2f;  // m the tire rolls before a change in slip takes effect
    float peakSlip = 0.2f;    // slip with the most grip; kept up to date by findPeak

    float at(float slip) const {
        const float x = stiffness * slip;
        return std::sin(shape * std::atan(x - curvature * (x - std::atan(x))));
    }

    void findPeak() {
        peakSlip = 0.01f;
        for (float slip = 0.01f; slip < 2.0f; slip += 0.002f) {
            if (at(slip) > at(peakSlip)) peakSlip = slip;
        }
    }
};
