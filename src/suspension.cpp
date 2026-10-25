#include "sa/suspension.hpp"
#include <cmath>
#include <algorithm>

namespace sa {

static constexpr float FRAME_RATE = 50.0f;
static constexpr float MAX_NATIVE_TIMESTEP = 3.0f / FRAME_RATE;
static constexpr float SPRING_DAMPING_LIMIT = 0.999f;
static constexpr float DAMPING_FRAME_LIMIT = 0.25f;
static constexpr float MIN_AXIS_LENGTH = 1.0e-6f;

static inline bool finite3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

static inline float dot3(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline Vec3 cross3(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

static inline Vec3 add3(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

static inline void apply_delta_v(
    SuspensionState& state,
    const Vec3& arm,
    const Vec3& normal,
    float inertia_ratio,
    float delta_v
) {
    Vec3 torque_axis = cross3(arm, normal);
    state.velocity.x += normal.x * delta_v;
    state.velocity.y += normal.y * delta_v;
    state.velocity.z += normal.z * delta_v;

    state.omega.x += torque_axis.x * inertia_ratio * delta_v;
    state.omega.y += torque_axis.y * inertia_ratio * delta_v;
    state.omega.z += torque_axis.z * inertia_ratio * delta_v;
}

struct NormalizedAxis {
    Vec3 normal;
    float bias = 0.0f;
    bool valid = false;
};

static inline NormalizedAxis normalize_axis(const SuspensionContact& c) {
    if (!finite3(c.arm) || !finite3(c.normal) || !std::isfinite(c.compression) || !std::isfinite(c.bias)) {
        return {};
    }
    float len_sq = dot3(c.normal, c.normal);
    if (!std::isfinite(len_sq) || len_sq <= MIN_AXIS_LENGTH * MIN_AXIS_LENGTH) {
        return {};
    }
    float inv_len = 1.0f / std::sqrt(len_sq);
    return {
        Vec3{c.normal.x * inv_len, c.normal.y * inv_len, c.normal.z * inv_len},
        std::clamp(c.bias, 0.0f, 1.0f),
        true
    };
}

std::vector<float> suspension_step(
    SuspensionState& state,
    std::span<const SuspensionContact> contacts,
    float mass,
    float turn_mass,
    float spring,
    float damping,
    float dt
) {
    std::vector<float> zeros(contacts.size(), 0.0f);
    if (!finite3(state.velocity) || !finite3(state.omega) || !std::isfinite(mass) ||
        !std::isfinite(turn_mass) || !std::isfinite(spring) || !std::isfinite(damping) ||
        !std::isfinite(dt) || mass <= 0.0f || turn_mass <= 0.0f || spring < 0.0f ||
        damping < 0.0f || dt <= 0.0f) {
        return zeros;
    }

    float time = std::min(dt, MAX_NATIVE_TIMESTEP);
    float inertia_ratio = mass / turn_mass;
    if (!std::isfinite(inertia_ratio)) return zeros;

    std::vector<NormalizedAxis> axes(contacts.size());
    for (size_t i = 0; i < contacts.size(); ++i) {
        axes[i] = normalize_axis(contacts[i]);
    }

    std::vector<float> spring_dv = zeros;

    for (size_t i = 0; i < contacts.size(); ++i) {
        if (!axes[i].valid) continue;
        const auto& c = contacts[i];
        if (c.compression >= 1.0f) continue;

        float dv = 40.0f * (1.0f - c.compression) * spring * axes[i].bias * time;
        if (!std::isfinite(dv) || dv <= 0.0f) continue;

        spring_dv[i] = dv;
        apply_delta_v(state, c.arm, axes[i].normal, inertia_ratio, dv);
    }

    float damping_fraction = std::min(time * FRAME_RATE * damping, DAMPING_FRAME_LIMIT);
    struct SampledInfo {
        float speed = 0.0f;
        float effective_mass_denom = 1.0f;
        bool valid = false;
    };
    std::vector<SampledInfo> sampled(contacts.size());

    if (damping_fraction > 0.0f && std::isfinite(damping_fraction)) {
        for (size_t i = 0; i < contacts.size(); ++i) {
            if (!axes[i].valid) continue;
            float spring_limit = spring_dv[i] * SPRING_DAMPING_LIMIT;
            if (spring_limit <= 0.0f) continue;

            Vec3 arm_axis = cross3(contacts[i].arm, axes[i].normal);
            float effective_mass_denom = 1.0f + inertia_ratio * dot3(arm_axis, arm_axis);
            Vec3 point_vel = add3(state.velocity, cross3(state.omega, contacts[i].arm));
            float speed = dot3(point_vel, axes[i].normal);

            if (!std::isfinite(speed) || !std::isfinite(effective_mass_denom) || effective_mass_denom <= 0.0f) {
                continue;
            }
            sampled[i] = {speed, effective_mass_denom, true};
        }
    }

    for (size_t i = 0; i < contacts.size(); ++i) {
        if (!sampled[i].valid || !axes[i].valid) continue;

        float spring_limit = spring_dv[i] * SPRING_DAMPING_LIMIT;
        float dv = -damping_fraction * sampled[i].speed / sampled[i].effective_mass_denom;
        dv = std::max(dv, -spring_limit);

        Vec3 point_vel = add3(state.velocity, cross3(state.omega, contacts[i].arm));
        float current_speed = dot3(point_vel, axes[i].normal);
        if (!std::isfinite(dv) || !std::isfinite(current_speed)) continue;

        if (current_speed > 0.0f && dv < 0.0f) {
            dv = std::max(dv, -current_speed / sampled[i].effective_mass_denom);
        } else if (current_speed < 0.0f && dv > 0.0f) {
            dv = std::min(dv, -current_speed / sampled[i].effective_mass_denom);
        } else {
            dv = 0.0f;
        }

        if (dv != 0.0f) {
            apply_delta_v(state, contacts[i].arm, axes[i].normal, inertia_ratio, dv);
        }
    }

    return spring_dv;
}

}
