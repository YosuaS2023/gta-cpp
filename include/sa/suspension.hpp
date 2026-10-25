#pragma once
#include "math.hpp"
#include <vector>
#include <span>

namespace sa {

struct SuspensionContact {
    Vec3 arm{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    float compression = 1.0f;
    float bias = 0.5f;
};

struct SuspensionState {
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec3 omega{0.0f, 0.0f, 0.0f};
};

std::vector<float> suspension_step(
    SuspensionState& state,
    std::span<const SuspensionContact> contacts,
    float mass,
    float turn_mass,
    float spring,
    float damping,
    float dt
);

}
