#include "sa/car.hpp"
#include "sa/breakables.hpp"
#include "sa/cj.hpp"
#include "sa/dat.hpp"
#include "sa/gl.hpp"
#include "sa/surface.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>

namespace sa {

static std::string read_file_string(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return "";
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    f.seekg(0, std::ios::end);
    size_t sz = static_cast<size_t>(f.tellg());
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(sz);
    f.read(reinterpret_cast<char*>(buf.data()), sz);
    return buf;
}

static bool str_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

Vec3 Car::forward() const {
    float cp = std::cos(pitch);
    return Vec3{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
}

Vec3 Car::right() const {
    return Vec3{std::sin(yaw), -std::cos(yaw), 0.0f};
}

Vec3 Car::up() const {
    Vec3 f = forward();
    Vec3 r = right();
    return Vec3{
        r.y * f.z - r.z * f.y,
        r.z * f.x - r.x * f.z,
        r.x * f.y - r.y * f.x
    };
}

Mat4 Car::matrix() const {
    float a = yaw - (3.14159265f * 0.5f);
    float ca = std::cos(a), sa = std::sin(a);
    float cp = std::cos(pitch), sp = std::sin(pitch);
    float cr = std::cos(roll), sr = std::sin(roll);

    Vec3 x{ca * cr - sa * sp * sr, sa * cr + ca * sp * sr, -cp * sr};
    Vec3 y{-sa * cp, ca * cp, sp};
    Vec3 z{ca * sr + sa * sp * cr, sa * sr - ca * sp * cr, cp * cr};

    float lift = model.half.z + dynamics.heave;

    Mat4 m;
    m.m[0] = x.x;  m.m[1] = x.y;  m.m[2] = x.z;  m.m[3] = 0.0f;
    m.m[4] = y.x;  m.m[5] = y.y;  m.m[6] = y.z;  m.m[7] = 0.0f;
    m.m[8] = z.x;  m.m[9] = z.y;  m.m[10] = z.z; m.m[11] = 0.0f;
    m.m[12] = pos.x + z.x * lift;
    m.m[13] = pos.y + z.y * lift;
    m.m[14] = pos.z + z.z * lift;
    m.m[15] = 1.0f;
    return m;
}

static inline float slow(float val, float decel) {
    if (val > 0.0f) return std::max(0.0f, val - std::max(0.0f, decel));
    if (val < 0.0f) return std::min(0.0f, val + std::max(0.0f, decel));
    return 0.0f;
}

static inline void spring_axis(float& position, float& velocity, float target, float stiffness, float damping, float dt) {
    damping = std::max(0.0f, damping);
    velocity = (velocity + stiffness * (target - position) * dt) / (1.0f + damping * dt + stiffness * dt * dt);
    position += velocity * dt;
}

static inline std::pair<float, float> stock_speed_limits(const CarHandling& h) {
    float v = std::min(10.0f, std::max(0.0f, h.max_velocity) / 3.6f / 50.0f);
    float limit = std::max(0.0f, h.engine_acceleration) * 0.4f / 2500.0f / 6.0f;
    while (v > 0.0f) {
        v = std::max(0.0f, v - 0.01f);
        float drag = std::max(0.0f, h.drag);
        float loss = (drag >= 0.01f) ? (v * v * (drag * 0.5f) / 1000.0f) : (v * v * v * drag / (1.0f + v * v * drag));
        if (loss <= limit) break;
    }
    float flat = v * 50.0f;
    return {flat * 1.2f, std::max(10.0f, flat * 0.3f)};
}

static inline uint32_t transmission_select_gear(float vmax, float reverse_max, uint32_t gears, uint32_t current, float speed, float gas) {
    gears = std::clamp(gears, 1u, 6u);
    uint32_t gear = std::min(current, gears);
    if (speed > vmax || speed < -reverse_max) return gear;
    float half = 0.5f * vmax / static_cast<float>(gears);
    auto gmax = [&](uint32_t g) -> float {
        if (g == 0) return 0.0f;
        return static_cast<float>(g) * (vmax - half) / static_cast<float>(gears) + half;
    };
    for (uint32_t i = 0; i <= gears; ++i) {
        float up = 0.0f, down = 0.0f;
        if (gear == 0) {
            up = -0.5f; down = -reverse_max;
        } else {
            float prev = gmax(gear - 1);
            up = (gear == gears) ? vmax : (prev + 0.6667f * (gmax(gear) - prev));
            down = (gear == 1) ? -0.5f : (gmax(gear - 2) + 0.42f * (prev - gmax(gear - 2)));
        }
        if (speed > up) {
            if (gear == 0 && gas <= 0.0f) break;
            gear = std::min(gear + 1, gears);
        } else if (speed >= down || gear == 0 || (gear == 1 && gas >= 0.0f)) {
            break;
        } else {
            gear = (gear > 0) ? (gear - 1) : 0;
        }
    }
    return gear;
}

static inline float transmission_torque_multiplier(uint32_t gears, uint32_t gear, uint64_t flags) {
    if (gears <= 1) return 1.0f;
    if (gear == 0) return 4.5f;
    float boost = (flags & 1) ? 5.0f : ((flags & 2) ? 4.0f : 3.0f);
    float g_val = static_cast<float>(std::min(gear, gears) - 1) / static_cast<float>(gears - 1);
    return 1.0f + boost * (1.0f - g_val) * (1.0f - g_val);
}

static inline float transmission_inertia_ratio(float vmax, float reverse_max, uint32_t gears, uint32_t gear, float speed) {
    gears = std::clamp(gears, 1u, 6u);
    float margin = (vmax / static_cast<float>(gears)) * (1.0f - 0.6667f);
    if (gear == 0) {
        return (margin - speed) / std::max(0.001f, margin + reverse_max);
    }
    gear = std::min(gear, gears);
    float half = 0.5f * vmax / static_cast<float>(gears);
    auto gmax = [&](uint32_t g) -> float {
        if (g == 0) return 0.0f;
        return static_cast<float>(g) * (vmax - half) / static_cast<float>(gears) + half;
    };
    float previous = gmax(gear - 1);
    float up = (gear == gears) ? vmax : (previous + 0.6667f * (gmax(gear) - previous));
    if (gear == 1) {
        return (margin + speed) / std::max(0.001f, margin + up);
    } else {
        float earlier = gmax(gear - 2);
        float down = earlier + 0.42f * (previous - earlier);
        return (speed - down) / std::max(0.001f, up - down);
    }
}

static inline float neutral_wheel_deceleration(float mass) {
    return 0.9f * 2500.0f / std::max(1.0f, mass) * ((mass < 500.0f) ? 0.1f : 1.0f);
}

static inline float native_wheel_rotation(TyreState state, const Vec3& forward, const Vec3& velocity, float radius) {
    if (state == TyreState::Spinning) return -1.1f;
    if (state == TyreState::Fixed) return 0.0f;
    float dot = forward.x * velocity.x + forward.y * velocity.y + forward.z * velocity.z;
    return -dot / std::max(0.001f, radius);
}

struct WheelImpulseResult {
    float along;
    float side;
    TyreState state;
};

static inline WheelImpulseResult wheel_impulse(
    float forward, float lateral, float thrust, float brake, float adhesion,
    float loss, TyreState previous, float contacts, float throttle, float dt,
    bool front, bool player
) {
    (void)dt;
    bool slipping = (previous != TyreState::Normal);
    float spinning_loss = player ? (1.0f - std::abs(throttle) * 0.2f) : 1.0f;
    float grip = std::max(0.0f, adhesion);
    if (slipping) {
        grip *= loss;
        if (previous == TyreState::Spinning) grip *= spinning_loss;
    }
    float fraction = 1.0f / std::max(1.0f, contacts);
    float side = -lateral * fraction;
    TyreState state = TyreState::Normal;
    bool driving = (brake == 0.0f && thrust != 0.0f);
    float along = 0.0f;
    if (driving) {
        side = std::clamp(side, -grip, grip);
        along = thrust;
    } else {
        float request = -forward * fraction;
        if (brake > grip && std::abs(forward) > 0.25f) {
            state = TyreState::Fixed;
            along = request;
        } else {
            along = std::clamp(request, -brake, brake);
        }
    }
    float demand = std::sqrt(along * along + side * side);
    if (demand > grip && demand > 1e-8f) {
        if (state != TyreState::Fixed) {
            float limit = (front && forward > 7.5f) ? 0.6f : 0.3f;
            state = (driving && std::abs(along) > limit * grip) ? TyreState::Spinning : TyreState::Skidding;
        }
        float t_loss = slipping ? 1.0f : ((state == TyreState::Spinning) ? (loss * spinning_loss) : loss);
        float scale = grip * t_loss / demand;
        along *= scale;
        side *= scale;
    }
    return {along, side, state};
}

static inline Vec3 wheel_turn_impulse(float along, float side, float height, float forward, float left, float ratio) {
    float magnitude = std::sqrt(forward * forward + left * left);
    if (magnitude <= 1e-8f) return Vec3{0.0f, 0.0f, 0.0f};
    float yaw_arm = (along * left - side * forward) / magnitude;
    float effective = ratio / (1.0f + ratio * (yaw_arm * yaw_arm + height * height));
    return Vec3{
        -height * forward * effective,
        -height * left * effective,
        (along * left - side * forward) * effective
    };
}

struct SupportPoint {
    float along;
    float side;
    float z;
    size_t index;
};

static inline void suspension_chassis(
    VehicleDynamics& d,
    float& pitch,
    float& roll,
    const std::vector<SupportPoint>& support,
    float reference,
    Vec2 slope,
    const CarHandling& h,
    float radius_f,
    float radius_r,
    float dt,
    bool angular
) {
    float travel = std::max(0.05f, std::abs(h.suspension_upper_limit - h.suspension_lower_limit));
    float terrain_pitch = std::atan(slope.x);
    float terrain_roll = std::atan(slope.y * std::cos(terrain_pitch));
    std::vector<SuspensionContact> contacts;
    d.wheel_compression.fill(1.0f);
    d.wheel_load.fill(0.0f);

    for (const auto& sp : support) {
        size_t i = sp.index;
        if (i >= 4) continue;
        float bias = (sp.along > 0.0f) ? h.suspension_bias : (1.0f - h.suspension_bias);
        float preload = 5.0f / (40.0f * std::max(0.1f, h.suspension_force) * std::max(0.01f, bias));
        float radius = (sp.along > 0.0f) ? radius_f : radius_r;

        SuspensionLine line = make_suspension_line(
            Vec3{sp.along, sp.side, (1.0f - preload) * travel + radius - travel},
            travel, 0.0f, radius
        );
        float ground = sp.z - reference - slope.x * sp.along - slope.y * sp.side;
        float q = std::clamp(
            plane_compression(line, pitch - terrain_pitch, roll - terrain_roll, d.heave, ground),
            -radius / travel, 1.0f
        );
        d.wheel_compression[i] = q;
        contacts.push_back(SuspensionContact{
            Vec3{sp.along - h.centre_of_mass.y, sp.side + h.centre_of_mass.x, -radius - h.centre_of_mass.z},
            Vec3{0.0f, 0.0f, 1.0f},
            q,
            bias
        });
    }

    SuspensionState state;
    state.velocity = Vec3{0.0f, 0.0f, d.heave_velocity - 20.0f * dt};
    state.omega = Vec3{d.roll_velocity, -d.pitch_velocity, 0.0f};

    auto loads = suspension_step(state, contacts, h.mass, h.turn_mass, h.suspension_force, h.suspension_damping, dt);
    for (size_t k = 0; k < support.size() && k < loads.size(); ++k) {
        size_t i = support[k].index;
        if (i < 4) d.wheel_load[i] = loads[k] / dt;
    }

    d.heave_velocity = state.velocity.z;
    d.heave += d.heave_velocity * dt;
    if (angular) {
        d.pitch_velocity = -state.omega.y;
        d.roll_velocity = state.omega.x;
        pitch += d.pitch_velocity * dt;
        roll += d.roll_velocity * dt;
    }
}

void Car::animate_wheels(float throttle, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    throttle = (health > 0.0f) ? throttle : 0.0f;
    Mat4 m = matrix();
    Vec3 f = forward();
    Vec3 left{-f.y, f.x, 0.0f};

    auto wheel_pts = model.wheels;
    if (wheel_pts.size() < 4) {
        float hx = std::max(0.6f, model.half.x * 0.85f);
        float hy = std::max(1.0f, model.half.y * 0.70f);
        float hz = -0.30f;
        wheel_pts = {
            {{-hx, hy, hz}, true},
            {{hx, hy, hz}, false},
            {{-hx, -hy, hz}, true},
            {{hx, -hy, hz}, false}
        };
    }

    for (size_t i = 0; i < 4 && i < wheel_pts.size(); ++i) {
        const auto& p = wheel_pts[i].pos;
        float rad = model.radius_at(p);
        if (dynamics.wheel_contact[i]) {
            float angle = (p.y > 0.0f) ? steer : 0.0f;
            float s = std::sin(angle), c = std::cos(angle);
            Vec3 wheel_fwd{
                m.m[4] * c - m.m[0] * s,
                m.m[5] * c - m.m[1] * s,
                m.m[6] * c - m.m[2] * s
            };
            float along = p.y - handling.centre_of_mass.y;
            float side = -p.x + handling.centre_of_mass.x;
            float vf = speed - yaw_rate * side;
            float vl = lateral_speed + yaw_rate * along;
            Vec3 vel{
                (f.x * vf + left.x * vl) / 50.0f,
                (f.y * vf + left.y * vl) / 50.0f,
                (vertical_speed + dynamics.pitch_velocity * along + dynamics.roll_velocity * side) / 50.0f
            };
            dynamics.wheel_speed[i] = native_wheel_rotation(dynamics.wheel_state[i], wheel_fwd, vel, rad);
        } else {
            bool driven = (handling.drive_type == '4') || (handling.drive_type == 'F' && p.y > 0.0f) || (handling.drive_type == 'R' && p.y <= 0.0f);
            float& w_spd = dynamics.wheel_speed[i];
            if (driven && throttle > 0.0f) {
                if (w_spd < 1.0f) w_spd -= 0.1f;
            } else if (driven && throttle < 0.0f) {
                if (w_spd > -1.0f) w_spd += 0.05f;
            } else {
                w_spd *= 0.95f;
            }
        }
        dynamics.wheel_rotation[i] += dynamics.wheel_speed[i] * (dt * 50.0f);
    }
}

void Car::drive_step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt) {
    dynamics.body_contact = false;
    Mat4 orientation = matrix();
    Vec3 support_normal = dynamics.support_normal;
    float axis_dot_z = orientation.m[8] * support_normal.x + orientation.m[9] * support_normal.y + orientation.m[10] * support_normal.z;
    bool wheels_down = (support_normal.z > 0.45f) ? (axis_dot_z > 0.3f) : (std::cos(pitch) * std::cos(roll) > 0.3f);
    if (!wheels_down) grounded = false;

    bool has_collision = !world.insts.empty() || !phys.grid.empty();
    if (!has_collision) {
        dynamics.wheel_contact.fill(grounded);
    } else if (wheels_down && !grounded && vertical_speed == 0.0f) {
        auto g = phys.ground_contact(world, Vec3{pos.x, pos.y, pos.z + 0.1f}, 0.2f);
        if (g && g->normal.z > 0.45f) {
            float dot = orientation.m[8] * g->normal.x + orientation.m[9] * g->normal.y + orientation.m[10] * g->normal.z;
            if (dot > 0.3f && std::abs(g->height - pos.z) < 0.1f) {
                grounded = true;
            }
        }
    }

    throttle = (health <= 0.0f) ? 0.0f : throttle;
    auto [vmax, reverse_max] = stock_speed_limits(handling);
    uint32_t gears = std::clamp(handling.gears, 1u, 6u);
    current_gear = std::min(current_gear, gears);
    uint32_t initial_gear = current_gear;

    float gas = (throttle * speed < 0.0f && std::abs(speed) >= 0.5f) ? 0.0f : throttle;
    current_gear = transmission_select_gear(vmax, reverse_max, gears, current_gear, speed, gas);

    float half_g = 0.5f * vmax / static_cast<float>(gears);
    auto gear_max_fn = [&](uint32_t g) -> float {
        if (g == 0) return reverse_max;
        return static_cast<float>(g) * (vmax - half_g) / static_cast<float>(gears) + half_g;
    };

    bool reversing = (throttle < 0.0f && speed < 0.5f);
    float multiplier = transmission_torque_multiplier(gears, current_gear, handling.handling_flags);
    float ratio = transmission_inertia_ratio(vmax, reverse_max, gears, current_gear, speed);

    bool drive_contact = grounded && (
        (handling.drive_type == '4' && (dynamics.wheel_contact[0] || dynamics.wheel_contact[1] || dynamics.wheel_contact[2] || dynamics.wheel_contact[3])) ||
        (handling.drive_type == 'F' && (dynamics.wheel_contact[0] || dynamics.wheel_contact[1])) ||
        (handling.drive_type == 'R' && (dynamics.wheel_contact[2] || dynamics.wheel_contact[3]))
    );

    if (!drive_contact) {
        inertia_prev = std::min(1.0f, inertia_prev + std::abs(throttle) / std::max(0.1f, handling.engine_inertia) * dt * 50.0f * 0.1f);
        inertia_smooth = 0.1f;
    } else if (current_gear == initial_gear) {
        float inertia = std::clamp(1.0f - (ratio - inertia_prev) * std::max(0.0f, handling.engine_inertia), 0.1f, 1.0f);
        inertia_prev = ratio;
        float blend = std::pow(0.85f, dt * 50.0f);
        inertia_smooth = inertia * (1.0f - blend) + inertia_smooth * blend;
    }

    float engine_state = (current_gear != initial_gear) ? 1.0f : inertia_smooth;
    float gear_limit = reversing ? reverse_max : gear_max_fn(current_gear);
    float excess = std::max(0.0f, std::abs(speed) - gear_limit);
    float taper = (speed > vmax || speed < -reverse_max) ? 0.0f : std::clamp(1.0f - excess / 2.5f, 0.0f, 1.0f);
    float accel = std::max(0.0f, handling.engine_acceleration * 0.4f * 0.4f * multiplier * engine_state * taper);
    float brake = std::max(0.0f, handling.brake_deceleration) * 4.0f;

    float speed_before_forces = speed;
    float lateral_before_forces = lateral_speed;
    bool pedal_braking = (throttle * speed_before_forces < 0.0f && std::abs(speed_before_forces) >= 0.5f);

    if (!has_collision) {
        // Fallback for headless unit test mocks
        if (throttle > 0.0f && grounded) {
            if (pedal_braking) speed = slow(speed, brake * throttle * dt);
            else speed += accel * throttle * dt;
        } else if (throttle < 0.0f && grounded) {
            if (pedal_braking) speed = slow(speed, brake * (-throttle) * dt);
            else speed -= accel * (-throttle) * dt;
        }
        raw_steer += (steer_input - raw_steer) * std::min(1.0f, 10.0f * dt);
        steer = handling.steering_lock * (3.14159265f / 180.0f) * std::abs(raw_steer) * raw_steer;
        if (grounded) {
            dynamics.wheel_contact.fill(true);
            if (handbrake) {
                dynamics.wheel_state.fill(TyreState::Fixed);
            }
        }
        return;
    }

    if (throttle > 0.0f && grounded) {
        if (pedal_braking) speed = slow(speed, brake * throttle * dt);
        else speed += accel * throttle * dt;
    } else if (throttle < 0.0f && grounded) {
        if (pedal_braking) speed = slow(speed, brake * (-throttle) * dt);
        else speed -= accel * (-throttle) * dt;
    }
    float rolling = (throttle == 0.0f && grounded) ? (neutral_wheel_deceleration(handling.mass) * 4.0f) : 0.0f;
    speed = slow(speed, (rolling + std::max(0.0f, handling.drag) * speed * speed / 2000.0f) * dt);
    if (handbrake && grounded) speed = slow(speed, 12.0f * dt);

    raw_steer += (steer_input - raw_steer) * std::min(1.0f, 10.0f * dt);
    float steer_lock_rad = handling.steering_lock * (3.14159265f / 180.0f);
    steer = steer_lock_rad * std::abs(raw_steer) * raw_steer;

    auto wheel_pts = model.wheels;
    if (wheel_pts.size() < 4) {
        float hx = std::max(0.6f, model.half.x * 0.85f);
        float hy = std::max(1.0f, model.half.y * 0.70f);
        float hz = -0.30f;
        wheel_pts = {
            {{-hx, hy, hz}, true},
            {{hx, hy, hz}, false},
            {{-hx, -hy, hz}, true},
            {{hx, -hy, hz}, false}
        };
    }
    float min_y = 1e9f, max_y = -1e9f;
    for (const auto& w : wheel_pts) {
        min_y = std::min(min_y, w.pos.y);
        max_y = std::max(max_y, w.pos.y);
    }
    float wheelbase = (max_y > min_y + 0.5f) ? (max_y - min_y) : std::max(2.0f, model.half.y * 1.3f);

    bool countersteering = (steer * lateral_speed > 0.0f && std::abs(lateral_speed) > 2.5f);
    if (grounded && drive_contact && speed > 0.5f && !handbrake && !countersteering) {
        float max_angle = std::asin(std::clamp(180.0f * std::max(0.0f, handling.traction_multiplier) / (speed * speed), 0.0f, 1.0f));
        steer *= std::min(1.0f, max_angle / steer_lock_rad);
    }

    Vec3 f = forward();
    Vec3 left{-f.y, f.x, 0.0f};
    float travel = std::clamp(std::abs(handling.suspension_upper_limit - handling.suspension_lower_limit), 0.15f, 0.8f);

    struct HitRecord {
        bool valid = false;
        Vec3 normal{0.0f, 0.0f, 1.0f};
        float height = 0.0f;
        uint8_t material = 0;
    };
    std::array<HitRecord, 4> wheel_hits;
    dynamics.wheel_contact.fill(false);
    float bias = std::clamp(handling.traction_bias, 0.05f, 0.95f);

    if (grounded) {
        for (size_t i = 0; i < 4 && i < wheel_pts.size(); ++i) {
            float along = wheel_pts[i].pos.y;
            float side = -wheel_pts[i].pos.x;
            float expected = pos.z + std::tan(pitch) * along + std::tan(roll) / std::max(0.3f, std::cos(pitch)) * side;
            float rise = 0.3f + (std::abs(along) + std::abs(side)) * 1.5f;
            Vec3 top{pos.x + f.x * along + left.x * side, pos.y + f.y * along + left.y * side, expected + rise};
            auto hit = phys.ground_contact(world, top, travel + rise);
            if (hit && hit->normal.z > 0.45f && (
                std::abs(hit->height - expected) <= travel || (hit->normal.z < 0.98f && std::abs(hit->height - expected) <= rise)
            )) {
                dynamics.wheel_contact[i] = true;
                wheel_hits[i] = {true, hit->normal, hit->height, hit->material};
            }
        }
    }

    dynamics.wheel_force.fill(Vec2{0.0f, 0.0f});
    int contact_count = 0;
    for (bool c_flag : dynamics.wheel_contact) if (c_flag) contact_count++;
    float contacts_f = static_cast<float>(contact_count);

    Vec2 gravity{0.0f, 0.0f};
    for (size_t i = 0; i < 4; ++i) {
        if (wheel_hits[i].valid) {
            gravity.x += 20.0f * wheel_hits[i].normal.x * wheel_hits[i].normal.z / std::max(1.0f, contacts_f);
            gravity.y += 20.0f * wheel_hits[i].normal.y * wheel_hits[i].normal.z / std::max(1.0f, contacts_f);
        }
    }
    float falling_speed = speed_before_forces + (gravity.x * f.x + gravity.y * f.y) * dt;
    speed = slow(falling_speed, std::max(0.0f, handling.drag) * falling_speed * falling_speed / 2000.0f * dt);
    lateral_speed += (gravity.x * left.x + gravity.y * left.y) * dt;

    float driven_count = (handling.drive_type == '4') ? 4.0f : 2.0f;
    tyre_state = TyreState::Normal;

    Vec3 contact_velocity{speed, lateral_speed, yaw_rate};
    for (size_t i = 0; i < 4 && i < wheel_pts.size(); ++i) {
        if (!wheel_hits[i].valid) {
            dynamics.wheel_state[i] = TyreState::Normal;
            continue;
        }
        bool front = (wheel_pts[i].pos.y > 0.0f);
        bool driven_wheel = (handling.drive_type == '4') || (handling.drive_type == 'F' && front) || (handling.drive_type == 'R' && !front);
        float traction_b = 2.0f * (front ? bias : (1.0f - bias));
        float brake_b = 2.0f * (front ? handling.brake_bias : (1.0f - handling.brake_bias));
        float steer_angle = front ? steer : 0.0f;
        float s = std::sin(steer_angle), c = std::cos(steer_angle);

        float along = wheel_pts[i].pos.y - handling.centre_of_mass.y;
        float side = -wheel_pts[i].pos.x + handling.centre_of_mass.x;
        float contact_forward = contact_velocity.x - contact_velocity.z * side;
        float contact_side = contact_velocity.y + contact_velocity.z * along;

        Vec3 hit_n = wheel_hits[i].normal;
        Vec3 n{
            hit_n.x * f.x + hit_n.y * f.y,
            hit_n.x * left.x + hit_n.y * left.y,
            hit_n.z
        };
        Vec3 wf{1.0f - n.x * n.x, -n.x * n.y, -n.x * n.z};
        float len = std::max(0.001f, std::sqrt(wf.x * wf.x + wf.y * wf.y + wf.z * wf.z));
        wf.x /= len; wf.y /= len; wf.z /= len;

        Vec3 wl{
            n.y * wf.z - n.z * wf.y,
            n.z * wf.x - n.x * wf.z,
            n.x * wf.y - n.y * wf.x
        };

        Vec3 fw{wf.x * c + wl.x * s, wf.y * c + wl.y * s, wf.z * c + wl.z * s};
        Vec3 sideways{-wf.x * s + wl.x * c, -wf.y * s + wl.y * c, -wf.z * s + wl.z * c};

        Vec3 vel{
            contact_forward,
            contact_side,
            vertical_speed + dynamics.pitch_velocity * along + dynamics.roll_velocity * side
        };
        float vf = vel.x * fw.x + vel.y * fw.y + vel.z * fw.z;
        float vl = vel.x * sideways.x + vel.y * sideways.y + vel.z * sideways.z;

        float dir = reversing ? -1.0f : 1.0f;
        float thrust = (driven_wheel && !pedal_braking) ? (accel * std::abs(throttle) * dir * dt / driven_count) : 0.0f;
        float wheel_brake = (handbrake && !front) ? (20000.0f * dt)
                          : pedal_braking ? (handling.brake_deceleration * std::abs(throttle) * std::clamp(brake_b, 0.0f, 2.0f) * dt)
                          : (throttle == 0.0f) ? (neutral_wheel_deceleration(handling.mass) * dt) : 0.0f;

        float grip = 11.25f * std::max(0.0f, handling.traction_multiplier) * phys.surfaces.vehicle_grip(wheel_hits[i].material, phys.wetness, handling.handling_flags, true) * traction_b * dt;

        auto res = wheel_impulse(vf, vl, thrust, wheel_brake, grip, std::clamp(handling.traction_loss, 0.0f, 1.0f), dynamics.wheel_state[i], contacts_f, throttle, dt, front, true);
        if (handling.abs && pedal_braking && res.state == TyreState::Fixed) res.state = TyreState::Skidding;
        dynamics.wheel_state[i] = res.state;
        dynamics.wheel_force[i] = Vec2{res.along / dt, res.side / dt};
        if (res.state != TyreState::Normal) tyre_state = res.state;

        float dvf = res.along * fw.x + res.side * sideways.x;
        float dvl = res.along * fw.y + res.side * sideways.y;
        speed += dvf;
        lateral_speed += dvl;

        float anti = (pedal_braking || (handbrake && !front)) ? handling.suspension_anti_dive
                   : (thrust != 0.0f) ? (handling.suspension_anti_dive * 0.5f) : 0.0f;
        float turn_f = dvf - std::max(0.0f, anti) * res.along * fw.x;
        float turn_l = dvl - std::max(0.0f, anti) * res.along * fw.y;
        Vec3 turn_imp = wheel_turn_impulse(along, side, -model.half.z - handling.centre_of_mass.z, turn_f, turn_l, handling.mass / std::max(1.0f, handling.turn_mass));

        dynamics.pitch_velocity += turn_imp.x;
        dynamics.roll_velocity += turn_imp.y;
        yaw_rate += turn_imp.z;
    }

    if (pedal_braking && speed * speed_before_forces < 0.0f) speed = 0.0f;
    if (pedal_braking && std::abs(speed) < 0.25f) speed = 0.0f;
    if (!grounded) yaw_rate *= std::pow(0.99f, dt * 50.0f);

    float turn_angle = yaw_rate * dt;
    yaw += turn_angle;
    float curr_vf = speed, curr_vl = lateral_speed;
    speed = curr_vf * std::cos(turn_angle) + curr_vl * std::sin(turn_angle);
    lateral_speed = -curr_vf * std::sin(turn_angle) + curr_vl * std::cos(turn_angle);
    if (pedal_braking && std::abs(speed) < 0.25f) speed = 0.0f;

    spin += speed * dt / std::max(0.1f, model.wheel_radius);

    pos.x += (f.x * speed + left.x * lateral_speed) * dt;
    pos.y += (f.y * speed + left.y * lateral_speed) * dt;

    float r_width = std::clamp(model.half.x, 0.6f, 1.3f);
    float reach = std::max(0.0f, model.half.y - r_width);
    if (wheels_down && grounded) {
        float leading = (speed >= 0.0f) ? 1.0f : -1.0f;
        Vec3 front{pos.x + f.x * (reach + r_width) * leading, pos.y + f.y * (reach + r_width) * leading, pos.z + 1.0f};
        auto w_hit = phys.ground_contact(world, front, 1.2f);
        if (w_hit && w_hit->normal.z > 0.05f && w_hit->normal.z <= 0.45f && w_hit->height > pos.z + 0.05f) {
            speed = 0.0f;
            lateral_speed = 0.0f;
            return;
        }
    }

    float rise_probe = 0.35f + std::max(std::abs(speed), std::abs(speed_before_forces)) * dt * 2.0f;
    auto center_ground = phys.ground_contact(world, Vec3{pos.x, pos.y, pos.z + rise_probe}, rise_probe + 30.0f);
    bool was_grounded = grounded;
    float ballistic_z = pos.z + vertical_speed * dt - 10.0f * dt * dt;
    Vec3 normal{0.0f, 0.0f, 1.0f};

    std::vector<SupportPoint> support;
    float support_height = pos.z;
    float slope_f = 0.0f, slope_l = 0.0f;

    if (center_ground && center_ground->normal.z > 0.45f && was_grounded) {
        support_height = center_ground->height;
        normal = center_ground->normal;
        for (size_t i = 0; i < 4 && i < wheel_pts.size(); ++i) {
            float along = wheel_pts[i].pos.y;
            float side = -wheel_pts[i].pos.x;
            float dx = f.x * along + left.x * side;
            float dy = f.y * along + left.y * side;
            Vec3 prev_norm = dynamics.support_normal;
            float expected = (prev_norm.z > 0.45f)
                ? (pos.z - (prev_norm.x * dx + prev_norm.y * dy) / prev_norm.z)
                : (center_ground->height - (normal.x * dx + normal.y * dy) / normal.z);
            float probe_rise = 0.3f + (std::abs(along) + std::abs(side)) * 1.5f;
            auto w_hit = phys.ground_contact(world, Vec3{pos.x + dx, pos.y + dy, expected + probe_rise}, travel + probe_rise);
            if (w_hit && w_hit->normal.z > 0.45f && (
                std::abs(w_hit->height - expected) <= travel || (w_hit->normal.z < 0.98f && std::abs(w_hit->height - expected) <= probe_rise)
            )) {
                support.push_back(SupportPoint{along, side, w_hit->height, i});
            }
        }
        slope_f = -(normal.x * f.x + normal.y * f.y) / normal.z;
        slope_l = -(normal.x * left.x + normal.y * left.y) / normal.z;

        if (support.size() >= 3) {
            float n_pts = static_cast<float>(support.size());
            float mx = 0.0f, my = 0.0f, mz = 0.0f;
            for (const auto& sp : support) {
                mx += sp.along / n_pts;
                my += sp.side / n_pts;
                mz += sp.z / n_pts;
            }
            float s_xx = 0.0f, s_xy = 0.0f, s_yy = 0.0f, s_xz = 0.0f, s_yz = 0.0f;
            for (const auto& sp : support) {
                float x = sp.along - mx, y = sp.side - my, z = sp.z - mz;
                s_xx += x * x; s_xy += x * y; s_yy += y * y; s_xz += x * z; s_yz += y * z;
            }
            float det = s_xx * s_yy - s_xy * s_xy;
            if (det > 1e-5f) {
                slope_f = (s_xz * s_yy - s_yz * s_xy) / det;
                slope_l = (s_yz * s_xx - s_xz * s_xy) / det;
                support_height = mz - slope_f * mx - slope_l * my;
            }
        }
        if (center_ground->normal.z < 0.98f) support_height = std::max(support_height, center_ground->height);
        normal = Vec3{-f.x * slope_f - left.x * slope_l, -f.y * slope_f - left.y * slope_l, 1.0f};
        float n_len = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
        if (n_len > 1e-4f) {
            normal.x /= n_len; normal.y /= n_len; normal.z /= n_len;
        }
    }

    bool close = center_ground && center_ground->normal.z > 0.45f && support_height <= pos.z + rise_probe && support_height >= ballistic_z - 0.08f;
    if (was_grounded && close) {
        pos.z = support_height;
        dynamics.support_normal = normal;
        dynamics.wheel_contact.fill(false);
        for (const auto& sp : support) dynamics.wheel_contact[sp.index] = true;

        float terrain_pitch = std::atan(slope_f);
        float terrain_roll = std::atan(slope_l * std::cos(terrain_pitch));
        float pitch_target = terrain_pitch;
        float roll_target = terrain_roll;

        float stiffness = std::clamp(handling.suspension_force * 30.0f, 6.0f, 150.0f);
        float damping = 2.0f * std::sqrt(stiffness) * (0.35f + handling.suspension_damping * 3.0f) + handling.suspension_high_speed_damping * std::abs(speed) * 0.02f;
        float inertia = std::clamp(handling.mass * wheelbase * wheelbase / std::max(1.0f, handling.turn_mass), 0.25f, 3.0f);

        float road_rate = slope_f * speed + slope_l * lateral_speed;
        float road_jump = support_height - pos.z - road_rate * dt;
        dynamics.heave = std::clamp(dynamics.heave - road_jump, std::min(-0.01f, handling.suspension_lower_limit), std::max(0.01f, handling.suspension_upper_limit));

        spring_axis(pitch, dynamics.pitch_velocity, std::clamp(pitch_target, -1.1f, 1.1f), stiffness * inertia, damping, dt);
        spring_axis(roll, dynamics.roll_velocity, std::clamp(roll_target, -1.15f, 1.15f), stiffness * inertia, damping, dt);
        suspension_chassis(dynamics, pitch, roll, support, pos.z, Vec2{slope_f, slope_l}, handling, model.wheel_radius, model.wheel_radius_rear, dt, false);

        dynamics.heave = std::clamp(dynamics.heave, std::min(-0.01f, handling.suspension_lower_limit), std::max(0.01f, handling.suspension_upper_limit));
        dynamics.wheel_offset.fill(std::min(-0.01f, handling.suspension_lower_limit));
        for (const auto& sp : support) {
            float plane = pos.z + slope_f * sp.along + slope_l * sp.side;
            dynamics.wheel_offset[sp.index] = std::clamp(
                sp.z - plane - dynamics.heave - (pitch - terrain_pitch) * sp.along - (roll - terrain_roll) * sp.side,
                std::min(-0.01f, handling.suspension_lower_limit),
                std::max(0.01f, handling.suspension_upper_limit)
            );
        }

        float slope_vz = slope_f * speed + slope_l * lateral_speed;
        Vec3 old_normal = support_normal;
        float tyre_dvz = (old_normal.z > 0.45f)
            ? -((old_normal.x * f.x + old_normal.y * f.y) * (speed - speed_before_forces) + (old_normal.x * left.x + old_normal.y * left.y) * (lateral_speed - lateral_before_forces)) / old_normal.z
            : (slope_f * (speed - speed_before_forces) + slope_l * (lateral_speed - lateral_before_forces));
        float kept = vertical_speed + tyre_dvz - 20.0f * dt;

        if (std::abs(speed) > 5.0f && (kept > 2.0f || slope_vz < -2.0f) && (kept - slope_vz > 1.5f)) {
            pos.z = std::max(pos.z, ballistic_z);
            vertical_speed = kept;
            grounded = false;
            dynamics.wheel_contact.fill(false);
        } else {
            vertical_speed = (slope_vz > vertical_speed) ? (vertical_speed + (slope_vz - vertical_speed) * std::min(1.0f, 8.0f * dt)) : std::max(slope_vz, kept);
            grounded = true;
        }
    } else {
        dynamics.wheel_contact.fill(false);
        dynamics.wheel_compression.fill(1.0f);
        dynamics.wheel_load.fill(0.0f);
        dynamics.wheel_offset.fill(std::min(-0.01f, handling.suspension_lower_limit));

        pitch += dynamics.pitch_velocity * dt;
        roll += dynamics.roll_velocity * dt;
        float angular_drag = std::pow(0.995f, dt * 50.0f);
        dynamics.pitch_velocity *= angular_drag;
        dynamics.roll_velocity *= angular_drag;
        spring_axis(dynamics.heave, dynamics.heave_velocity, 0.0f, 20.0f, 9.0f, dt);

        float vz = vertical_speed;
        vertical_speed -= 20.0f * dt;
        pos.z += vz * dt - 10.0f * dt * dt;
        grounded = false;

        if (center_ground && center_ground->normal.z > 0.45f) {
            Mat4 m = matrix();
            float axis_dot = m.m[8] * center_ground->normal.x + m.m[9] * center_ground->normal.y + m.m[10] * center_ground->normal.z;
            bool wheels_d = (axis_dot > 0.5f);
            float contact_z = center_ground->height;
            if (vertical_speed <= 0.0f && pos.z <= contact_z && center_ground->height <= pos.z + rise_probe) {
                dynamics.body_contact = true;
                pos.z = contact_z;
                float impact = std::max(0.0f, -vertical_speed);
                dynamics.support_normal = center_ground->normal;
                health = std::max(0.0f, health - std::max(0.0f, impact - 10.0f) * 1.5f);

                if (wheels_d) {
                    dynamics.heave_velocity = vz;
                    Vec2 slopes{
                        -(center_ground->normal.x * f.x + center_ground->normal.y * f.y) / center_ground->normal.z,
                        -(center_ground->normal.x * left.x + center_ground->normal.y * left.y) / center_ground->normal.z
                    };
                    std::vector<SupportPoint> touchdown;
                    for (size_t i = 0; i < 4 && i < wheel_pts.size(); ++i) {
                        float along = wheel_pts[i].pos.y;
                        float side = -wheel_pts[i].pos.x;
                        float expected = center_ground->height + slopes.x * along + slopes.y * side;
                        Vec3 point{pos.x + f.x * along + left.x * side, pos.y + f.y * along + left.y * side, expected + travel + 0.4f};
                        auto hit = phys.ground_contact(world, point, travel * 2.0f + 0.8f);
                        if (hit && hit->normal.z > 0.45f) {
                            touchdown.push_back(SupportPoint{along, side, hit->height, i});
                        }
                    }
                    float landed_pitch = pitch, landed_roll = roll;
                    suspension_chassis(dynamics, pitch, roll, touchdown, center_ground->height, slopes, handling, model.wheel_radius, model.wheel_radius_rear, dt, true);
                    pitch = landed_pitch;
                    roll = landed_roll;
                    for (size_t i = 0; i < 4; ++i) dynamics.wheel_contact[i] = (dynamics.wheel_compression[i] < 1.0f);
                    dynamics.heave = std::clamp(dynamics.heave, std::min(-0.01f, handling.suspension_lower_limit), std::max(0.01f, handling.suspension_upper_limit));
                    vertical_speed = 0.0f;
                    grounded = (dynamics.wheel_contact[0] || dynamics.wheel_contact[1] || dynamics.wheel_contact[2] || dynamics.wheel_contact[3]);
                } else {
                    vertical_speed = (impact > 4.0f) ? (impact * 0.12f) : 0.0f;
                    grounded = wheels_d && (vertical_speed == 0.0f);
                    float angular_keep = (wheels_d && impact > 2.0f) ? 0.35f : std::exp(-3.0f * dt);
                    dynamics.pitch_velocity *= angular_keep;
                    dynamics.roll_velocity *= angular_keep;
                }
            }
        }
    }

    float curb_clearance = 0.0f;
    for (float along : {reach + r_width, -reach - r_width}) {
        for (float side : {-0.8f, 0.8f}) {
            float dx = f.x * along + left.x * side;
            float dy = f.y * along + left.y * side;
            float expected = pos.z - (normal.x * dx + normal.y * dy) / std::max(0.4f, normal.z);
            Vec3 probe{pos.x + dx, pos.y + dy, expected + 0.4f};
            auto g = phys.ground_contact(world, probe, 0.75f);
            if (g && g->normal.z > 0.98f && g->height > expected && g->height - expected <= 0.4f && grounded) {
                curb_clearance = std::max(curb_clearance, g->height - expected);
            }
        }
    }

    Vec3 before_body = pos;
    resolve_map_body(phys, world, pos, normal, curb_clearance);

    if (wheels_down && pos.z < before_body.z) {
        pos.z = before_body.z;
        vertical_speed = std::max(0.0f, vertical_speed);
    }
    if (wheels_down && center_ground && center_ground->normal.z < 0.98f && pos.z < center_ground->height - 0.001f) {
        pos.z = center_ground->height;
        vertical_speed = std::max(0.0f, vertical_speed);
    }
    if (wheels_down && (pos.x != before_body.x || pos.y != before_body.y || pos.z != before_body.z)) {
        float top = std::max(before_body.z, pos.z) + model.half.z * 2.0f + rise_probe;
        auto g = phys.ground_contact(world, Vec3{pos.x, pos.y, top}, top - pos.z + 1.0f);
        if (g && g->normal.z > 0.45f && g->normal.z < 0.98f && g->height > pos.z) {
            pos.z = g->height;
            vertical_speed = std::max(0.0f, vertical_speed);
        }
    }
}

void Car::resolve_map_body(const Phys& phys, const World& world, Vec3& p, const Vec3& road_normal, float curb) {
    float radius = 0.24f;
    Vec3 half = model.half;

    std::vector<std::pair<Vec3, float>> probes;
    if (!model.support_spheres.empty()) {
        probes.reserve(model.support_spheres.size());
        for (const auto& s : model.support_spheres) {
            probes.push_back({s.center, std::max(0.05f, s.radius)});
        }
    } else {
        float r_sphere = 0.28f;
        float z_c = model.center.z;
        probes = {
            {{-half.x * 0.85f,  half.y * 0.90f, z_c}, r_sphere},
            {{ half.x * 0.85f,  half.y * 0.90f, z_c}, r_sphere},
            {{-half.x * 0.85f, -half.y * 0.90f, z_c}, r_sphere},
            {{ half.x * 0.85f, -half.y * 0.90f, z_c}, r_sphere},
            {{ 0.0f,           half.y * 0.95f, z_c}, r_sphere},
            {{ 0.0f,          -half.y * 0.95f, z_c}, r_sphere},
            {{-half.x * 0.95f, 0.0f,           z_c}, r_sphere},
            {{ half.x * 0.95f, 0.0f,           z_c}, r_sphere},
            {{-half.x * 0.40f, 0.0f, z_c + half.z * 0.80f}, r_sphere},
            {{ half.x * 0.40f, 0.0f, z_c + half.z * 0.80f}, r_sphere}
        };
    }

    Mat4 m = matrix();
    Vec3 f = forward();
    Vec3 left{-f.y, f.x, 0.0f};
    float lift = model.half.z + dynamics.heave;
    float bound = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z) +
                  std::sqrt(model.center.x * model.center.x + model.center.y * model.center.y + model.center.z * model.center.z) + 1.0f;
    Vec3 centre{p.x + m.m[8] * lift, p.y + m.m[9] * lift, p.z + m.m[10] * lift};
    auto candidates = phys.body_candidates(world, centre, bound);
    if (candidates.empty()) return;

