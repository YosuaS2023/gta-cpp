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

namespace sa {

struct CjPart {
    Ped ped;
    uint32_t texture_id = 0;
    std::vector<size_t> offsets;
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
    float blend_t = 0.18f;
    std::string gait = "idle";
    float movement_speed = 0.0f;
    std::optional<std::string> action;
    float action_t = 0.0f;
    bool jump_pending = false;
    bool jump_airborne = false;
    bool jump_launched = false;

    static std::optional<Cj> load(const std::filesystem::path& root, GlGpu& gpu);

    void update(Vec2 vel, float dt);
    void movement_pose(bool crouched, bool airborne, float dt);
    bool request_jump(bool grounded);
    bool take_jump_launch(bool grounded, float dt);
    bool act(std::string_view key);
    bool jump_active() const;
    void reset_pose();

    Mat4 matrix(Vec3 feet) const;
    std::vector<std::vector<Vec3>> posed();
    void render(Vec3 feet);

private:
    void transition(std::string_view new_clip, float time);
};

}
