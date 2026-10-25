#pragma once
#include "math.hpp"
#include "gl.hpp"
#include "rw.hpp"
#include "txd.hpp"
#include "img.hpp"
#include "phys.hpp"
#include "world.hpp"
#include "vehdata.hpp"
#include "suspension.hpp"
#include "tire_fx.hpp"
#include <string>
#include <vector>
#include <array>
#include <unordered_map>
#include <optional>
#include <memory>

namespace sa {

struct WheelPlacement {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    bool is_left = true;
};

struct CarDoor {
    size_t index = 0;
    Vec3 hinge{0.0f, 0.0f, 0.0f};
    uint32_t body = 0;
    uint32_t glass = 0;
};

class CarModel {
public:
    uint32_t body_list = 0;
    uint32_t glass_list = 0;
    uint32_t wheel_list = 0;
    std::vector<WheelPlacement> wheels;
    std::vector<CarDoor> doors;
    std::vector<ColSphere> support_spheres;
    Vec3 half{1.0f, 2.0f, 0.7f};
    Vec3 center{0.0f, 0.0f, 0.0f};
    Vec3 seat{-0.4f, 0.0f, 0.0f};
    Vec3 headlight_l{-0.7f, 1.8f, -0.05f};
    Vec3 headlight_r{0.7f, 1.8f, -0.05f};
    Vec3 taillight_l{-0.7f, -1.8f, 0.05f};
    Vec3 taillight_r{0.7f, -1.8f, 0.05f};
    Vec3 reverse_light{0.0f, -1.8f, 0.05f};
    Vec3 exhaust{-0.5f, -2.0f, -0.3f};
    float wheel_radius = 0.35f;
    float wheel_radius_rear = 0.35f;

    float radius_at(const Vec3& w) const {
        return (w.y > 0.0f) ? wheel_radius : wheel_radius_rear;
    }
};

enum class TyreState { Normal, Spinning, Skidding, Fixed };

struct VehicleDynamics {
    float heave = 0.0f;
    float heave_velocity = 0.0f;
    float pitch_velocity = 0.0f;
    float roll_velocity = 0.0f;
    std::array<float, 4> wheel_offset = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<bool, 4> wheel_contact = {true, true, true, true};
    std::array<TyreState, 4> wheel_state = {TyreState::Normal, TyreState::Normal, TyreState::Normal, TyreState::Normal};
    std::array<float, 4> wheel_compression = {1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> wheel_load = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> wheel_rotation = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> wheel_speed = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<Vec2, 4> wheel_force = {{{0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f}}};
    bool body_contact = false;
    Vec3 support_normal{0.0f, 0.0f, 1.0f};
};

class Car {
public:
    uint64_t id = 0;
    std::string name;
    size_t def_index = 0;
    CarHandling handling;
    CarModel model;
    float health = 1000.0f;

    Vec3 pos{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;

    float speed = 0.0f;
    float lateral_speed = 0.0f;
    float vertical_speed = 0.0f;
    float yaw_rate = 0.0f;
    float steer = 0.0f;
    bool grounded = false;

    std::array<float, 4> wheel_rotations = {0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> wheel_compressions = {1.0f, 1.0f, 1.0f, 1.0f};
    std::array<bool, 4> wheel_contacts = {true, true, true, true};
    std::array<float, 4> door_angles = {0.0f, 0.0f, 0.0f, 0.0f};

    uint32_t current_gear = 1;
    float raw_steer = 0.0f;
    float engine_inertia_val = 0.5f;

    VehicleDynamics dynamics;
    TyreState tyre_state = TyreState::Normal;
    float inertia_prev = 0.5f;
    float inertia_smooth = 0.5f;
    float spin = 0.0f;

    SuspensionState susp_state;

    bool manual_lights = false;
    bool headlights_active = false;
    bool brake_lights_active = false;
    bool reverse_lights_active = false;
    float headlight_brightness = 0.0f;

    Vec3 forward() const;
    Vec3 right() const;
    Vec3 up() const;
    Mat4 matrix() const;
    std::optional<float> ray_body(const Vec3& origin, const Vec3& direction, float max_distance) const;

    void toggle_headlights();
    void update_lights(float time_hour, float rain_intensity, float throttle, bool handbrake, float dt);
    void drive(const Phys& phys, const World& world, float throttle, float steer, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void drive_step(const Phys& phys, const World& world, float throttle, float steer, bool handbrake, float dt);
    void resolve_map_body(const Phys& phys, const World& world, Vec3& p, const Vec3& road_normal, float curb);
    void animate_wheels(float throttle, float dt);
    void step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void render() const;
    void render_lights(const Vec3& cam_pos) const;
};

class VehicleManager {
public:
    std::vector<VehicleDef> defs;
    std::unordered_map<std::string, Handling> handling_table;
    CarCols carcols;
    std::vector<Car> cars;
    TireFxSystem tire_fx;

    static VehicleManager load(World& world, GlGpu& gpu);

    std::optional<size_t> spawn(
        World& world,
        GlGpu& gpu,
        std::string_view model_name,
        Vec3 pos,
        float yaw,
        int c1 = -1,
        int c2 = -1
    );

    void step(const Phys& phys, const World& world, float dt);
    void render(float ambient = 0.38f) const;
    void render(const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir) const;
    void render_lights(const Vec3& cam_pos) const;
    void render_tire_fx(const Vec3& cam_pos, const Vec3& ambient_light = Vec3{1.0f, 1.0f, 1.0f}) const;

private:
    std::unordered_map<std::string, uint32_t> m_generic_textures;
    std::unordered_map<std::string, std::unordered_map<std::string, uint32_t>> m_txd_cache;
    std::unordered_map<std::string, CarModel> m_model_cache;

    uint32_t get_or_load_texture(World& world, GlGpu& gpu, const std::string& txd_name, const std::string& tex_name);
    std::optional<CarModel> load_model(World& world, GlGpu& gpu, size_t def_idx, const std::array<Color3, 4>& paint);
};

}