    float mass_ratio = handling.mass / std::max(1.0f, handling.turn_mass);
    float separation_left = radius;

    for (int iter = 0; iter < 2; ++iter) {
        struct Contact {
            float depth = 0.0f;
            Vec3 n{0.0f, 0.0f, 0.0f};
            Vec3 arm{0.0f, 0.0f, 0.0f};
            float count = 0.0f;
        };
        std::optional<Contact> contact;

        for (const auto& [local, p_rad] : probes) {
            Vec3 arm{
                m.m[0] * local.x + m.m[4] * local.y + m.m[8] * local.z,
                m.m[1] * local.x + m.m[5] * local.y + m.m[9] * local.z,
                m.m[2] * local.x + m.m[6] * local.y + m.m[10] * local.z
            };
            Vec3 c{p.x + m.m[8] * lift + arm.x, p.y + m.m[9] * lift + arm.y, p.z + m.m[10] * lift + arm.z};
            float road_z = p.z - (road_normal.x * (c.x - p.x) + road_normal.y * (c.y - p.y)) / std::max(0.4f, road_normal.z);
            std::optional<GroundHit> bank_contact;

            if (m.m[10] > 0.5f) {
                if (c.z - p_rad < road_z + 0.3f + curb) {
                    auto g = phys.ground_contact(world, Vec3{c.x, c.y, road_z + 2.0f}, 2.5f);
                    if (g && g->normal.z > 0.45f && g->normal.z < 0.98f && g->height > road_z + 0.3f + curb) {
                        bank_contact = g;
                    }
                    if (!bank_contact) continue;
                }
            }

            Vec3 q = Phys::push_sphere_candidates(candidates, c, p_rad);
            Vec3 correction{q.x - c.x, q.y - c.y, q.z - c.z};
            float depth = std::sqrt(correction.x * correction.x + correction.y * correction.y + correction.z * correction.z);
            if (depth < 0.0001f) continue;

            Vec3 n{correction.x / depth, correction.y / depth, correction.z / depth};
            if (bank_contact) {
                dynamics.body_contact = true;
                n = bank_contact->normal;
                depth = std::max(0.0f, (bank_contact->height - c.z) * n.z + p_rad);
                if (depth < 0.0001f) continue;
            }

            if (m.m[10] > 0.5f && n.z < -0.3f) {
                float r_z = p.z - (road_normal.x * (c.x - p.x) + road_normal.y * (c.y - p.y)) / std::max(0.4f, road_normal.z);
                auto hit = phys.ground_contact(world, Vec3{c.x, c.y, r_z + 1.5f}, 1.7f);
                if (hit && hit->normal.z > 0.35f && hit->height >= r_z - 0.1f && hit->height <= r_z + 1.0f) {
                    if (hit->normal.z > 0.45f) continue;
                    p = pos; speed = 0.0f; lateral_speed = 0.0f; vertical_speed = 0.0f; return;
                }
            }

            if (n.z > 0.45f && !bank_contact) {
                if (m.m[10] > 0.5f) continue;
                auto g = phys.ground_contact(world, Vec3{c.x, c.y, c.z + p_rad}, p_rad * 2.0f);
                if (g && (g->normal.x * n.x + g->normal.y * n.y + g->normal.z * n.z) > 0.8f) continue;
            }

            if (contact) {
                float n_dot = n.x * contact->n.x + n.y * contact->n.y + n.z * contact->n.z;
                if (depth >= contact->depth - 0.02f && n_dot > 0.98f) {
                    if (depth > contact->depth + 0.02f) {
                        *contact = Contact{depth, n, arm, 1.0f};
                    } else {
                        contact->depth = std::max(contact->depth, depth);
                        contact->arm.x += arm.x; contact->arm.y += arm.y; contact->arm.z += arm.z;
                        contact->count += 1.0f;
                    }
                } else if (depth > contact->depth) {
                    *contact = Contact{depth, n, arm, 1.0f};
                }
            } else {
                contact = Contact{depth, n, arm, 1.0f};
            }
        }

        if (!contact) break;
        Vec3 avg_arm{contact->arm.x / contact->count, contact->arm.y / contact->count, contact->arm.z / contact->count};
        float separation = std::min(contact->depth, separation_left);
        p.x += contact->n.x * separation;
        p.y += contact->n.y * separation;
        p.z += contact->n.z * separation;
        separation_left -= separation;

        Vec3 omega{
            -left.x * dynamics.pitch_velocity + f.x * dynamics.roll_velocity,
            -left.y * dynamics.pitch_velocity + f.y * dynamics.roll_velocity,
            yaw_rate
        };
        Vec3 velocity{
            f.x * speed + left.x * lateral_speed + omega.y * avg_arm.z - omega.z * avg_arm.y,
            f.y * speed + left.y * lateral_speed + omega.z * avg_arm.x - omega.x * avg_arm.z,
            vertical_speed + omega.x * avg_arm.y - omega.y * avg_arm.x
        };
        float into = velocity.x * contact->n.x + velocity.y * contact->n.y + velocity.z * contact->n.z;
        if (into < -0.1f) {
            Vec3 torque{
                avg_arm.y * contact->n.z - avg_arm.z * contact->n.y,
                avg_arm.z * contact->n.x - avg_arm.x * contact->n.z,
                avg_arm.x * contact->n.y - avg_arm.y * contact->n.x
            };
            float t_sq = torque.x * torque.x + torque.y * torque.y + torque.z * torque.z;
            float impulse = -into * 1.05f / (1.0f + mass_ratio * t_sq);
            speed += impulse * (contact->n.x * f.x + contact->n.y * f.y);
            lateral_speed += impulse * (contact->n.x * left.x + contact->n.y * left.y);
            vertical_speed += impulse * contact->n.z;
            yaw_rate = std::clamp(yaw_rate + impulse * mass_ratio * torque.z, -6.0f, 6.0f);
        }
        if (separation_left <= 0.0f) break;
    }
}

