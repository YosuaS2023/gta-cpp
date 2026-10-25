#pragma once
#include "math.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <array>
#include <string_view>

namespace sa {

using Color3 = std::array<uint8_t, 3>;

struct VehicleDef {
    uint32_t id = 0;
    std::string model;
    std::string txd;
    std::string vehicle_type;
    std::string handling_id;
    std::string game_name;
    std::string anims;
    std::string vehicle_class;
    uint32_t frequency = 0;
    uint32_t flags = 0;
    uint32_t compression = 0;
    std::optional<int32_t> wheel_model_id;
    std::optional<float> wheel_scale_front;
    std::optional<float> wheel_scale_rear;
    std::optional<int32_t> upgrade_class;
};

struct CarHandling {
    float mass = 1500.0f;
    float turn_mass = 4000.0f;
    float drag = 2.5f;
    Vec3 centre_of_mass{0.0f, 0.0f, -0.2f};
    uint32_t buoyancy_percentage = 85;
    float traction_multiplier = 0.8f;
    float traction_loss = 0.8f;
    float traction_bias = 0.5f;
    uint32_t gears = 5;
    float max_velocity = 160.0f;
    float engine_acceleration = 8.0f;
    float engine_inertia = 10.0f;
    char drive_type = 'R';
    char engine_type = 'P';
    float brake_deceleration = 8.0f;
    float brake_bias = 0.5f;
    bool abs = false;
    float steering_lock = 35.0f;
    float suspension_force = 1.5f;
    float suspension_damping = 0.1f;
    float suspension_high_speed_damping = 0.0f;
    float suspension_upper_limit = 0.3f;
    float suspension_lower_limit = -0.15f;
    float suspension_bias = 0.5f;
    float suspension_anti_dive = 0.0f;
    float seat_offset = 0.25f;
    float damage_multiplier = 0.25f;
    uint32_t value = 25000;
    uint64_t model_flags = 0;
    uint64_t handling_flags = 0;
    uint32_t front_lights = 0;
    uint32_t rear_lights = 1;
    uint32_t animation_group = 0;
};

struct Handling {
    std::optional<CarHandling> car;
    std::optional<std::vector<float>> bike;
    std::optional<std::vector<float>> flying;
    std::optional<std::vector<float>> boat;
    std::vector<std::string> warnings;
};

struct CarCols {
    std::vector<std::optional<Color3>> colours;
    std::unordered_map<std::string, std::vector<std::array<uint16_t, 2>>> cars;
    std::unordered_map<std::string, std::vector<std::array<uint16_t, 4>>> car4;
    std::vector<std::string> warnings;
};

std::vector<VehicleDef> parse_vehicles_ide(std::string_view text);
std::unordered_map<std::string, Handling> parse_handling(std::string_view text);
CarCols parse_carcols(std::string_view text);
Color4 paint_color(Color4 c, const std::array<Color3, 4>& paint);

}
