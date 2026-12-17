#pragma once

struct ContactMaterial {
    float restitution = 0.0f;  // share of the impact speed kept in a bounce
    float friction = 0.8f;
    // How far ahead of its lowest point a rolling body is held up, in meters. Soft ground gives
    // way under a ball, and this is what stops it.
    float rollingResistance = 0.0f;
};