void Car::drive(const Phys& phys, const World& world, float throttle, float steer_in, bool handbrake, float dt, TireFxSystem* tire_fx) {
    if (!std::isfinite(dt) || dt <= 0.0f || !std::isfinite(throttle) || !std::isfinite(steer_in)) return;

    float radius = std::sqrt(model.half.x * model.half.x + model.half.y * model.half.y + model.half.z * model.half.z);
    float angular = std::sqrt(yaw_rate * yaw_rate + dynamics.pitch_velocity * dynamics.pitch_velocity + dynamics.roll_velocity * dynamics.roll_velocity);
    float motion = std::sqrt(speed * speed + lateral_speed * lateral_speed + vertical_speed * vertical_speed) + angular * radius;
    float dt_capped = std::min(0.05f, dt);
    int steps = static_cast<int>(std::clamp(std::ceil(std::max(dt_capped * 60.0f, motion * dt_capped / 0.4f)), 1.0f, 6.0f));

    bool stopping = (throttle * speed < 0.0f && std::abs(speed) >= 0.5f);
    float sub_dt = dt_capped / static_cast<float>(steps);

    for (int s = 0; s < steps; ++s) {
        float pedal = (stopping && std::abs(speed) < 0.5f) ? 0.0f : std::clamp(throttle, -1.0f, 1.0f);
        drive_step(phys, world, pedal, std::clamp(steer_in, -1.0f, 1.0f), handbrake, sub_dt);
        if (stopping && std::abs(speed) < 0.5f) {
            speed = 0.0f;
        }
    }

    animate_wheels(stopping ? 0.0f : throttle, dt_capped);

    for (size_t i = 0; i < 4; ++i) {
        wheel_rotations[i] = dynamics.wheel_rotation[i];
        wheel_compressions[i] = dynamics.wheel_compression[i];
        wheel_contacts[i] = dynamics.wheel_contact[i];
    }

    if (tire_fx) {
        Mat4 m = matrix();
        Vec3 f = forward();
        Vec3 r = right();
        auto wheel_pts = model.wheels;
        if (wheel_pts.size() < 4) {
            float hx = std::max(0.6f, model.half.x * 0.85f);
            float hy = std::max(1.0f, model.half.y * 0.70f);
            float hz = -0.30f;
            wheel_pts = {
                {{-hx, hy, hz}, true},
                {{hx, hy, hz}, false},
                {{-hx, -hy, hz}, true},
                {{hx, -hy, hz}, false}
            };
        }
        for (size_t i = 0; i < wheel_pts.size() && i < 4; ++i) {
            uint64_t track_id = (id << 3) | static_cast<uint64_t>(i);
            bool in_contact = grounded && dynamics.wheel_contact[i];
            if (in_contact) {
                float wheel_steer = (wheel_pts[i].pos.y > 0.0f) ? steer : 0.0f;
                Vec3 w_right = r * std::cos(wheel_steer) + f * std::sin(wheel_steer);
                float rad = model.radius_at(wheel_pts[i].pos);
                float susp_z = wheel_pts[i].pos.z + dynamics.wheel_offset[i] - rad;
                Vec3 contact_pt{
                    m.m[12] + m.m[0] * wheel_pts[i].pos.x + m.m[4] * wheel_pts[i].pos.y + m.m[8] * susp_z,
                    m.m[13] + m.m[1] * wheel_pts[i].pos.x + m.m[5] * wheel_pts[i].pos.y + m.m[9] * susp_z,
                    m.m[14] + m.m[2] * wheel_pts[i].pos.x + m.m[6] * wheel_pts[i].pos.y + m.m[10] * susp_z
                };

                float slip = 0.0f;
                if (dynamics.wheel_state[i] == TyreState::Fixed) slip = 0.95f;
                else if (dynamics.wheel_state[i] == TyreState::Spinning) slip = 0.90f;
                else if (dynamics.wheel_state[i] == TyreState::Skidding) slip = 0.75f;
                else if (std::abs(lateral_speed) > 1.8f) slip = std::clamp(std::abs(lateral_speed) / 5.0f, 0.0f, 1.0f);

                tire_fx->add_wheel_sample(track_id, contact_pt, dynamics.support_normal, w_right, 0.12f, slip, speed, dt);
            } else {
                tire_fx->add_wheel_sample(track_id, pos, Vec3{0.0f, 0.0f, 1.0f}, r, 0.12f, 0.0f, speed, dt);
            }
        }
    }
}

