#pragma once
#include "sa/math.hpp"
#include <span>
#include <optional>
#include <array>
#include <cstdint>

namespace sa {

class Car;
class Phys;
class World;

struct PedAvoidPlan {
    uint64_t obstacle = 0;
    int8_t side = 0;
    std::array<Vec3, 3> waypoints;
    uint8_t phase = 0;
};

class PedAvoidance {
public:
    std::optional<PedAvoidPlan> plan;

    void reset() { plan = std::nullopt; }

    Vec2 steer(
        Vec3 feet,
        Vec2 wish,
        std::span<const Car> cars,
        const Phys& phys,
        const World& world
    );
};

}
