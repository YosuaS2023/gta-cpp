#pragma once
#include "sa/math.hpp"
#include "sa/fx.hpp"
#include <vector>
#include <optional>
#include <unordered_map>
#include <cstdint>

namespace sa {

class World;
class Phys;
class GlGpu;
class VehicleManager;
class Paths;

enum class Crime {
    Shot,
    HitCar,
    HitPed,
    DestroyCar,
    HitCop,
    DestroyCop,
    StealCar,
    KillPed
};

struct PoliceEvent {
    enum Type { None, Stars, Busted } type = None;
    uint32_t stars = 0;

    bool operator==(const PoliceEvent& other) const {
        return type == other.type && stars == other.stars;
    }
};

constexpr int32_t COP_MODELS[6] = {596, 597, 598, 599, 427, 490};

bool is_cop(const VehicleManager& cars, size_t i);
int32_t cop_model(Vec3 p);
std::pair<int32_t, int32_t> cruiser_colour(int32_t model);
bool visible(const Phys& phys, const World& world, Vec3 from, Vec3 to);

class Police {
public:
    bool foot_arrest = false;
    bool cops_near = false;
    float heat = 0.0f;
    uint32_t stars = 0;
    float unseen = 0.0f;
    float bust = 0.0f;
    float spawn_cd = 0.0f;
    float time = 0.0f;
    uint32_t seed = 77;
    std::optional<Vec3> last_seen;
    float fire_time = 0.0f;
    float damage = 0.0f;
    std::vector<Vec3> roadblocks;
    float roadblock_cd = 10.0f;

    std::unordered_map<size_t, std::tuple<Vec3, std::vector<Vec3>, size_t, float, Vec3>> routes;
    std::optional<Vec3> previous_player;
    std::unordered_map<size_t, std::tuple<Vec3, std::vector<Vec3>, float, bool>> bypasses;

    Police();

    float drain_damage() {
        float d = damage;
        damage = 0.0f;
        return d;
    }

    std::optional<PoliceEvent> crime(Crime c);
    std::optional<PoliceEvent> lose_star();
    std::optional<PoliceEvent> clear();
    std::optional<PoliceEvent> set_level(uint32_t n);

    std::optional<PoliceEvent> update(
        World& world,
        GlGpu& gpu,
        const Phys& phys,
        VehicleManager& cars,
        Vec3 player,
        std::optional<size_t> driving,
        const Paths& paths,
        float dt
    );

    std::vector<Light> siren_lights(const VehicleManager& cars) const;
    std::vector<size_t> siren_vehicles(const VehicleManager& cars, std::optional<size_t> driving) const;

private:
    float rand_val();
    std::optional<PoliceEvent> refresh();
    std::optional<PoliceEvent> response(bool seen, bool close, bool arrest, bool threat, bool rural, float dt);
};

}