void Car::step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx) {
    drive(phys, world, throttle, steer_input, handbrake, dt, tire_fx);
}

void Car::drive_breaking(const Phys& phys, World& world, Breakables& objects, float throttle, float steer_in, bool handbrake, float dt, TireFxSystem* tire_fx) {
    if (!std::isfinite(dt) || dt <= 0.0f || !std::isfinite(throttle) || !std::isfinite(steer_in)) return;

    float radius = std::sqrt(model.body_half.x * model.body_half.x + model.body_half.y * model.body_half.y + model.body_half.z * model.body_half.z);
    float angular = std::sqrt(yaw_rate * yaw_rate + dynamics.pitch_velocity * dynamics.pitch_velocity + dynamics.roll_velocity * dynamics.roll_velocity);
    float motion = std::sqrt(speed * speed + lateral_speed * lateral_speed + vertical_speed * vertical_speed) + angular * radius;
    float dt_capped = std::min(0.05f, dt);
    int steps = static_cast<int>(std::clamp(std::ceil(std::max(dt_capped * 60.0f, motion * dt_capped / 0.4f)), 1.0f, 6.0f));

    bool stopping = (throttle * speed < 0.0f && std::abs(speed) >= 0.5f);
    float sub_dt = dt_capped / static_cast<float>(steps);

    for (int s = 0; s < steps; ++s) {
        float keep = objects.hit(world, phys, *this, sub_dt);
        speed *= keep;
        lateral_speed *= keep;

        float pedal = (stopping && std::abs(speed) < 0.5f) ? 0.0f : std::clamp(throttle, -1.0f, 1.0f);
        drive_step(phys, world, pedal, std::clamp(steer_in, -1.0f, 1.0f), handbrake, sub_dt);
        if (stopping && std::abs(speed) < 0.5f) {
            speed = 0.0f;
        }
    }

    animate_wheels(stopping ? 0.0f : throttle, dt_capped);

    for (size_t i = 0; i < 4; ++i) {
        wheel_rotations[i] = dynamics.wheel_rotation[i];
        wheel_compressions[i] = dynamics.wheel_compression[i];
        wheel_contacts[i] = dynamics.wheel_contact[i];
    }

    if (tire_fx) {
        Mat4 m = matrix();
        Vec3 f = forward();
        Vec3 r = right();
        auto wheel_pts = model.wheels;
        if (wheel_pts.size() < 4) {
            float hx = std::max(0.6f, model.half.x * 0.85f);
            float hy = std::max(1.0f, model.half.y * 0.70f);
            float hz = -0.30f;
            wheel_pts = {
                {{-hx, hy, hz}, true},
                {{hx, hy, hz}, false},
                {{-hx, -hy, hz}, true},
                {{hx, -hy, hz}, false}
            };
        }
        for (size_t i = 0; i < wheel_pts.size() && i < 4; ++i) {
            uint64_t track_id = (id << 3) | static_cast<uint64_t>(i);
            bool in_contact = grounded && dynamics.wheel_contact[i];
            if (in_contact) {
                float wheel_steer = (wheel_pts[i].pos.y > 0.0f) ? steer : 0.0f;
                Vec3 w_right = r * std::cos(wheel_steer) + f * std::sin(wheel_steer);
                float rad = model.radius_at(wheel_pts[i].pos);
                float susp_z = wheel_pts[i].pos.z + dynamics.wheel_offset[i] - rad;
                Vec3 contact_pt{
                    m.m[12] + m.m[0] * wheel_pts[i].pos.x + m.m[4] * wheel_pts[i].pos.y + m.m[8] * susp_z,
                    m.m[13] + m.m[1] * wheel_pts[i].pos.x + m.m[5] * wheel_pts[i].pos.y + m.m[9] * susp_z,
                    m.m[14] + m.m[2] * wheel_pts[i].pos.x + m.m[6] * wheel_pts[i].pos.y + m.m[10] * susp_z
                };

                float slip = 0.0f;
                if (dynamics.wheel_state[i] == TyreState::Fixed) slip = 0.95f;
                else if (dynamics.wheel_state[i] == TyreState::Spinning) slip = 0.90f;
                else if (dynamics.wheel_state[i] == TyreState::Skidding) slip = 0.75f;
                else if (std::abs(lateral_speed) > 1.8f) slip = std::clamp(std::abs(lateral_speed) / 5.0f, 0.0f, 1.0f);

                tire_fx->add_wheel_sample(track_id, contact_pt, dynamics.support_normal, w_right, 0.12f, slip, speed, dt);
            } else {
                tire_fx->add_wheel_sample(track_id, pos, Vec3{0.0f, 0.0f, 1.0f}, r, 0.12f, 0.0f, speed, dt);
            }
        }
    }
}

