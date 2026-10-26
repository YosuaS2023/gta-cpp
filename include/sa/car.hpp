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
#include "paths.hpp"
#include <string>
#include <vector>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <memory>

namespace sa {

class Cj;
class Breakables;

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
    Vec3 body_half{1.0f, 2.0f, 0.7f};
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
    std::array<float, 2> occupant_damage = {0.0f, 0.0f};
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
    bool settled = false;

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

    std::optional<Route> traffic;
    int32_t driver = -1;
    int32_t passenger = -1;
    float wait = 0.0f;
    int32_t mission_role = 0;
    bool bike = false;

    Vec3 forward() const;
    Vec3 right() const;
    Vec3 up() const;
    Mat4 matrix() const;
    std::optional<float> ray_body(const Vec3& origin, const Vec3& direction, float max_distance) const;

    std::optional<Vec3> exit_point(const Phys& phys, const World& world) const;
    static std::optional<Vec3> door_for(const Car& car, bool right, const Phys& phys, const World& world);
    Vec3 push_person(const Vec3& p) const;

    void toggle_headlights();
    void update_lights(float time_hour, float rain_intensity, float throttle, bool handbrake, float dt);
    void drive(const Phys& phys, const World& world, float throttle, float steer, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void drive_breaking(const Phys& phys, World& world, Breakables& objects, float throttle, float steer, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void drive_step(const Phys& phys, const World& world, float throttle, float steer, bool handbrake, float dt);
    void resolve_map_body(const Phys& phys, const World& world, Vec3& p, const Vec3& road_normal, float curb);
    void animate_wheels(float throttle, float dt);
    void step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void step_breaking(const Phys& phys, World& world, Breakables& objects, float throttle, float steer_input, bool handbrake, float dt, TireFxSystem* tire_fx = nullptr);
    void render() const;
    void render_lights(const Vec3& cam_pos) const;
};

struct CarEntry {
    size_t car = 0;
    float time = 0.0f;
    float approach = 0.0f;
    Vec3 start{0.0f, 0.0f, 0.0f};
    Vec3 door{0.0f, 0.0f, 0.0f};
    bool right = false;
    bool jacked = false;
    bool driver_removed = false;

    Vec3 seat{0.0f, 0.0f, 0.0f};
    bool has_seat = false;
    float getin = 0.6f;
    float close = 0.0f;
    bool door_closed_sound_played = false;

    static constexpr float ALIGN = 0.15f;
    static constexpr float OPEN = 1.1f;
    static constexpr float GET_IN = 0.6f;

    float pull_start() const { return approach + ALIGN + OPEN; }
    float pull_duration() const {
        if (!jacked) return 0.0f;
        return right ? 2.8f : 2.3f;
    }
    float getin_start() const { return pull_start() + pull_duration(); }
    float close_start() const { return getin_start() + getin; }
    float total() const { return close_start() + close; }

    float door_angle() const {
        float open_start = approach + ALIGN;
        if (time < open_start) {
            return 0.0f;
        } else if (time < open_start + OPEN) {
            return std::clamp((time - open_start) / OPEN, 0.0f, 1.0f);
        } else if (time < close_start() || close <= 0.0f) {
            return 1.0f;
        } else {
            return std::clamp(1.0f - (time - close_start()) / close, 0.0f, 1.0f);
        }
    }

    bool remove_driver() {
        if (jacked && !driver_removed && time >= pull_start()) {
            driver_removed = true;
            return true;
        }
        return false;
    }

    std::pair<std::string_view, float> clip() const {
        float t = time;
        if (t < approach) {
            return {"walk", t};
        } else if (t < approach + ALIGN) {
            return {right ? "car_align_r" : "car_align_l", t - approach};
        } else if (t < approach + ALIGN + OPEN) {
            return {right ? "car_open_r" : "car_open_l", t - approach - ALIGN};
        } else if (t < pull_start() + pull_duration()) {
            return {right ? "pullout_r" : "pullout", t - pull_start()};
        } else if (t < close_start() || close <= 0.0f) {
            return {right ? "car_getin_r" : "car_getin_l", t - getin_start()};
        } else {
            return {right ? "car_close_r" : "car_close_l", t - close_start()};
        }
    }

    Vec3 feet() const {
        if (time < approach) {
            float k = (approach > 0.0f) ? std::clamp(time / approach, 0.0f, 1.0f) : 1.0f;
            return Vec3{
                start.x + (door.x - start.x) * k,
                start.y + (door.y - start.y) * k,
                start.z + (door.z - start.z) * k
            };
        }
        if (!has_seat || time < getin_start()) {
            return door;
        }
        if (time >= close_start()) {
            return seat;
        }
        float k = (getin > 0.0f) ? std::clamp((time - getin_start()) / getin, 0.0f, 1.0f) : 1.0f;
        float s = k * k * (3.0f - 2.0f * k);
        return Vec3{
            door.x + (seat.x - door.x) * s,
            door.y + (seat.y - door.y) * s,
            door.z + (seat.z - door.z) * s
        };
    }

    static std::optional<CarEntry> create(
        size_t i,
        const Car& car,
        Vec3 start,
        const Phys& phys,
        const World& world,
        bool jacked = false,
        const Cj* cj = nullptr
    );
};

struct CarExit {
    size_t car = 0;
    float time = 0.0f;
    float getout = 0.0f;
    float close = 0.0f;
    bool right = false;
    Vec3 target{0.0f, 0.0f, 0.0f};
    bool opened = false;

    size_t door_index() const { return right ? 1 : 0; }
    float total() const { return getout + close; }

    std::pair<std::string_view, float> clip() const {
        if (time < getout) {
            return {right ? "car_getout_r" : "car_getout_l", time};
        } else {
            return {right ? "car_close_out_r" : "car_close_out_l", time - getout};
        }
    }

    float door_angle() const {
        if (time < getout) {
            return (getout > 0.0f) ? std::clamp(time / getout, 0.0f, 1.0f) : 1.0f;
        } else {
            return (close > 0.0f) ? std::clamp(1.0f - (time - getout) / close, 0.0f, 1.0f) : 0.0f;
        }
    }

    static std::optional<std::pair<CarExit, Vec3>> create(
        size_t i,
        const Car& car,
        Vec3 target,
        const Cj& cj
    );
};

bool spawn_clear(const Phys& phys, const World& world, Vec3 p, float yaw, Vec3 half);
bool ambient_vehicle(const VehicleDef& d);

class VehicleManager {
public:
    std::vector<VehicleDef> defs;
    std::unordered_map<std::string, Handling> handling_table;
    CarCols carcols;
    std::vector<Car> cars;
    TireFxSystem tire_fx;
    std::unordered_set<uint64_t> police_custom;
    std::optional<std::pair<Vec3, Vec3>> view;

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

    std::optional<size_t> spawn(
        World& world,
        GlGpu& gpu,
        uint32_t model_id,
        Vec3 pos,
        float yaw,
        int c1 = -1,
        int c2 = -1
    );

    void despawn_distant(
        Vec3 at,
        std::optional<size_t>& driving,
        std::optional<CarEntry>& entering,
        std::optional<CarExit>& exiting,
        float max_dist = 220.0f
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
