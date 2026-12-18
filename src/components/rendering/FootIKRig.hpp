#pragma once

// Bone IDs along one leg; -1 means the skeleton has no such bone.
struct LegBones {
    int hip = -1;
    int knee = -1;
    int ankle = -1;
    int toe = -1;
};

// The bones foot IK drives on a skeleton, resolved once when the character loads.
struct FootIKRig {
    LegBones left;
    LegBones right;
    int pelvis = -1;              // parent of both hips; pelvis roll and drop move this bone
    float leftAnkleHeight = 0.f;  // ankle joint's height above the sole in the bind pose
    float rightAnkleHeight = 0.f;
};
