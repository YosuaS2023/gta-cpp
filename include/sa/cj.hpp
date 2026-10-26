#pragma once
#include "math.hpp"
#include "ped.hpp"
#include "ifp.hpp"
#include "gl.hpp"
#include <vector>
#include <string>
#include <unordered_map>
#include <optional>
#include <filesystem>
#include <array>

namespace sa {

class Car;

struct CjPart {
    Ped ped;
    uint32_t texture_id = 0;
    std::vector<size_t> offsets;
};

struct DriveBlend {
    std::array<std::string, 3> keys{"drive_l", "drive_r", "car_lb"};
    std::array<float, 3> weights{0.0f, 0.0f, 0.0f};
    std::array<float, 3> times{0.0f, 0.0f, 0.0f};
};

class Cj {
public:
    std::vector<CjPart> parts;
    std::unordered_map<std::string, Animation> clips;
    std::string clip = "idle";
    float t = 0.0f;
    float heading = 0.0f;
    float lift = 0.0f;
    Vec2 bind_xy{0.0f, 0.0f};

    std::string motion_key = "idle";
    float motion_t = 0.0f;

    std::optional<std::vector<std::vector<Vec3>>> blend_from;
    std::optional<Mat4> hand_blend_from;
    float blend_t = 0.18f;
    std::string gait = "idle";
    float movement_speed = 0.0f;
    std::optional<std::string> action;
    float action_t = 0.0f;
    bool jump_pending = false;
    bool jump_airborne = false;
    bool jump_launched = false;

    DriveBlend driving;
    std::optional<std::string> aim_overlay;
    float aim_time = 0.2f;
    float aim_pitch = 0.0f;
    std::unordered_map<int32_t, std::array<float, 2>> gun_loop_starts;
    float recoil_timer = 0.0f;
    float recoil_duration = 0.0f;

    static std::optional<Cj> load(const std::filesystem::path& root, GlGpu& gpu);

    void update(Vec2 vel, float dt);
    void movement_pose(bool crouched, bool airborne, float dt);
    void movement_pose_with_depth(bool crouched, bool airborne, bool swimming, bool underwater, float dt);
    bool request_jump(bool grounded);
    bool take_jump_launch(bool grounded, float dt);
    bool act(std::string_view key);
    bool jump_active() const;
    void reset_pose();
    size_t footstep_events_since(std::string_view previous_clip, float previous_time) const;

    void aim_weapon_stance(int32_t model, float f, float r, bool crouched, float dt);
    void aim_pose(float f, float r, float dt);
    void stop_aim();
    void trigger_fire_recoil(int32_t model_id, bool crouched, float custom_duration = 0.22f);
    std::optional<AimRotation> handgun_adjustment() const;
    std::optional<Mat4> hand_model_matrix() const;
    std::optional<Mat4> weapon_matrix(Vec3 feet) const;

    void sit_pose(float car_yaw, float dt);
    void snap_sit(float car_yaw);
    void car_entry_pose(std::string_view key, float heading, float time, float dt);
    void car_exit_pose(std::string_view key, float heading, float time, float dt);
    std::optional<float> car_clip_duration(std::string_view key) const;
    float lift_height() const { return lift; }
    std::optional<std::vector<std::pair<float, std::array<Vec3, 2>>>> climb_collision_track(std::string_view key) const;
    void climb_pose(std::string_view key, float heading, float time, float dt);
    void driving_pose(const Car& car, float gas, float skill, float dt);
    std::optional<Animation> driving_animation() const;

    Mat4 matrix(Vec3 feet) const;
    Mat4 seated_matrix(const Car& car) const;
    std::vector<std::vector<Vec3>> raw_posed() const;
    std::vector<std::vector<Vec3>> posed();
    void render(Vec3 feet);
    void render_seated(const Car& car);

private:
    void transition(std::string_view new_clip, float time);
};

}
