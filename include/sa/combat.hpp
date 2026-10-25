#pragma once

#include "sa/math.hpp"
#include "sa/world.hpp"
#include "sa/phys.hpp"
#include "sa/gl.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <optional>
#include <memory>
#include <functional>

namespace sa {

struct Weapon {
    std::string name;
    float range{10.0f};
    int32_t model_id{-1};
    uint32_t clip{0};
    float damage{8.0f};
    float interval{0.45f};
    uint32_t pellets{1};
    float spread{0.0f};
    Vec3 fire_offset{0.0f, 0.0f, 0.0f};
    bool auto_fire{false};
    float move_speed{1.0f};
    float reload_time{1.4f};
    uint8_t slot{0};
};

std::vector<Weapon> parse_weapons(std::string_view text);
std::unordered_map<int32_t, std::pair<std::string, std::string>> parse_weapon_models(std::string_view default_ide_text);

struct Effect {
    uint8_t kind{0}; // 0 = tracer, 1 = flash, 2 = explosion, 3 = smoke, 4 = spark
    Vec3 a{0.0f, 0.0f, 0.0f};
    Vec3 b{0.0f, 0.0f, 0.0f};
    float t{0.0f};
};

struct ShellCasing {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    Vec3 vel{0.0f, 0.0f, 0.0f};
    Vec3 rot{0.0f, 0.0f, 0.0f};
    Vec3 rot_vel{0.0f, 0.0f, 0.0f};
    float t{2.5f};
    uint8_t type{0}; // 0 = pistol/smg, 1 = shotgun, 2 = rifle
};

struct Explosion {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    float radius{9.0f};
    bool player_caused{true};

    float damage_at(const Phys& phys, const World& world, const Vec3& target) const;
};

float blast_strength(const Vec3& origin, const Vec3& target, float radius, const std::function<bool(const Vec3&, const Vec3&, float)>& blocked);
std::optional<float> ray_sphere(const Vec3& o, const Vec3& d, const Vec3& center, float radius);

class Combat {
public:
    std::vector<Weapon> weapons;
    std::vector<uint32_t> models;
    std::vector<uint32_t> icons;
    std::vector<size_t> owned;
    size_t current{0};
    std::vector<uint32_t> ammo;
    std::vector<uint32_t> magazine;

    float cooldown{0.0f};
    float reload{0.0f};
    std::vector<Effect> effects;
    std::vector<ShellCasing> shells;
    uint32_t shots{0};
    std::vector<size_t> destroyed;
    uint32_t seed{12345};
    uint32_t flash_tex{0};

    std::vector<Explosion> pending_blasts;
    std::vector<Explosion> blast_events;
    std::vector<std::pair<int32_t, bool>> destruction_events;

    static Combat load(World& world, GlGpu& gpu);

    std::optional<std::string> give(int32_t model_id, uint32_t count);
    const Weapon& weapon() const;
    void cycle(int dir);
    void reload_weapon();
    void clear_inventory();

    std::string ammo_text() const;
    std::string ammo_label() const;
    float reload_remaining() const { return reload; }

    Vec3 muzzle_from_matrix(const Mat4& m) const;
    Vec3 muzzle_position(const Vec3& hand, float yaw, float pitch) const;

    void spawn_shell(const Vec3& muzzle, const Vec3& aim, const Vec3& right, const Vec3& up, uint8_t type);

    std::optional<std::string> fire(
        const Phys& phys,
        const World& world,
        std::vector<class Car>& cars,
        const Vec3& muzzle,
        const Vec3& aim,
        bool held,
        bool pressed,
        const std::optional<Vec3>& right_dir = std::nullopt,
        const std::optional<Vec3>& up_dir = std::nullopt
    );

    void update(std::vector<class Car>& cars, float dt);
    void process_explosions(const Phys& phys, const World& world, std::vector<class Car>& cars);
    std::vector<Explosion> take_explosions();
    std::vector<std::pair<int32_t, bool>> take_destructions();

    void draw(const std::optional<Mat4>& hand, const Vec3& right, const Vec3& up) const;
    uint32_t current_icon() const;

private:
    float rand_uniform();
    void explode_car(std::vector<class Car>& cars, size_t index, bool player_caused);
};

}
