#include "sa/car.hpp"
#include "sa/dat.hpp"
#include "sa/gl.hpp"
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

    Mat4 m;
    m.m[0] = x.x;
    m.m[1] = x.y;
    m.m[2] = x.z;
    m.m[3] = 0.0f;

    m.m[4] = y.x;
    m.m[5] = y.y;
    m.m[6] = y.z;
    m.m[7] = 0.0f;

    m.m[8] = z.x;
    m.m[9] = z.y;
    m.m[10] = z.z;
    m.m[11] = 0.0f;

    m.m[12] = pos.x;
    m.m[13] = pos.y;
    m.m[14] = pos.z;
    m.m[15] = 1.0f;
    return m;
}

static inline float slow(float val, float decel) {
    if (val > 0.0f) return std::max(0.0f, val - decel);
    if (val < 0.0f) return std::min(0.0f, val + decel);
    return 0.0f;
}

static inline void spring_axis(float& val, float& vel, float target, float stiffness, float damping, float dt) {
    vel = (vel + stiffness * (target - val) * dt) / (1.0f + damping * dt + stiffness * dt * dt);
    val += vel * dt;
}

void Car::step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx) {
    if (dt <= 0.0f) return;
    dt = std::min(dt, 0.05f);

    float max_steer = std::clamp(handling.steering_lock, 1.0f, 60.0f) * (3.1415926535f / 180.0f);
    raw_steer += (steer_input - raw_steer) * std::min(1.0f, 10.0f * dt);
    steer = max_steer * std::abs(raw_steer) * raw_steer;

    bool countersteering = (steer * lateral_speed > 0.0f) && (std::abs(lateral_speed) > 2.0f);
    if (grounded && std::abs(speed) > 0.5f && !handbrake && !countersteering) {
        float grip_val = std::max(0.05f, handling.traction_multiplier);
        float grip_ratio = (180.0f * grip_val) / (speed * speed + 1.0f);
        float max_angle = std::asin(std::clamp(grip_ratio, 0.06f, 1.0f));
        steer *= std::min(1.0f, max_angle / max_steer);
    }

    float vmax = std::max(12.0f, handling.max_velocity / 3.6f);
    float reverse_max = std::max(10.0f, vmax * 0.28f);
    uint32_t gears = std::clamp(handling.gears, 1u, 6u);
    float half_step = 0.5f * vmax / static_cast<float>(gears);

    auto gear_max = [&](uint32_t g) -> float {
        if (g == 0) return reverse_max;
        return static_cast<float>(g) * (vmax - half_step) / static_cast<float>(gears) + half_step;
    };

    if (speed > 0.5f || (throttle > 0.0f && speed >= -0.2f)) {
        if (current_gear == 0) current_gear = 1;
        for (uint32_t iter = 0; iter <= gears; ++iter) {
            float prev = gear_max(current_gear - 1);
            float up_shift = (current_gear == gears) ? vmax : (prev + 0.6667f * (gear_max(current_gear) - prev));
            float down_shift = (current_gear <= 1) ? -0.5f : (gear_max(current_gear - 2) + 0.42f * (prev - gear_max(current_gear - 2)));
            if (speed > up_shift) {
                current_gear = std::min(gears, current_gear + 1);
            } else if (speed < down_shift && current_gear > 1) {
                current_gear -= 1;
            } else {
                break;
            }
        }
    } else if (speed < -0.5f || (throttle < 0.0f && speed <= 0.2f)) {
        current_gear = 0;
    }

    float torque_mult = 1.0f;
    if (current_gear == 0) {
        torque_mult = 3.8f;
    } else if (gears > 1) {
        float norm_g = static_cast<float>(current_gear - 1) / static_cast<float>(gears - 1);
        float boost = 2.8f;
        torque_mult = 1.0f + boost * (1.0f - norm_g) * (1.0f - norm_g);
    }

    float ratio = 0.5f;
    if (current_gear == 0) {
        float margin = vmax / static_cast<float>(gears) * (1.0f - 0.6667f);
        ratio = (margin - speed) / std::max(0.001f, margin + reverse_max);
    } else if (current_gear == 1) {
        float margin = vmax / static_cast<float>(gears) * (1.0f - 0.6667f);
        float up_val = gear_max(1);
        ratio = (margin + speed) / std::max(0.001f, margin + up_val);
    } else {
        float prev = gear_max(current_gear - 1);
        float up_val = (current_gear == gears) ? vmax : (prev + 0.6667f * (gear_max(current_gear) - prev));
        float earlier = gear_max(current_gear - 2);
        float down_val = earlier + 0.42f * (prev - earlier);
        ratio = (speed - down_val) / std::max(0.001f, up_val - down_val);
    }
    ratio = std::clamp(ratio, 0.0f, 1.0f);

    float inertia = std::clamp(1.0f - (ratio - engine_inertia_val) * std::max(0.0f, handling.engine_inertia), 0.1f, 1.0f);
    float blend = std::pow(0.85f, dt * 50.0f);
    engine_inertia_val = inertia * (1.0f - blend) + engine_inertia_val * blend;

    float cur_limit = (current_gear == 0) ? reverse_max : gear_max(current_gear);
    float excess = std::max(0.0f, std::abs(speed) - cur_limit);
    float taper = (std::abs(speed) > vmax) ? 0.0f : std::clamp(1.0f - excess / 3.0f, 0.0f, 1.0f);
    float driven_share = (handling.drive_type == '4') ? 1.0f : 0.5f;
    float drive_accel = handling.engine_acceleration * 0.18f * torque_mult * engine_inertia_val * taper * driven_share;

    Vec3 f = forward();
    Vec3 r = right();
    Vec3 u = up();

    std::vector<WheelPlacement> wheel_pts = model.wheels;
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

    struct ContactSample {
        float x;
        float y;
        float z;
    };
    std::vector<ContactSample> support_pts;
    std::vector<SuspensionContact> contacts;
    contacts.reserve(wheel_pts.size());
    int ground_contact_count = 0;

    float avg_wheel_z = 0.0f;
    for (const auto& w : wheel_pts) {
        avg_wheel_z += w.pos.z;
    }
    avg_wheel_z /= static_cast<float>(wheel_pts.size());

    float travel = std::max(0.20f, handling.suspension_upper_limit - handling.suspension_lower_limit);
    float preload = 5.0f / (40.0f * std::max(0.1f, handling.suspension_force) * std::max(0.01f, handling.suspension_bias));
    preload = std::clamp(preload, 0.05f, 0.40f);

    struct WheelHitInfo {
        Vec3 normal{0.0f, 0.0f, 1.0f};
        float height = 0.0f;
        bool contact = false;
    };
    std::vector<WheelHitInfo> wheel_hits(wheel_pts.size());

    for (size_t i = 0; i < wheel_pts.size(); ++i) {
        const auto& w = wheel_pts[i];
        float radius = model.radius_at(w.pos);
        Vec3 arm = r * w.pos.x + f * w.pos.y + u * w.pos.z;

        Vec3 probe_top = pos + r * w.pos.x + f * w.pos.y + Vec3{0.0f, 0.0f, 1.2f};
        auto hit = phys.ground_contact(world, probe_top, 2.5f);

        SuspensionContact sc;
        sc.arm = Vec3{w.pos.x - handling.centre_of_mass.x, w.pos.y - handling.centre_of_mass.y, w.pos.z - handling.centre_of_mass.z};
        sc.bias = (w.pos.y > 0.0f) ? handling.suspension_bias : (1.0f - handling.suspension_bias);

        if (hit && hit->height <= pos.z + 0.6f) {
            float dist_from_hub = (pos.z + arm.z) - hit->height;
            sc.compression = std::clamp((dist_from_hub - radius) / travel, 0.0f, 1.0f);
            sc.normal = Vec3{0.0f, 0.0f, 1.0f};

            wheel_hits[i] = {hit->normal, hit->height, true};

            if (i < wheel_contacts.size()) {
                wheel_contacts[i] = true;
                wheel_compressions[i] = sc.compression;
            }
            ground_contact_count++;
            support_pts.push_back({w.pos.x, w.pos.y, hit->height});
        } else {
            sc.compression = 1.0f;
            sc.normal = Vec3{0.0f, 0.0f, 1.0f};
            if (i < wheel_contacts.size()) {
                wheel_contacts[i] = false;
                wheel_compressions[i] = 1.0f;
            }
        }
        contacts.push_back(sc);
    }

    bool has_collision = !world.insts.empty() || !phys.grid.empty();
    if (has_collision) {
        grounded = (ground_contact_count >= 2);
    }

    float terrain_pitch = 0.0f;
    float terrain_roll = 0.0f;
    float support_z = pos.z - (model.wheel_radius - avg_wheel_z);

    if (support_pts.size() >= 3) {
        float n_pts = static_cast<float>(support_pts.size());
        float xm = 0.0f, ym = 0.0f, zm = 0.0f;
        for (const auto& p : support_pts) {
            xm += p.x / n_pts;
            ym += p.y / n_pts;
            zm += p.z / n_pts;
        }
        float s_xx = 0.0f, s_yy = 0.0f, s_xy = 0.0f, s_xz = 0.0f, s_yz = 0.0f;
        for (const auto& p : support_pts) {
            float dx = p.x - xm;
            float dy = p.y - ym;
            float dz = p.z - zm;
            s_xx += dx * dx;
            s_yy += dy * dy;
            s_xy += dx * dy;
            s_xz += dx * dz;
            s_yz += dy * dz;
        }
        float det = s_xx * s_yy - s_xy * s_xy;
        if (det > 1e-5f) {
            float slope_x = (s_xz * s_yy - s_yz * s_xy) / det;
            float slope_y = (s_yz * s_xx - s_xz * s_xy) / det;
            support_z = zm - slope_x * xm - slope_y * ym;
            terrain_pitch = std::atan(slope_y);
            terrain_roll = -std::atan(slope_x * std::cos(terrain_pitch));
        }
    } else if (support_pts.size() >= 1) {
        float zm = 0.0f;
        for (const auto& p : support_pts) zm += p.z;
        support_z = zm / static_cast<float>(support_pts.size());
    }

    float speed_before = speed;
    bool braking = (throttle * speed < 0.0f && std::abs(speed) >= 0.5f) || handbrake;

    if (grounded) {
        if (throttle > 0.0f) {
            if (speed < -0.5f) {
                speed = slow(speed, handling.brake_deceleration * throttle * dt);
            } else {
                speed += drive_accel * throttle * dt;
            }
        } else if (throttle < 0.0f) {
            if (speed > 0.5f) {
                speed = slow(speed, handling.brake_deceleration * (-throttle) * dt);
            } else {
                speed -= drive_accel * (-throttle) * dt;
            }
        } else {
            float neutral_friction = (0.9f * 2500.0f / std::max(500.0f, handling.mass)) * 4.0f;
            speed = slow(speed, neutral_friction * dt);
        }

        if (handbrake) {
            speed = slow(speed, 14.0f * dt);
        }

        float drag_force = (handling.drag * speed * speed) / 2000.0f;
        speed = slow(speed, drag_force * dt);

        float min_wheel_y = 1e9f, max_wheel_y = -1e9f;
        for (const auto& wp : wheel_pts) {
            min_wheel_y = std::min(min_wheel_y, wp.pos.y);
            max_wheel_y = std::max(max_wheel_y, wp.pos.y);
        }
        float wheelbase = (max_wheel_y > min_wheel_y + 0.5f) ? (max_wheel_y - min_wheel_y) : std::max(2.2f, model.half.y * 1.2f);

        float actual_accel = (speed - speed_before) / dt;
        float com_h = std::clamp(handling.centre_of_mass.z + model.half.z, 0.2f, 1.2f);
        float anti_dive_scale = braking ? (1.0f - std::clamp(handling.suspension_anti_dive, 0.0f, 1.0f)) : 1.0f;
        float pitch_transfer = (actual_accel * com_h / (9.81f * wheelbase)) * anti_dive_scale * 0.25f;
        float target_pitch = terrain_pitch + std::clamp(pitch_transfer, -0.06f, 0.06f);

        float lat_accel = speed * yaw_rate;
        float track_width = std::max(1.2f, model.half.x * 1.6f);
        float roll_transfer = (lat_accel * com_h / (9.81f * track_width)) * 0.35f;
        float target_roll = terrain_roll - std::clamp(roll_transfer, -0.08f, 0.08f);

        float stiffness = std::clamp(handling.suspension_force * 32.0f, 18.0f, 120.0f);
        float damping = 2.0f * std::sqrt(stiffness) * (0.35f + handling.suspension_damping * 3.0f);
        spring_axis(pitch, susp_state.omega.y, target_pitch, stiffness, damping, dt);
        spring_axis(roll, susp_state.omega.x, target_roll, stiffness, damping, dt);

        float neutral_ride = model.wheel_radius - avg_wheel_z - preload * travel;
        float target_z = support_z + neutral_ride;
        pos.z += (target_z - pos.z) * std::min(1.0f, 25.0f * dt);
        vertical_speed = 0.0f;

        float wanted_rate = (speed / wheelbase) * std::tan(steer);
        yaw_rate += (wanted_rate - yaw_rate) * std::min(1.0f, 25.0f * dt);

        if (handbrake && std::abs(speed) > 2.0f) {
            float drift_torque = steer * (speed > 0.0f ? 2.8f : -2.8f);
            yaw_rate += drift_torque * std::min(1.0f, 10.0f * dt);
            lateral_speed += -steer * speed * 0.40f * dt;
        }

        float turn = yaw_rate * dt;
        yaw += turn;
        float vf = speed;
        float vl = lateral_speed;
        speed = vf * std::cos(turn) + vl * std::sin(turn);
        lateral_speed = -vf * std::sin(turn) + vl * std::cos(turn);

        float grip_mult = handling.traction_multiplier * (handbrake ? 0.25f : 1.0f);
        if (std::abs(lateral_speed) > 1.2f) {
            grip_mult *= std::clamp(handling.traction_loss, 0.35f, 1.0f);
        }
        lateral_speed = slow(lateral_speed, 22.0f * grip_mult * dt);
    } else {
        vertical_speed -= 20.0f * dt;
        pos.z += vertical_speed * dt;
        pitch *= std::max(0.0f, 1.0f - 1.5f * dt);
        roll *= std::max(0.0f, 1.0f - 1.5f * dt);
        yaw_rate *= std::max(0.0f, 1.0f - 1.0f * dt);
        yaw += yaw_rate * dt;
    }

    f = forward();
    r = right();
    Vec3 left{-f.y, f.x, 0.0f};

    pos.x += (f.x * speed + left.x * lateral_speed) * dt;
    pos.y += (f.y * speed + left.y * lateral_speed) * dt;

    struct PerimeterProbe {
        Vec3 offset;
        float radius;
    };
    float hx = std::max(0.6f, model.half.x);
    float hy = std::max(1.0f, model.half.y);
    float z_mid = model.center.z + 0.15f;
    float corner_r = 0.32f;
    float side_r = 0.28f;

    std::array<PerimeterProbe, 10> probes = {{
        {{-hx * 0.88f, hy * 0.95f, z_mid}, corner_r},
        {{0.0f, hy * 0.98f, z_mid}, corner_r},
        {{hx * 0.88f, hy * 0.95f, z_mid}, corner_r},
        {{-hx * 0.88f, -hy * 0.95f, z_mid}, corner_r},
        {{0.0f, -hy * 0.98f, z_mid}, corner_r},
        {{hx * 0.88f, -hy * 0.95f, z_mid}, corner_r},
        {{-hx * 0.96f, hy * 0.35f, z_mid}, side_r},
        {{-hx * 0.96f, -hy * 0.35f, z_mid}, side_r},
        {{hx * 0.96f, hy * 0.35f, z_mid}, side_r},
        {{hx * 0.96f, -hy * 0.35f, z_mid}, side_r}
    }};

    Vec3 total_corr{0.0f, 0.0f, 0.0f};
    float yaw_torque = 0.0f;
    int hit_count = 0;
    for (const auto& probe : probes) {
        Vec3 pt = pos + r * probe.offset.x + f * probe.offset.y + u * probe.offset.z;
        Vec3 pushed = phys.push_sphere(world, pt, probe.radius);
        Vec3 corr{pushed.x - pt.x, pushed.y - pt.y, 0.0f};
        float dist_sq = corr.x * corr.x + corr.y * corr.y;
        if (dist_sq > 0.0004f) {
            total_corr.x += corr.x;
            total_corr.y += corr.y;
            float local_cx = corr.x * r.x + corr.y * r.y;
            float local_cy = corr.x * f.x + corr.y * f.y;
            yaw_torque += (probe.offset.x * local_cy - probe.offset.y * local_cx);
            hit_count++;
        }
    }

    if (hit_count > 0) {
        float inv_hits = 1.0f / static_cast<float>(hit_count);
        total_corr.x *= inv_hits;
        total_corr.y *= inv_hits;
        yaw_torque *= inv_hits;

        pos.x += total_corr.x * 0.85f;
        pos.y += total_corr.y * 0.85f;

        float inertia_ratio = handling.mass / std::max(1.0f, handling.turn_mass);
        yaw_rate += yaw_torque * inertia_ratio * 0.40f;

        float len = std::sqrt(total_corr.x * total_corr.x + total_corr.y * total_corr.y);
        if (len > 1e-4f) {
            Vec3 norm{total_corr.x / len, total_corr.y / len, 0.0f};
            Vec3 vel{f.x * speed + r.x * lateral_speed, f.y * speed + r.y * lateral_speed, 0.0f};
            float into = vel.x * norm.x + vel.y * norm.y;
            if (into < 0.0f) {
                if (into < -2.0f) {
                    health = std::max(0.0f, health - (-into - 2.0f) * 12.0f);
                }
                vel.x -= norm.x * into * 1.10f;
                vel.y -= norm.y * into * 1.10f;
                speed = vel.x * f.x + vel.y * f.y;
                lateral_speed = vel.x * r.x + vel.y * r.y;
                speed *= std::max(0.0f, 1.0f - 4.0f * dt);
            }
        }
    }

    for (size_t i = 0; i < wheel_pts.size() && i < wheel_rotations.size(); ++i) {
        float rad = model.radius_at(wheel_pts[i].pos);
        wheel_rotations[i] -= (speed / std::max(0.1f, rad)) * dt;
    }

    if (tire_fx) {
        for (size_t i = 0; i < wheel_pts.size(); ++i) {
            uint64_t track_id = (id << 3) | static_cast<uint64_t>(i);
            bool in_contact = grounded && (i < wheel_contacts.size() ? wheel_contacts[i] : wheel_hits[i].contact);
            if (in_contact) {
                float long_slip = 0.0f;
                if (braking && std::abs(speed) > 1.0f) {
                    long_slip = std::clamp(std::abs(speed) / 10.0f, 0.0f, 1.0f);
                } else if (handbrake && i >= 2) {
                    long_slip = std::clamp(std::abs(speed) / 6.0f, 0.0f, 1.0f);
                } else if (std::abs(throttle) > 0.6f && std::abs(speed) < 3.0f) {
                    bool driven = (handling.drive_type == '4') ||
                                  (handling.drive_type == 'F' && i < 2) ||
                                  (handling.drive_type == 'R' && i >= 2);
                    if (driven) {
                        long_slip = 0.85f * std::abs(throttle);
                    }
                }
                float lat_slip = std::clamp(std::abs(lateral_speed) / 4.0f, 0.0f, 1.0f);
                float total_slip = std::clamp(std::sqrt(long_slip * long_slip + lat_slip * lat_slip), 0.0f, 1.0f);

                float wheel_steer = (wheel_pts[i].pos.y > 0.0f) ? steer : 0.0f;
                Vec3 w_right = r * std::cos(wheel_steer) + f * std::sin(wheel_steer);
                float rad = model.radius_at(wheel_pts[i].pos);
                float z_contact = wheel_hits[i].contact ? wheel_hits[i].height : (pos.z + u.z * wheel_pts[i].pos.z - rad);
                Vec3 contact_pt{
                    pos.x + r.x * wheel_pts[i].pos.x + f.x * wheel_pts[i].pos.y,
                    pos.y + r.y * wheel_pts[i].pos.x + f.y * wheel_pts[i].pos.y,
                    z_contact
                };
                Vec3 norm = wheel_hits[i].contact ? wheel_hits[i].normal : Vec3{0.0f, 0.0f, 1.0f};
                float half_w = 0.12f;
                tire_fx->add_wheel_sample(track_id, contact_pt, norm, w_right, half_w, total_slip, speed, dt);
            } else {
                tire_fx->add_wheel_sample(track_id, pos, Vec3{0.0f, 0.0f, 1.0f}, r, 0.12f, 0.0f, speed, dt);
            }
        }
    }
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

    if (model.wheel_list != 0) {
        for (size_t i = 0; i < model.wheels.size(); ++i) {
            const auto& w = model.wheels[i];
            glPushMatrix();

            float susp_offset = 0.0f;
            if (i < wheel_compressions.size()) {
                susp_offset = (1.0f - wheel_compressions[i]) * 0.2f;
            }

            glTranslatef(w.pos.x, w.pos.y, w.pos.z + susp_offset);

            if (w.pos.y > 0.0f) {
                glRotatef(steer * (180.0f / 3.14159265f), 0.0f, 0.0f, 1.0f);
            }

            if (i < wheel_rotations.size()) {
                glRotatef(wheel_rotations[i] * (180.0f / 3.14159265f), 1.0f, 0.0f, 0.0f);
            }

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

    if (headlight_brightness > 0.02f) {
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

    auto dff_data = world.read_file(def.model + ".dff");
    if (!dff_data) return std::nullopt;

    auto atomics = dff_atomics(*dff_data);
    if (!atomics) return std::nullopt;

    Model body_opaque;
    Model body_glass;
    std::optional<Geometry> own_wheel;

    std::vector<std::pair<std::string, FrameMatrix>> frames;
    for (const auto& f : atomics->second) {
        frames.push_back({f.name, f.matrix});
    }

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
    cm.half = half;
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
    car.manual_lights = true;
    car.headlights_active = true;
    car.headlight_brightness = 1.0f;

    cars.push_back(std::move(car));
    return cars.size() - 1;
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
        car.render();
    }
    end_vehicle_lighting();
}

void VehicleManager::render(const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir) const {
    setup_vehicle_lighting(ambient, directional, sun_dir);
    for (const auto& car : cars) {
        car.render();
    }
    end_vehicle_lighting();
}

void VehicleManager::render_lights(const Vec3& cam_pos) const {
    for (const auto& car : cars) {
        car.render_lights(cam_pos);
    }
}

void VehicleManager::render_tire_fx(const Vec3& cam_pos, const Vec3& ambient_light) const {
    tire_fx.render(cam_pos, ambient_light);
}

}
