#pragma once
#include "sa/math.hpp"
#include "sa/ped.hpp"
#include "sa/phys.hpp"
#include "sa/paths.hpp"
#include "sa/ped_avoid.hpp"
#include <span>
#include <vector>
#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <optional>
#include <cstdint>
#include <tuple>

namespace sa {

class World;
class GlGpu;
class VehicleManager;
class Car;

constexpr uint8_t COP = 255;
constexpr size_t MAX_PEDS = 20;
constexpr size_t MAX_TRAFFIC = 18;

struct Style {
    std::string walk;
    std::string run;
    std::string panic;
    std::string idle;
    float speed = 1.25f;
};

Style style_for(std::string_view group, bool female);

float pose_lift(std::span<const Vec3> vertices);
bool cop_exit_ready(uint32_t wanted, bool player_stopped, bool occupied, float player_distance, float cruiser_speed, bool visible);
bool red_light(uint8_t group, float time);
float angle_delta(float want, float have);
Vec2 jack_pose_offset(const Animation& animation);

struct PedModel {
    std::vector<Vec3> stand;
    Vec2 bind_xy{0.0f, 0.0f};
    std::vector<Vec3> sit;
    std::vector<Vec3> ride;
    std::string name;
    Ped ped;
    std::vector<std::vector<uint32_t>> textures;
    float lift = 0.0f;
    uint8_t gang = 0;
    Style style;
    bool female = false;
    uint32_t stand_list = 0;
    uint32_t sit_list = 0;
    uint32_t ride_list = 0;
    std::array<uint32_t, 6> walk_lists = {0};
};

enum class Act {
    Walk,
    Chat,
    Flee,
    Cower,
    HandsUp,
    Fight,
    Shoot,
    Hit,
    Down,
    Getup,
    Dying,
    Jacked,
    Exit,
    ReturnCar
};

enum class Hit {
    Head,
    Torso,
    Legs,
    Punch1,
    Punch2,
    Punch3,
    Kick,
    Blast
};

struct ExitPose {
    uint64_t car = 0;
    bool right = false;
    float getout = 0.0f;
    float close = 0.0f;
};

struct Person {
    uint64_t creator_id = 0;
    PedAvoidance car_avoid;
    uint8_t hang = 0;
    size_t model = 0;
    Walker walker;
    float heading = 0.0f;
    float t = 0.0f;
    Route route;
    bool moving = true;
    float stuck = 0.0f;
    float health = 100.0f;
    float reaction = 0.0f;
    float aim_pitch = 0.0f;
    float aim_yaw = 0.0f;
    float hit_cd = 0.0f;
    uint32_t cash = 0;
    bool loot_dropped = false;
    Act act = Act::Walk;
    float act_t = 0.0f;
    float hold = 0.0f;
    std::string clip = "walk_civi";
    float clip_t = 0.0f;
    bool hostile = false;
    bool armed = false;
    bool brave = false;
    Vec3 fear{0.0f, 0.0f, 0.0f};
    float flee_safe_distance = 35.0f;
    Vec2 slide{0.0f, 0.0f};
    std::optional<Vec3> jack_origin;
    std::optional<ExitPose> exit;
    std::optional<std::pair<uint64_t, bool>> cop_seat;
    float attack_cd = 0.0f;
    uint8_t combo = 0;
    bool pooled = false;
    float pace = 1.0f;
    Vec3 pursuit_goal{0.0f, 0.0f, 0.0f};

    Person(size_t model_idx, Vec3 feet, Route r, uint32_t c, size_t s, uint8_t gang);
    bool alive() const { return health > 0.0f; }
    void go(Act a, std::string_view c);
    void play(std::string_view c);
};

struct PedImpact {
    bool player_caused = false;
    bool killed = false;
};

struct TrafficFear {
    Vec3 source{0.0f, 0.0f, 0.0f};
    float until = 0.0f;
};

class Population {
public:
    std::unordered_map<size_t, size_t> visual_swaps;
    TrafficRules traffic_rules;
    Paths paths;
    std::vector<PedModel> models;
    std::vector<Person> people;
    std::optional<Animation> walk;
    std::optional<Animation> idle;
    std::optional<Animation> chat;
    std::vector<Animation> hang_clips;
    float time = 0.0f;
    float timer = 0.0f;
    size_t seed = 17;
    std::unordered_map<std::string, Animation> anims;
    size_t max_peds = MAX_PEDS;
    size_t max_traffic = MAX_TRAFFIC;
    std::optional<std::pair<Vec3, Vec3>> view;
    uint32_t wanted = 0;
    bool arresting = false;
    float player_damage = 0.0f;
    std::vector<std::pair<Vec3, Vec3>> shots;
    std::vector<std::pair<Vec3, bool>> blood;
    std::vector<std::pair<Vec3, bool>> door_sounds;
    uint32_t player_cop_hits = 0;
    float social_timer = 4.0f;
    std::unordered_map<uint64_t, TrafficFear> traffic_fear;
    std::vector<std::pair<Vec3, bool>> traffic_shots;

    static Population load(World& world, GlGpu& gpu);

    std::vector<PedImpact> update(
        World& world,
        const Phys& phys,
        GlGpu& gpu,
        VehicleManager& cars,
        Vec3 at,
        std::optional<size_t> driving,
        float dt
    );

    std::optional<bool> damage(size_t i, float amount, Vec3 from, Hit hit, bool player);
    void gunshot(const Phys& phys, const World& world, Vec3 at, bool quiet);
    void aimed_at(Vec3 eye, Vec3 dir);
    std::optional<size_t> melee_target(Vec3 feet, float facing) const;
    int32_t cop_model(int32_t vehicle) const;
    bool cop_exit(Car& car, size_t index, const Phys& phys, const World& world);
    bool jack(const Car& car);
    bool jack_side(const Car& car, bool right);
    std::vector<std::tuple<Vec3, uint32_t, std::optional<int32_t>>> take_dead_loot();
    void alarm(Vec3 at, float radius, bool gunfire);
    void alarm_except(Vec3 at, float radius, bool gunfire, size_t skip, Vec3 from);

    std::optional<std::pair<const Animation*, float>> anim_at(std::string_view clip, float t) const;
    std::optional<size_t> pick_model(uint8_t gang) const;
    std::optional<size_t> pick_driver(const VehicleDef& car, uint8_t gang) const;
    Route route_near(Vec3 pos) const;
    bool spawn_idle(const World& world, const Phys& phys, Vec3 pos, float heading, uint8_t gang, uint8_t hang, size_t seed_val);
    void spawn_ped(const World& world, const Phys& phys, Vec3 at);
    void spawn_traffic(World& world, const Phys& phys, GlGpu& gpu, VehicleManager& cars, Vec3 at);
    void traffic_gunfire(const Phys& phys, const World& world, const VehicleManager& cars, std::optional<size_t> driving);

    void render(const Vec3& eye, float light, uint32_t gun_dl = 0) const;
    void render_drivers(const std::vector<Car>& cars, std::optional<size_t> skip, const Vec3& eye, float light) const;
};

}