void Car::step_breaking(const Phys& phys, World& world, Breakables& objects, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx) {
    drive_breaking(phys, world, objects, throttle, steer_input, handbrake, dt, tire_fx);
}

std::optional<float> Car::ray_body(const Vec3& origin, const Vec3& direction, float max_distance) const {
    Mat4 m = matrix();
    Vec3 relative{origin.x - m.m[12], origin.y - m.m[13], origin.z - m.m[14]};
    float enter = 0.0f;
    float exit = max_distance;
    for (int k = 0; k < 3; ++k) {
        float o = (relative.x * m.m[k * 4 + 0] + relative.y * m.m[k * 4 + 1] + relative.z * m.m[k * 4 + 2]) -
                  (k == 0 ? model.center.x : (k == 1 ? model.center.y : model.center.z));
        float d = (direction.x * m.m[k * 4 + 0] + direction.y * m.m[k * 4 + 1] + direction.z * m.m[k * 4 + 2]);
        float half = std::max(0.1f, (k == 0 ? model.half.x : (k == 1 ? model.half.y : model.half.z)));
        if (std::abs(d) < 1e-6f) {
            if (std::abs(o) > half) return std::nullopt;
        } else {
            float a = (-half - o) / d;
            float b = (half - o) / d;
            enter = std::max(enter, std::min(a, b));
            exit = std::min(exit, std::max(a, b));
        }
        if (enter > exit) return std::nullopt;
    }
    if (enter < 0.0f || enter > max_distance) return std::nullopt;
    return enter;
}

