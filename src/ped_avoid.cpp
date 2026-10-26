#include "sa/ped_avoid.hpp"
#include "sa/car.hpp"
#include "sa/phys.hpp"
#include "sa/world.hpp"
#include <cmath>
#include <algorithm>

namespace sa {

constexpr float CLEARANCE = 1.25f;
constexpr float LOOK_AHEAD = 8.0f;
constexpr float SLOW_CAR = 0.85f;
constexpr float PED_RADIUS = 0.48f;

static inline float distance2(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

static inline Vec2 toward(Vec3 feet, Vec3 target, float speed) {
    float dx = target.x - feet.x;
    float dy = target.y - feet.y;
    float len = std::max(0.01f, std::hypot(dx, dy));
    return Vec2{dx / len * speed, dy / len * speed};
}

struct ExtentsResult {
    float along = 0.0f;
    float across = 0.0f;
    float half_along = 0.0f;
    float half_across = 0.0f;
};

static ExtentsResult extents(Vec3 feet, Vec2 dir, const Car& car) {
    Vec2 lateral{-dir.y, dir.x};
    Vec3 cf = car.forward();
    Vec2 cr{-cf.y, cf.x};
    float dx = car.pos.x - feet.x;
    float dy = car.pos.y - feet.y;
    float along = dx * dir.x + dy * dir.y;
    float across = dx * lateral.x + dy * lateral.y;
    float half_along = car.model.half.y * std::abs(cf.x * dir.x + cf.y * dir.y)
                     + car.model.half.x * std::abs(cr.x * dir.x + cr.y * dir.y);
    float half_across = car.model.half.y * std::abs(cf.x * lateral.x + cf.y * lateral.y)
                      + car.model.half.x * std::abs(cr.x * lateral.x + cr.y * lateral.y);
    return {along, across, half_along, half_across};
}

static float car_penetration(Vec3 point, Vec3 center, const Car& car) {
    Vec3 f = car.forward();
    float dx = point.x - center.x;
    float dy = point.y - center.y;
    float along = dx * f.x + dy * f.y;
    float across = -dx * f.y + dy * f.x;
    return std::max(0.0f, std::min(car.model.half.y + PED_RADIUS - std::abs(along),
                                  car.model.half.x + PED_RADIUS - std::abs(across)));
}

static bool clear_segment(
    Vec3 a, Vec3 b, float elapsed, float speed, uint64_t target_id,
    std::span<const Car> cars, const Phys& phys, const World& world
) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float length = std::hypot(dx, dy);
    int steps = std::max(1, static_cast<int>(std::ceil(length / 1.0f)));
    std::optional<float> target_start_penetration;

    for (int i = 0; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        Vec3 p{a.x + dx * t, a.y + dy * t, a.z};

        // 1. Analytical 2D car penetration check FIRST (instant, no raycasts!)
        float time = elapsed + length * t / std::max(0.2f, speed);
        for (const auto& car : cars) {
            if (std::abs(car.pos.z - p.z) > 1.8f) continue;
            Vec3 f = car.forward();
            Vec3 center{
                car.pos.x + f.x * car.speed * time,
                car.pos.y + f.y * car.speed * time,
                car.pos.z
            };
            float penetration = car_penetration(p, center, car);
            if (car.id == target_id) {
                if (i == 0 && !target_start_penetration.has_value()) {
                    target_start_penetration = penetration;
                }
                float initial = target_start_penetration.value_or(0.0f);
                if (penetration > 0.0f && (initial <= 0.0f || penetration > initial + 0.0001f)) return false;
            } else if (penetration > 0.0f) {
                return false;
            }
        }

        // 2. Only if car clearance passes, check terrain ground and sphere clearance
        auto ground = phys.ground(world, Vec3{p.x, p.y, p.z + 1.2f}, 2.0f);
        if (!ground.has_value() || std::abs(*ground - p.z) >= 0.55f) return false;

        Vec3 center{p.x, p.y, *ground + 0.9f};
        Vec3 pushed = phys.push_sphere(world, center, 0.22f);
        if (std::hypot(pushed.x - center.x, pushed.y - center.y) > 0.055f) return false;
    }
    return true;
}

static bool clear_path(
    Vec3 start, std::span<const Vec3> waypoints, uint64_t target_id, float speed,
    std::span<const Car> cars, const Phys& phys, const World& world
) {
    Vec3 previous = start;
    float elapsed = 0.0f;
    for (const auto& point : waypoints) {
        if (!clear_segment(previous, point, elapsed, speed, target_id, cars, phys, world)) return false;
        elapsed += distance2(previous, point) / std::max(0.2f, speed);
        previous = point;
    }
    return true;
}

static std::optional<PedAvoidPlan> choose_plan(
    Vec3 feet, Vec2 dir, const Car& car, float speed,
    std::span<const Car> cars, const Phys& phys, const World& world
) {
    Vec2 side_axis{-dir.y, dir.x};
    auto ext = extents(feet, dir, car);
    int8_t first = (car.id & 1) == 0 ? 1 : -1;
    int8_t sides[2] = {first, static_cast<int8_t>(-first)};

    for (int8_t side : sides) {
        float side_at = ext.across + static_cast<float>(side) * (ext.half_across + CLEARANCE);
        float pre_along = std::max(0.55f, ext.along - ext.half_along - CLEARANCE);
        float around_along = ext.along + ext.half_along + CLEARANCE;
        float merge_along = around_along + 1.5f;

        auto point = [&](float a, float s) {
            return Vec3{
                feet.x + dir.x * a + side_axis.x * s,
                feet.y + dir.y * a + side_axis.y * s,
                feet.z
            };
        };

        PedAvoidPlan plan{
            car.id,
            side,
            {point(pre_along, side_at), point(around_along, side_at), point(merge_along, 0.0f)},
            0
        };

        if (clear_path(feet, plan.waypoints, car.id, speed, cars, phys, world)) {
            return plan;
        }
    }
    return std::nullopt;
}

Vec2 PedAvoidance::steer(
    Vec3 feet,
    Vec2 wish,
    std::span<const Car> cars,
    const Phys& phys,
    const World& world
) {
    float speed = std::hypot(wish.x, wish.y);
    if (!std::isfinite(speed) || speed < 0.05f || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) {
        reset();
        return wish;
    }
    Vec2 dir{wish.x / speed, wish.y / speed};

    if (plan.has_value()) {
        auto p = *plan;
        const Car* target_car = nullptr;
        for (const auto& c : cars) {
            if (c.id == p.obstacle && std::abs(c.speed) <= SLOW_CAR && std::abs(c.pos.z - feet.z) < 1.8f) {
                target_car = &c;
                break;
            }
        }

        if (target_car != nullptr) {
            if (distance2(feet, p.waypoints[2]) < 0.12f) {
                reset();
                return wish;
            }
            while (p.phase < 2 && distance2(feet, p.waypoints[p.phase]) < 0.52f) {
                p.phase++;
            }
            std::span<const Vec3> remaining(&p.waypoints[p.phase], 3 - p.phase);
            if (clear_path(feet, remaining, target_car->id, speed, cars, phys, world)) {
                plan = p;
                return toward(feet, p.waypoints[p.phase], speed);
            }
            if (auto new_plan = choose_plan(feet, dir, *target_car, speed, cars, phys, world)) {
                plan = new_plan;
                return toward(feet, new_plan->waypoints[0], speed);
            }
            return Vec2{0.0f, 0.0f};
        }
        reset();
    }

    const Car* obstacle = nullptr;
    float best_along = 1e9f;

    for (const auto& c : cars) {
        if (std::abs(c.speed) > SLOW_CAR || std::abs(c.pos.z - feet.z) >= 1.8f) continue;
        auto ext = extents(feet, dir, c);
        if (ext.along > -ext.half_along - 0.25f &&
            ext.along < LOOK_AHEAD + ext.half_along &&
            std::abs(ext.across) < ext.half_across + 0.55f) {
            float along_proj = (c.pos.x - feet.x) * dir.x + (c.pos.y - feet.y) * dir.y;
            if (along_proj < best_along || (along_proj == best_along && (obstacle == nullptr || c.id < obstacle->id))) {
                best_along = along_proj;
                obstacle = &c;
            }
        }
    }

    if (obstacle == nullptr) return wish;

    if (auto new_plan = choose_plan(feet, dir, *obstacle, speed, cars, phys, world)) {
        plan = new_plan;
        return toward(feet, new_plan->waypoints[0], speed);
    }
    return Vec2{0.0f, 0.0f};
}

}
