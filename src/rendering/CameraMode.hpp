#pragma once
#include "core/PrecompiledHeader.hpp"

enum class CameraMode { FREE, FIRST_PERSON, THIRD_PERSON };

inline const char* cameraModeToString(CameraMode mode) {
    switch (mode) {
        case CameraMode::FREE:
            return "Free";
        case CameraMode::FIRST_PERSON:
            return "First person";
        case CameraMode::THIRD_PERSON:
            return "Third person";
    }
    return "Unknown";
}
