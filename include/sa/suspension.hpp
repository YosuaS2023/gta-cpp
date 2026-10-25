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

struct SuspensionLine {
    Vec3 start{0.0f, 0.0f, 0.0f};
    Vec3 end{0.0f, 0.0f, 0.0f};
    float spring_length = 0.0f;
    float line_length = 0.0f;
    float wheel_radius = 0.0f;
};

inline SuspensionLine make_suspension_line(Vec3 dummy, float upper, float lower, float wheel_radius) {
    float spring_length = upper - lower;
    return SuspensionLine{
        Vec3{dummy.x, dummy.y, dummy.z + upper},
        Vec3{dummy.x, dummy.y, dummy.z + lower - wheel_radius},
        spring_length,
        spring_length + wheel_radius,
        wheel_radius
    };
}

inline float plane_compression(const SuspensionLine& line, float pitch, float roll, float heave, float ground) {
    float up_z = std::cos(pitch) * std::cos(roll);
    if (up_z <= 0.3f || line.spring_length <= 0.0f) return 1.0f;
    float start_z = heave + line.start.x * std::sin(pitch)
        + line.start.y * std::cos(pitch) * std::sin(roll) + line.start.z * up_z;
    return ((start_z - ground) / up_z - line.wheel_radius) / line.spring_length;
}

}
