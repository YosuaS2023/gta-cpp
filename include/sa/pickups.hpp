#pragma once
#include "math.hpp"
#include "world.hpp"
#include "gl.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <span>
#include <tuple>
#include <cstdint>

namespace sa {

enum class PickupType {
    Health,
    Armour,
    Bribe,
    Weapon,
    Info,
    Money,
    Other
};

struct PickupKind {
    PickupType type = PickupType::Health;
    int32_t model_id = 0;
    uint32_t ammo = 0;
    uint32_t money = 0;
    std::string other;

    bool operator==(const PickupKind&) const = default;
};

struct Collected {
    PickupType type = PickupType::Health;
    int32_t model_id = 0;
    uint32_t ammo = 0;
    uint32_t money = 0;

    bool operator==(const Collected&) const = default;
};

struct Pickup {
    PickupKind kind;
    Vec3 pos;
    bool respawn = false;
    uint32_t model = 0;
    float taken = 0.0f;
};

std::vector<std::string> scm_models(std::span<const uint8_t> data);
std::vector<std::tuple<PickupKind, Vec3, bool>> parse_scm(std::span<const uint8_t> data);

class Pickups {
public:
    std::vector<Pickup> list;
    float time = 0.0f;
    uint32_t money_model = 0;
    uint32_t ped_gun_model = 0;

    static Pickups load(World& world, GlGpu& gpu);
    std::vector<Collected> update(Vec3 feet, float dt);
    void drop_money(Vec3 pos, uint32_t amount);
    void drop_ped_gun(Vec3 pos);
    void draw(Vec3 eye) const;
};

}