void Car::render() const {
    glPushMatrix();
    Mat4 m = matrix();
    glMultMatrixf(m.data());

    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);

    if (model.body_list != 0) {
        glCallList(model.body_list);
    }
    if (model.glass_list != 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glCallList(model.glass_list);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    for (const auto& d : model.doors) {
        if (d.index >= door_angles.size()) continue;
        float angle = door_angles[d.index];
        float sign = (d.index % 2 == 0) ? -1.0f : 1.0f;
        Vec3 h = d.hinge;
        if (d.body != 0) {
            glPushMatrix();
            glTranslatef(h.x, h.y, h.z);
            glRotatef(sign * angle * 65.0f, 0.0f, 0.0f, 1.0f);
            glTranslatef(-h.x, -h.y, -h.z);
            glCallList(d.body);
            glPopMatrix();
        }
        if (d.glass != 0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glPushMatrix();
            glTranslatef(h.x, h.y, h.z);
            glRotatef(sign * angle * 65.0f, 0.0f, 0.0f, 1.0f);
            glTranslatef(-h.x, -h.y, -h.z);
            glCallList(d.glass);
            glPopMatrix();
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }

    if (model.wheel_list != 0) {
        for (size_t i = 0; i < model.wheels.size(); ++i) {
            const auto& w = model.wheels[i];
            glPushMatrix();

            float susp_offset = 0.0f;
            if (i < 4) {
                susp_offset = dynamics.wheel_offset[i];
            } else if (i < wheel_compressions.size()) {
                susp_offset = (1.0f - wheel_compressions[i]) * 0.2f;
            }

            glTranslatef(w.pos.x, w.pos.y, w.pos.z + susp_offset);

            if (w.pos.y > 0.0f) {
                glRotatef(steer * (180.0f / 3.14159265f), 0.0f, 0.0f, 1.0f);
            }

            float wheel_rot = (i < 4) ? dynamics.wheel_rotation[i] : (i < wheel_rotations.size() ? wheel_rotations[i] : 0.0f);
            glRotatef(wheel_rot * (180.0f / 3.14159265f), 1.0f, 0.0f, 0.0f);

            if (w.is_left) {
                glScalef(-1.0f, 1.0f, 1.0f);
            }

            float rad = model.radius_at(w.pos);
            float scale = (model.wheel_radius > 0.001f) ? (rad / model.wheel_radius) : 1.0f;
            if (std::abs(scale - 1.0f) > 0.01f) {
                glScalef(scale, scale, scale);
            }

            glCallList(model.wheel_list);
            glPopMatrix();
        }
    }

    glPopMatrix();
}

void Car::toggle_headlights() {
    manual_lights = true;
    headlights_active = !headlights_active;
}

void Car::update_lights(float time_hour, float rain_intensity, float throttle, bool handbrake, float dt) {
    if (!manual_lights) {
        bool auto_on = (time_hour < 6.5f || time_hour > 19.5f || rain_intensity > 0.25f);
        headlights_active = auto_on;
    }

    float target_bright = headlights_active ? 1.0f : 0.0f;
    float rate = 5.0f * dt;
    if (headlight_brightness < target_bright) {
        headlight_brightness = std::min(target_bright, headlight_brightness + rate);
    } else if (headlight_brightness > target_bright) {
        headlight_brightness = std::max(target_bright, headlight_brightness - rate);
    }

    brake_lights_active = ((throttle < 0.0f && speed > 0.3f) || handbrake);
    reverse_lights_active = (current_gear == 0 && (throttle < 0.0f || speed < -0.1f));
}

void Car::render_lights(const Vec3& cam_pos) const {
    float d2_cam = (pos.x - cam_pos.x) * (pos.x - cam_pos.x) + (pos.y - cam_pos.y) * (pos.y - cam_pos.y);
    if (d2_cam > 80.0f * 80.0f) return;
    if (headlight_brightness <= 0.01f && !brake_lights_active && !reverse_lights_active) {
        return;
    }

    Vec3 f = forward();
    Vec3 r = right();
    Vec3 u = up();

    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);

    if (headlight_brightness > 0.02f && d2_cam < 35.0f * 35.0f) {
        glBlendFunc(GL_ONE, GL_ONE);

        auto draw_volumetric_beam = [&](const Vec3& local_light) {
            Vec3 start = pos + r * local_light.x + f * local_light.y + u * local_light.z;
            float beam_len = 30.0f;
            float radius = 2.6f;
            float dip = -0.5f;

            Vec3 target = start + f * beam_len + Vec3{0.0f, 0.0f, dip};
            float br = headlight_brightness * 0.65f;

            constexpr int CONE_SEGS = 8;
            constexpr float TAU = 6.2831853f;

            glBegin(GL_TRIANGLES);
            for (int i = 0; i < CONE_SEGS; ++i) {
                float a1 = static_cast<float>(i) * (TAU / static_cast<float>(CONE_SEGS));
                float a2 = static_cast<float>(i + 1) * (TAU / static_cast<float>(CONE_SEGS));

                Vec3 p1 = target + (r * std::cos(a1) + u * std::sin(a1)) * radius;
                Vec3 p2 = target + (r * std::cos(a2) + u * std::sin(a2)) * radius;

                glColor4f(br * 1.0f, br * 0.96f, br * 0.82f, 1.0f);
                glVertex3f(start.x, start.y, start.z);

                glColor4f(0.0f, 0.0f, 0.0f, 0.0f);
                glVertex3f(p1.x, p1.y, p1.z);
                glVertex3f(p2.x, p2.y, p2.z);
            }
            glEnd();
        };

        draw_volumetric_beam(model.headlight_l);
        draw_volumetric_beam(model.headlight_r);

        float ground_z = pos.z - model.half.z * 0.75f;
        Vec3 patch_center = pos + f * 14.0f;
        patch_center.z = ground_z;

        float pbr = headlight_brightness * 0.45f;
        glBegin(GL_TRIANGLE_FAN);
        glColor4f(pbr * 1.0f, pbr * 0.96f, pbr * 0.85f, 1.0f);
        glVertex3f(patch_center.x, patch_center.y, patch_center.z);

        glColor4f(0.0f, 0.0f, 0.0f, 0.0f);
        constexpr int PATCH_SEGS = 12;
        constexpr float TAU = 6.2831853f;
        for (int i = 0; i <= PATCH_SEGS; ++i) {
            float ang = static_cast<float>(i) * (TAU / static_cast<float>(PATCH_SEGS));
            float cx = std::cos(ang) * 4.8f;
            float cy = std::sin(ang) * 9.5f;
            Vec3 pt = patch_center + r * cx + f * cy;
            glVertex3f(pt.x, pt.y, pt.z);
        }
        glEnd();
    }

    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDisable(GL_DEPTH_TEST);

    auto draw_corona = [&](const Vec3& local_pt, const Vec3& normal, const Vec3& color, float base_radius, float alpha) {
        Vec3 world_pt = pos + r * local_pt.x + f * local_pt.y + u * local_pt.z;
        world_pt += normal * 0.08f;

        Vec3 to_cam = cam_pos - world_pt;
        float dist_sq = to_cam.x * to_cam.x + to_cam.y * to_cam.y + to_cam.z * to_cam.z;
        if (dist_sq < 1e-4f) return;
        float dist = std::sqrt(dist_sq);
        Vec3 cam_dir = to_cam / dist;

        float facing = cam_dir.x * normal.x + cam_dir.y * normal.y + cam_dir.z * normal.z;
        float view_factor = std::max(0.35f, 0.40f + 0.60f * std::max(0.0f, facing));

        float atten = std::min(1.0f, 150.0f / (dist + 8.0f));
        float rad = base_radius * (0.8f + 0.5f * view_factor) * (1.0f + 0.015f * std::min(dist, 60.0f));
        float final_a = alpha * view_factor * atten;

        Vec3 cam_up{0.0f, 0.0f, 1.0f};
        Vec3 cam_r{
            cam_up.y * cam_dir.z - cam_up.z * cam_dir.y,
            cam_up.z * cam_dir.x - cam_up.x * cam_dir.z,
            cam_up.x * cam_dir.y - cam_up.y * cam_dir.x
        };
        float r_len = std::sqrt(cam_r.x * cam_r.x + cam_r.y * cam_r.y + cam_r.z * cam_r.z);
        if (r_len > 1e-4f) { cam_r = cam_r / r_len; } else { cam_r = {1.0f, 0.0f, 0.0f}; }
        cam_up = Vec3{
            cam_dir.y * cam_r.z - cam_dir.z * cam_r.y,
            cam_dir.z * cam_r.x - cam_dir.x * cam_r.z,
            cam_dir.x * cam_r.y - cam_dir.y * cam_r.x
        };

        constexpr int SEGMENTS = 8;
        constexpr float TAU = 6.2831853f;

        float core_rad = rad * 0.32f;
        glBegin(GL_TRIANGLE_FAN);
        glColor4f(1.0f, 1.0f, 1.0f, final_a);
        glVertex3f(world_pt.x, world_pt.y, world_pt.z);
        for (int i = 0; i <= SEGMENTS; ++i) {
            float ang = static_cast<float>(i) * (TAU / static_cast<float>(SEGMENTS));
            float ca = std::cos(ang) * core_rad;
            float sa = std::sin(ang) * core_rad;
            Vec3 p = world_pt + cam_r * ca + cam_up * sa;
            glVertex3f(p.x, p.y, p.z);
        }
        glEnd();

        glBegin(GL_TRIANGLE_FAN);
        glColor4f(color.x, color.y, color.z, final_a * 0.85f);
        glVertex3f(world_pt.x, world_pt.y, world_pt.z);

        glColor4f(0.0f, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i <= SEGMENTS; ++i) {
            float ang = static_cast<float>(i) * (TAU / static_cast<float>(SEGMENTS));
            float ca = std::cos(ang) * rad;
            float sa = std::sin(ang) * rad;
            Vec3 p = world_pt + cam_r * ca + cam_up * sa;
            glVertex3f(p.x, p.y, p.z);
        }
        glEnd();
    };

    if (headlight_brightness > 0.02f) {
        Vec3 hl_col{1.0f, 0.96f, 0.82f};
        draw_corona(model.headlight_l, f, hl_col, 0.42f, headlight_brightness);
        draw_corona(model.headlight_r, f, hl_col, 0.42f, headlight_brightness);
    }

    Vec3 rear_normal = Vec3{-f.x, -f.y, -f.z};
    if (brake_lights_active) {
        Vec3 brake_col{1.0f, 0.12f, 0.08f};
        draw_corona(model.taillight_l, rear_normal, brake_col, 0.65f, 1.0f);
        draw_corona(model.taillight_r, rear_normal, brake_col, 0.65f, 1.0f);
    } else if (headlight_brightness > 0.02f) {
        Vec3 tail_col{0.85f, 0.08f, 0.08f};
        draw_corona(model.taillight_l, rear_normal, tail_col, 0.32f, headlight_brightness * 0.85f);
        draw_corona(model.taillight_r, rear_normal, tail_col, 0.32f, headlight_brightness * 0.85f);
    }

    if (reverse_lights_active) {
        Vec3 rev_col{0.92f, 0.95f, 1.0f};
        draw_corona(model.reverse_light, rear_normal, rev_col, 0.38f, 0.95f);
    }

    glEnable(GL_FOG);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glShadeModel(GL_FLAT);
}

VehicleManager VehicleManager::load(World& world, GlGpu& gpu) {
    VehicleManager mgr;
    if (auto p = resolve_path(world.root, "data/vehicles.ide")) {
        mgr.defs = parse_vehicles_ide(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "data/handling.cfg")) {
        mgr.handling_table = parse_handling(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "data/carcols.dat")) {
        mgr.carcols = parse_carcols(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "models/generic/vehicle.txd")) {
        auto buf = read_binary_file(*p);
        if (!buf.empty()) {
            if (auto images = parse_txd(buf)) {
                for (const auto& img : *images) {
                    mgr.m_generic_textures[to_lower(img.name)] = gpu.texture(img);
                }
            }
        }
    }
    if (mgr.m_generic_textures.empty()) {
        if (auto d = world.read_file("vehicle.txd")) {
            if (auto images = parse_txd(*d)) {
                for (const auto& img : *images) {
                    mgr.m_generic_textures[to_lower(img.name)] = gpu.texture(img);
                }
            }
        }
    }
    return mgr;
}

uint32_t VehicleManager::get_or_load_texture(World& world, GlGpu& gpu, const std::string& txd_name, const std::string& tex_name) {
    std::string txd_low = to_lower(txd_name);
    std::string tex_low = to_lower(tex_name);

    auto txd_it = m_txd_cache.find(txd_low);
    if (txd_it != m_txd_cache.end()) {
        auto tex_it = txd_it->second.find(tex_low);
        if (tex_it != txd_it->second.end()) {
            return tex_it->second;
        }
    } else {
        auto d = world.read_file(txd_name + ".txd");
        if (d) {
            auto images = parse_txd(*d);
            if (images) {
                for (const auto& img : *images) {
                    m_txd_cache[txd_low][to_lower(img.name)] = gpu.texture(img);
                }
            }
        } else {
            m_txd_cache[txd_low] = {};
        }
        auto tex_it = m_txd_cache[txd_low].find(tex_low);
        if (tex_it != m_txd_cache[txd_low].end()) {
            return tex_it->second;
        }
    }

    auto gen_it = m_generic_textures.find(tex_low);
    if (gen_it != m_generic_textures.end()) {
        return gen_it->second;
    }

    return gpu.white_texture();
}

