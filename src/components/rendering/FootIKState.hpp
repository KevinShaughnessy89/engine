#pragma once

// Foot IK values carried between frames, so corrections ease in and out instead of switching.
struct FootIKState {
    float leftWeight = 0.f;    // how strongly each foot is being corrected, 0 to 1
    float rightWeight = 0.f;
    float pelvisOffset = 0.f;  // current vertical pelvis shift, model space
};