std::optional<CarModel> VehicleManager::load_model(World& world, GlGpu& gpu, size_t def_idx, const std::array<Color3, 4>& paint) {
    if (def_idx >= defs.size()) return std::nullopt;
    const auto& def = defs[def_idx];

    std::string cache_key = def.model + "_" +
        std::to_string(paint[0][0]) + "," + std::to_string(paint[0][1]) + "," + std::to_string(paint[0][2]) + "_" +
        std::to_string(paint[1][0]) + "," + std::to_string(paint[1][1]) + "," + std::to_string(paint[1][2]);

    auto cache_it = m_model_cache.find(cache_key);
    if (cache_it != m_model_cache.end()) {
        return cache_it->second;
    }

    auto dff_data = world.read_file(def.model + ".dff");
    if (!dff_data) return std::nullopt;

    std::vector<ColSphere> support_spheres;
    auto cols = parse_col(*dff_data);
    for (const auto& c_item : cols) {
        if (str_iequals(c_item.name, def.model) || str_iequals(c_item.name, def.model + "_col")) {
            support_spheres = c_item.spheres;
            break;
        }
    }
    if (support_spheres.empty() && !cols.empty()) {
        support_spheres = cols[0].spheres;
    }

    auto atomics = dff_atomics(*dff_data);
    if (!atomics) return std::nullopt;

    Model body_opaque;
    Model body_glass;
    std::optional<Geometry> own_wheel;

    std::vector<std::pair<std::string, FrameMatrix>> frames;
    for (const auto& f : atomics->second) {
        frames.push_back({f.name, f.matrix});
    }

    struct DoorData {
        Vec3 hinge{0.0f, 0.0f, 0.0f};
        Model opaque;
        Model glass;
    };
    std::unordered_map<size_t, DoorData> door_map;

    auto door_idx_of = [](std::string_view name) -> std::optional<size_t> {
        static const std::string_view s_door_names[] = {"door_lf", "door_rf", "door_lr", "door_rr"};
        for (size_t i = 0; i < 4; ++i) {
            if (name.rfind(s_door_names[i], 0) == 0) return i;
        }
        return std::nullopt;
    };

    for (auto& atom : atomics->first) {
        std::string n = to_lower(atom.name);
        if (n.rfind("wheel", 0) == 0) {
            if (!own_wheel) own_wheel = atom.geom;
            continue;
        }
        if (n.find("_dam") != std::string::npos ||
            n.find("_vlo") != std::string::npos ||
            n.find("_lo") != std::string::npos ||
            n.rfind("ug_", 0) == 0 ||
            n.find("shadow") != std::string::npos) {
            continue;
        }

        auto d_opt = door_idx_of(n);
        if (d_opt) {
            transform(atom.geom, atom.matrix);
            Geometry opaque_g = atom.geom;
            Geometry glass_g = atom.geom;
            for (size_t mi = 0; mi < atom.geom.materials.size(); ++mi) {
                auto& mat = opaque_g.materials[mi];
                mat.color = paint_color(mat.color, paint);
                if (mat.color[3] < 255) {
                    if (mi < opaque_g.parts.size()) opaque_g.parts[mi].clear();
                } else {
                    if (mi < glass_g.parts.size()) glass_g.parts[mi].clear();
                }
            }
            Vec3 hinge{atom.matrix[3][0], atom.matrix[3][1], atom.matrix[3][2]};
            auto& dd = door_map[*d_opt];
            dd.hinge = hinge;
            dd.opaque.geoms.push_back(std::move(opaque_g));
            dd.glass.geoms.push_back(std::move(glass_g));
            continue;
        }

        transform(atom.geom, atom.matrix);

        Geometry opaque_g = atom.geom;
        Geometry glass_g = atom.geom;
        for (size_t mi = 0; mi < atom.geom.materials.size(); ++mi) {
            auto& mat = opaque_g.materials[mi];
            mat.color = paint_color(mat.color, paint);

            if (mat.color[3] < 255) {
                if (mi < opaque_g.parts.size()) opaque_g.parts[mi].clear();
            } else {
                if (mi < glass_g.parts.size()) glass_g.parts[mi].clear();
            }
        }
        body_opaque.geoms.push_back(std::move(opaque_g));
        body_glass.geoms.push_back(std::move(glass_g));
    }

    if (body_opaque.geoms.empty()) return std::nullopt;

    auto build_tex_table = [&](const Model& m) {
        std::vector<std::vector<uint32_t>> table;
        for (const auto& g : m.geoms) {
            std::vector<uint32_t> row;
            for (const auto& mat : g.materials) {
                if (mat.texture) {
                    row.push_back(get_or_load_texture(world, gpu, def.txd, *mat.texture));
                } else {
                    row.push_back(gpu.white_texture());
                }
            }
            table.push_back(row);
        }
        return table;
    };

    uint32_t body_list = gpu.vehicle_model(body_opaque, build_tex_table(body_opaque));
    uint32_t glass_list = gpu.vehicle_model(body_glass, build_tex_table(body_glass));

    std::vector<CarDoor> doors;
    for (const auto& [idx, dd] : door_map) {
        uint32_t door_body = dd.opaque.geoms.empty() ? 0 : gpu.vehicle_model(dd.opaque, build_tex_table(dd.opaque));
        uint32_t door_glass = dd.glass.geoms.empty() ? 0 : gpu.vehicle_model(dd.glass, build_tex_table(dd.glass));
        doors.push_back(CarDoor{idx, dd.hinge, door_body, door_glass});
    }

    if (!own_wheel && def.wheel_model_id && *def.wheel_model_id > 0) {
        for (const auto& obj : world.defs) {
            if (obj.id == *def.wheel_model_id) {
                if (auto wd = world.read_file(obj.model + ".dff")) {
                    if (auto watom = dff_atomics(*wd)) {
                        if (!watom->first.empty()) {
                            own_wheel = watom->first[0].geom;
                        }
                    }
                }
                break;
            }
        }
    }

    uint32_t wheel_list = 0;
    float wheel_radius = def.wheel_scale_front.value_or(0.7f) * 0.5f;
    float wheel_radius_rear = def.wheel_scale_rear.value_or(wheel_radius * 2.0f) * 0.5f;

    if (own_wheel) {
        float min_z = 1e9f, max_z = -1e9f;
        for (const auto& p : own_wheel->pos) {
            min_z = std::min(min_z, p.z);
            max_z = std::max(max_z, p.z);
        }
        float diam = max_z - min_z;
        float target_diam = def.wheel_scale_front.value_or(0.7f);
        float s = (diam > 0.05f) ? (target_diam / diam) : 1.0f;
        for (auto& p : own_wheel->pos) {
            p.x *= s; p.y *= s; p.z *= s;
        }
        Model wm;
        wm.geoms.push_back(*own_wheel);
        wheel_list = gpu.vehicle_model(wm, build_tex_table(wm));
    }

    std::vector<WheelPlacement> wheels;
    for (const auto& f : frames) {
        std::string fn = to_lower(f.first);
        if (fn.rfind("wheel_", 0) == 0 && (fn.find("_dummy") != std::string::npos || fn == "wheel_front" || fn == "wheel_rear")) {
            if (fn.find("_m") == std::string::npos) {
                Vec3 w_pos{f.second[3][0], f.second[3][1], f.second[3][2]};
                bool is_left = (fn.find("_l") != std::string::npos) || (w_pos.x < -0.1f);
                wheels.push_back({w_pos, is_left});
            }
        }
    }

    Vec3 min_pt{1e9f, 1e9f, 1e9f};
    Vec3 max_pt{-1e9f, -1e9f, -1e9f};
    for (const auto& g : body_opaque.geoms) {
        for (const auto& p : g.pos) {
            min_pt.x = std::min(min_pt.x, p.x); max_pt.x = std::max(max_pt.x, p.x);
            min_pt.y = std::min(min_pt.y, p.y); max_pt.y = std::max(max_pt.y, p.y);
            min_pt.z = std::min(min_pt.z, p.z); max_pt.z = std::max(max_pt.z, p.z);
        }
    }
    for (const auto& [idx, dd] : door_map) {
        for (const auto& g : dd.opaque.geoms) {
            for (const auto& p : g.pos) {
                min_pt.x = std::min(min_pt.x, p.x); max_pt.x = std::max(max_pt.x, p.x);
                min_pt.y = std::min(min_pt.y, p.y); max_pt.y = std::max(max_pt.y, p.y);
                min_pt.z = std::min(min_pt.z, p.z); max_pt.z = std::max(max_pt.z, p.z);
            }
        }
    }

    Vec3 half{
        (max_pt.x - min_pt.x) * 0.5f,
        (max_pt.y - min_pt.y) * 0.5f,
        (max_pt.z - min_pt.z) * 0.5f
    };
    Vec3 center{
        (min_pt.x + max_pt.x) * 0.5f,
        (min_pt.y + max_pt.y) * 0.5f,
        (min_pt.z + max_pt.z) * 0.5f
    };

    Vec3 seat{-half.x * 0.4f, 0.0f, 0.0f};
    Vec3 headlight_l{-half.x * 0.72f, half.y * 0.95f, -0.05f};
    Vec3 headlight_r{half.x * 0.72f, half.y * 0.95f, -0.05f};
    Vec3 taillight_l{-half.x * 0.72f, -half.y * 0.95f, 0.05f};
    Vec3 taillight_r{half.x * 0.72f, -half.y * 0.95f, 0.05f};
    Vec3 reverse_light{0.0f, -half.y * 0.95f, 0.05f};
    Vec3 exhaust{-half.x * 0.5f, -half.y * 0.98f, -half.z * 0.6f};

    for (const auto& f : frames) {
        std::string fn = to_lower(f.first);
        if (str_iequals(f.first, "ped_frontseat")) {
            seat = Vec3{-std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
        } else if (fn == "headlight_l" || fn == "headlights_l") {
            headlight_l = Vec3{-std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
        } else if (fn == "headlight_r" || fn == "headlights_r") {
            headlight_r = Vec3{std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
        } else if (fn == "headlights" || fn == "headlight") {
            float x_off = std::abs(f.second[3][0]);
            if (x_off < 0.1f) x_off = half.x * 0.72f;
            headlight_l = Vec3{-x_off, f.second[3][1], f.second[3][2]};
            headlight_r = Vec3{x_off, f.second[3][1], f.second[3][2]};
        } else if (fn == "taillight_l" || fn == "taillights_l") {
            taillight_l = Vec3{-std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
        } else if (fn == "taillight_r" || fn == "taillights_r") {
            taillight_r = Vec3{std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
        } else if (fn == "taillights" || fn == "taillight") {
            float x_off = std::abs(f.second[3][0]);
            if (x_off < 0.1f) x_off = half.x * 0.72f;
            taillight_l = Vec3{-x_off, f.second[3][1], f.second[3][2]};
            taillight_r = Vec3{x_off, f.second[3][1], f.second[3][2]};
            reverse_light = Vec3{0.0f, f.second[3][1], f.second[3][2]};
        } else if (fn == "exhaust") {
            exhaust = Vec3{f.second[3][0], f.second[3][1], f.second[3][2]};
        }
    }

    CarModel cm;
    cm.body_list = body_list;
    cm.glass_list = glass_list;
    cm.wheel_list = wheel_list;
    cm.wheels = std::move(wheels);
    cm.doors = std::move(doors);
    cm.support_spheres = std::move(support_spheres);
    cm.half = half;
    cm.body_half = half;
    cm.center = center;
    cm.seat = seat;
    cm.headlight_l = headlight_l;
    cm.headlight_r = headlight_r;
    cm.taillight_l = taillight_l;
    cm.taillight_r = taillight_r;
    cm.reverse_light = reverse_light;
    cm.exhaust = exhaust;
    cm.wheel_radius = wheel_radius;
    cm.wheel_radius_rear = wheel_radius_rear;
    m_model_cache[cache_key] = cm;
    return cm;
}

std::optional<size_t> VehicleManager::spawn(
    World& world,
    GlGpu& gpu,
    std::string_view model_name,
    Vec3 pos,
    float yaw,
    int c1,
    int c2
) {
    size_t def_idx = defs.size();
    for (size_t i = 0; i < defs.size(); ++i) {
        if (str_iequals(defs[i].model, model_name)) {
            def_idx = i;
            break;
        }
    }
    if (def_idx >= defs.size()) return std::nullopt;
    const auto& def = defs[def_idx];

    CarHandling ch;
    auto h_it = handling_table.find(def.handling_id);
    if (h_it != handling_table.end() && h_it->second.car) {
        ch = *h_it->second.car;
    }

    Color3 paint_col1{180, 25, 25};
    Color3 paint_col2{255, 255, 255};

    auto cols_it = carcols.cars.find(to_lower(def.model));
    if (cols_it != carcols.cars.end() && !cols_it->second.empty()) {
        size_t pick = 0;
        uint16_t id1 = (c1 >= 0) ? static_cast<uint16_t>(c1) : cols_it->second[pick][0];
        uint16_t id2 = (c2 >= 0) ? static_cast<uint16_t>(c2) : cols_it->second[pick][1];
        if (id1 < carcols.colours.size() && carcols.colours[id1]) paint_col1 = *carcols.colours[id1];
        if (id2 < carcols.colours.size() && carcols.colours[id2]) paint_col2 = *carcols.colours[id2];
    }

    std::array<Color3, 4> paint{paint_col1, paint_col2, paint_col1, paint_col2};
    auto cm = load_model(world, gpu, def_idx, paint);
    if (!cm) return std::nullopt;

    Car car;
    static uint64_t s_car_counter = 1;
    car.id = s_car_counter++;
    car.name = def.model;
    car.def_index = def_idx;
    car.handling = ch;
    car.model = std::move(*cm);
    car.pos = pos;
    car.yaw = yaw;
    car.bike = (def.vehicle_type == "bike" || def.vehicle_type == "bmx" || car.model.wheels.size() == 2);
    car.manual_lights = false;
    car.headlights_active = false;
    car.headlight_brightness = 0.0f;

    cars.push_back(std::move(car));
    return cars.size() - 1;
}

std::optional<size_t> VehicleManager::spawn(
    World& world,
    GlGpu& gpu,
    uint32_t model_id,
    Vec3 pos,
    float yaw,
    int c1,
    int c2
) {
    for (const auto& def : defs) {
        if (def.id == model_id) {
            return spawn(world, gpu, def.model, pos, yaw, c1, c2);
        }
    }
    return std::nullopt;
}

bool ambient_vehicle(const VehicleDef& d) {
    bool kind_match = (d.vehicle_type == "car" || d.vehicle_type == "bike" || d.vehicle_type == "bmx");
    bool class_match = (d.vehicle_class == "normal" || d.vehicle_class == "poorfamily" || d.vehicle_class == "richfamily" ||
                        d.vehicle_class == "executive" || d.vehicle_class == "worker" || d.vehicle_class == "big" ||
                        d.vehicle_class == "taxi" || d.vehicle_class == "moped" || d.vehicle_class == "motorbike" ||
                        d.vehicle_class == "bicycle");
    if (!kind_match || !class_match) return false;
    if (d.handling_id.rfind("RC", 0) == 0) return false;
    if (d.model == "rhino" || d.model == "barracks" || d.model == "enforcer" || d.model == "swatvan" ||
        d.model == "combine" || d.model == "tractor" || d.model == "dumper" || d.model == "dozer" ||
        d.model == "forklift" || d.model == "mower") return false;
    return true;
}

bool spawn_clear(const Phys& phys, const World& world, Vec3 p, float yaw, Vec3 half) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
        !std::isfinite(half.x) || !std::isfinite(half.y) || !std::isfinite(half.z) ||
        !std::isfinite(yaw)) {
        return false;
    }
    Vec2 f{std::cos(yaw), std::sin(yaw)};
    Vec2 side{-f.y, f.x};
    float width = std::max(0.3f, half.x);
    float length = std::max(0.5f, half.y);
    auto point = [&](float along, float across, float z) {
        return Vec3{
            p.x + f.x * along + side.x * across,
            p.y + f.y * along + side.y * across,
            p.z + z
        };
    };
    for (float along : {-length * 0.8f, length * 0.8f}) {
        for (float across : {-width * 0.8f, width * 0.8f}) {
            auto g = phys.ground_contact(world, point(along, across, 0.5f), 1.6f);
            if (!g.has_value() || g->normal.z <= 0.60f || std::abs(g->height - p.z) >= 1.25f) {
                return false;
            }
        }
    }
    int rows = static_cast<int>(std::ceil(width * 2.0f / 0.4f));
    int columns = static_cast<int>(std::ceil(length * 2.0f / 0.4f));
    for (int row = 0; row <= rows; ++row) {
        float across = -width + 2.0f * width * static_cast<float>(row) / static_cast<float>(rows);
        Vec3 origin = point(-length, across, 0.85f);
        if (phys.raycast(world, origin, Vec3{f.x, f.y, 0.0f}, length * 2.0f).has_value()) {
            return false;
        }
        for (int col = 0; col <= columns; ++col) {
            float along = -length + 2.0f * length * static_cast<float>(col) / static_cast<float>(columns);
            Vec3 q = point(along, across, 0.85f);
            Vec3 pushed = phys.push_sphere(world, q, 0.18f);
            float dx = pushed.x - q.x;
            float dy = pushed.y - q.y;
            float dz = pushed.z - q.z;
            if (dx * dx + dy * dy + dz * dz > 0.0001f) {
                return false;
            }
        }
    }
    return true;
}

void VehicleManager::despawn_distant(
    Vec3 at,
    std::optional<size_t>& driving,
    std::optional<CarEntry>& entering,
    std::optional<CarExit>& exiting,
    float max_dist
) {
    if (cars.empty()) return;

    std::vector<Car> keep;
    keep.reserve(cars.size());
    std::optional<size_t> new_driving;

    for (size_t i = 0; i < cars.size(); ++i) {
        auto& c = cars[i];
        bool is_driving = (driving.has_value() && *driving == i);
        bool is_entering = (entering.has_value() && entering->car == i);
        bool is_exiting = (exiting.has_value() && exiting->car == i);
        float d = std::hypot(c.pos.x - at.x, c.pos.y - at.y);

        bool keep_it = is_driving || is_entering || is_exiting || (c.mission_role != 0);
        if (!keep_it) {
            if (c.traffic.has_value()) {
                // Despawn traffic car if far away or fell through the world
                keep_it = (d <= max_dist && c.pos.z > -100.0f);
            } else if (c.health <= 0.0f) {
                // Despawn wrecked car if beyond 50m
                keep_it = (d <= 50.0f);
            } else {
                // Parked or spawned non-traffic car
                keep_it = (d <= 250.0f && c.pos.z > -100.0f);
            }
        }

        if (keep_it) {
            size_t new_idx = keep.size();
            if (is_driving) new_driving = new_idx;
            if (is_entering) entering->car = new_idx;
            if (is_exiting) exiting->car = new_idx;
            keep.push_back(std::move(c));
        }
    }

    cars = std::move(keep);
    driving = new_driving;
}

void VehicleManager::step(const Phys& phys, const World& world, float dt) {
    for (auto& car : cars) {
        car.step(phys, world, 0.0f, 0.0f, false, dt, &tire_fx);
    }
    tire_fx.update(dt);
}

void VehicleManager::render(float ambient) const {
    setup_vehicle_lighting(ambient);
    for (const auto& car : cars) {
        if (view.has_value()) {
            const auto& [eye, fwd] = *view;
            float dx = car.pos.x - eye.x;
            float dy = car.pos.y - eye.y;
            float dz = car.pos.z - eye.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > 160.0f * 160.0f) continue;
            if (d2 > 25.0f && dx * fwd.x + dy * fwd.y + dz * fwd.z < -car.model.half.y) continue;
        }
        car.render();
    }
    end_vehicle_lighting();
}

void VehicleManager::render(const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir) const {
    setup_vehicle_lighting(ambient, directional, sun_dir);
    for (const auto& car : cars) {
        if (view.has_value()) {
            const auto& [eye, fwd] = *view;
            float dx = car.pos.x - eye.x;
            float dy = car.pos.y - eye.y;
            float dz = car.pos.z - eye.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > 160.0f * 160.0f) continue;
            if (d2 > 25.0f && dx * fwd.x + dy * fwd.y + dz * fwd.z < -car.model.half.y) continue;
        }
        car.render();
    }
    end_vehicle_lighting();
}

void VehicleManager::render_lights(const Vec3& cam_pos) const {
    for (const auto& car : cars) {
        float dx = car.pos.x - cam_pos.x;
        float dy = car.pos.y - cam_pos.y;
        if (dx * dx + dy * dy > 80.0f * 80.0f) continue;
        car.render_lights(cam_pos);
    }
}

void VehicleManager::render_tire_fx(const Vec3& cam_pos, const Vec3& ambient_light) const {
    tire_fx.render(cam_pos, ambient_light);
}

std::optional<Vec3> Car::exit_point(const Phys& phys, const World& world) const {
    if (std::abs(speed) > 2.0f) return std::nullopt;
    Vec3 f = forward();
    for (float side : {1.0f, -1.0f}) {
        float gap = model.half.x + 0.75f;
        Vec3 p{pos.x - f.y * gap * side, pos.y + f.x * gap * side, pos.z};
        auto z = phys.ground(world, Vec3{p.x, p.y, p.z + 1.0f}, 3.0f);
        if (!z) continue;
        Vec3 center{p.x, p.y, *z + 0.9f};
        Vec3 q = phys.push_sphere(world, center, 0.4f);
        if (distance(center, q) < 0.05f) {
            return Vec3{p.x, p.y, *z};
        }
    }
    return std::nullopt;
}

std::optional<Vec3> Car::door_for(const Car& car, bool right, const Phys& phys, const World& world) {
    Mat4 m = car.matrix();
    float side = right ? 1.0f : -1.0f;
    float x = car.model.half.x + 0.55f;
    Vec3 p{
        car.pos.x + m.m[0] * x * side + m.m[4] * car.model.seat.y,
        car.pos.y + m.m[1] * x * side + m.m[5] * car.model.seat.y,
        car.pos.z
    };
    auto z = phys.ground(world, Vec3{p.x, p.y, p.z + 1.5f}, 3.0f);
    if (!z) return std::nullopt;
    Vec3 center{p.x, p.y, *z + 0.9f};
    Vec3 clear = phys.push_sphere(world, center, 0.4f);
    if (distance(center, clear) > 0.2f) return std::nullopt;
    return Vec3{p.x, p.y, *z};
}

Vec3 Car::push_person(const Vec3& p) const {
    if (std::abs(p.x - pos.x) > 6.0f || std::abs(p.y - pos.y) > 6.0f || p.z > pos.z + 1.8f || p.z + 1.5f < pos.z) return p;
    Vec3 f = forward();
    float dx = p.x - pos.x;
    float dy = p.y - pos.y;
    float along = dx * f.x + dy * f.y;
    float side = -dx * f.y + dy * f.x;
    float length = model.half.y + 0.4f;
    float width = model.half.x + 0.4f;
    if (std::abs(along) >= length || std::abs(side) >= width) return p;
    if (length - std::abs(along) < width - std::abs(side)) {
        along = (along >= 0.0f) ? length : -length;
    } else {
        side = (side >= 0.0f) ? width : -width;
    }
    return Vec3{pos.x + along * f.x - side * f.y, pos.y + along * f.y + side * f.x, p.z};
}

std::optional<CarEntry> CarEntry::create(
    size_t i,
    const Car& car,
    Vec3 start,
    const Phys& phys,
    const World& world,
    bool jacked,
    const Cj* cj
) {
    Mat4 m = car.matrix();
    Vec2 delta{start.x - car.pos.x, start.y - car.pos.y};
    bool right = (delta.x * m.m[0] + delta.y * m.m[1]) > 0.0f;
    auto door = Car::door_for(car, right, phys, world);
    if (!door) return std::nullopt;
    float d = distance(start, *door);
    if (d > 2.8f) return std::nullopt;

    CarEntry e;
    e.car = i;
    e.time = 0.0f;
    e.approach = std::clamp(d / 2.6f, 0.25f, 1.1f);
    e.start = start;
    e.door = *door;
    e.right = right;
    e.jacked = jacked;
    e.driver_removed = false;

    std::string_view getin_key = right ? "car_getin_r" : "car_getin_l";
    std::string_view close_key = right ? "car_close_r" : "car_close_l";
    if (cj) {
        e.getin = cj->car_clip_duration(getin_key).value_or(1.0f);
        e.close = cj->car_clip_duration(close_key).value_or(0.6f);
    } else {
        e.getin = 1.0f;
        e.close = 0.6f;
    }

    Vec3 s = car.model.seat;
    float lift = cj ? cj->lift_height() : 0.95f;
    e.seat = Vec3{
        m.m[12] + m.m[0] * s.x + m.m[4] * s.y + m.m[8] * s.z,
        m.m[13] + m.m[1] * s.x + m.m[5] * s.y + m.m[9] * s.z,
        m.m[14] + m.m[2] * s.x + m.m[6] * s.y + m.m[10] * s.z - lift
    };
    e.has_seat = true;
    return e;
}

std::optional<std::pair<CarExit, Vec3>> CarExit::create(
    size_t i,
    const Car& car,
    Vec3 target,
    const Cj& cj
) {
    Mat4 m = car.matrix();
    Vec2 delta{target.x - car.pos.x, target.y - car.pos.y};
    bool right = (delta.x * m.m[0] + delta.y * m.m[1]) > 0.0f;
    std::string_view getout_key = right ? "car_getout_r" : "car_getout_l";
    std::string_view close_key = right ? "car_close_out_r" : "car_close_out_l";
    auto getout = cj.car_clip_duration(getout_key);
    auto close = cj.car_clip_duration(close_key);
    if (!getout || !close || !std::isfinite(*getout) || !std::isfinite(*close) || *getout <= 0.0f || *close <= 0.0f) {
        return std::nullopt;
    }
    Vec3 s = car.model.seat;
    Vec3 seat{
        m.m[12] + m.m[0] * s.x + m.m[4] * s.y + m.m[8] * s.z,
        m.m[13] + m.m[1] * s.x + m.m[5] * s.y + m.m[9] * s.z,
        m.m[14] + m.m[2] * s.x + m.m[6] * s.y + m.m[10] * s.z - cj.lift_height()
    };
    CarExit e;
    e.car = i;
    e.time = 0.0f;
    e.getout = *getout;
    e.close = *close;
    e.right = right;
    e.target = target;
    e.opened = false;
    return std::make_pair(e, seat);
}

}
