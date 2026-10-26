#include "sa/police.hpp"
#include "sa/car.hpp"
#include "sa/phys.hpp"
#include "sa/world.hpp"
#include "sa/paths.hpp"
#include "sa/weather.hpp"
#include <cmath>
#include <algorithm>
#include <numbers>

namespace sa {

bool is_cop(const VehicleManager& cars, size_t i) {
    if (i >= cars.cars.size()) return false;
    const auto& c = cars.cars[i];
    if (c.def_index < cars.defs.size()) {
        int32_t model_id = static_cast<int32_t>(cars.defs[c.def_index].id);
        for (int32_t cop_id : COP_MODELS) {
            if (cop_id == model_id) return true;
        }
    }
    return cars.police_custom.contains(c.id);
}

int32_t cop_model(Vec3 p) {
    auto r = get_region(p);
    switch (r) {
        case Region::La: return 596;
        case Region::Sf: return 597;
        case Region::Lv: return 598;
        default: return 599;
    }
}

std::pair<int32_t, int32_t> cruiser_colour(int32_t model) {
    if (model >= 596 && model <= 599) return {0, 92};
    return {0, 1};
}

template <typename Range>
static bool separated(Vec3 p, const Range& others, float metres) {
    float m2 = metres * metres;
    for (const auto& q : others) {
        if (std::abs(p.z - q.z) <= 8.0f) {
            float dx = p.x - q.x;
            float dy = p.y - q.y;
            if (dx * dx + dy * dy < m2) return false;
        }
    }
    return true;
}

template <typename RayFunc>
static bool clear_sight(Vec3 from, Vec3 to, RayFunc&& ray) {
    if (!std::isfinite(from.x) || !std::isfinite(from.y) || !std::isfinite(from.z) ||
        !std::isfinite(to.x) || !std::isfinite(to.y) || !std::isfinite(to.z)) {
        return false;
    }
    Vec3 f{from.x, from.y, from.z + 1.2f};
    Vec3 t{to.x, to.y, to.z + 1.0f};
    Vec3 delta{t.x - f.x, t.y - f.y, t.z - f.z};
    float len = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    if (len < 0.05f) return true;
    Vec3 dir{delta.x / len, delta.y / len, delta.z / len};
    auto hit = ray(f, dir, len);
    if (!hit.has_value()) return true;
    return *hit >= len - 0.05f;
}

static bool vehicle_clear(const Phys& phys, const World& world, Vec3 p, float yaw) {
    return spawn_clear(phys, world, p, yaw, Vec3{0.95f, 2.1f, 0.8f});
}

struct TrafficBody {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    Vec3 half{0.0f, 0.0f, 0.0f};
};

static bool traffic_overlap(const TrafficBody& a, const TrafficBody& b) {
    if (std::abs(a.pos.z - b.pos.z) > 2.0f) return false;
    Vec2 fa{std::cos(a.yaw), std::sin(a.yaw)};
    Vec2 sa{-fa.y, fa.x};
    Vec2 fb{std::cos(b.yaw), std::sin(b.yaw)};
    Vec2 sb{-fb.y, fb.x};
    auto dot = [](Vec2 u, Vec2 v) { return u.x * v.x + u.y * v.y; };
    Vec2 delta{b.pos.x - a.pos.x, b.pos.y - a.pos.y};

    for (Vec2 axis : {fa, sa, fb, sb}) {
        float proj = std::abs(dot(delta, axis));
        float limit = std::abs(dot(fa, axis)) * a.half.y + std::abs(dot(sa, axis)) * a.half.x +
                      std::abs(dot(fb, axis)) * b.half.y + std::abs(dot(sb, axis)) * b.half.x + 0.35f;
        if (proj >= limit) return false;
    }
    return true;
}

static std::optional<size_t> traffic_ahead(
    size_t i,
    const Car& c,
    std::span<const TrafficBody> bodies,
    std::optional<size_t> player
) {
    Vec3 f = c.forward();
    std::optional<size_t> best_idx;
    float best_ahead = 1e9f;

    for (size_t j = 0; j < bodies.size(); ++j) {
        if (i == j || (player.has_value() && *player == j) || std::abs(bodies[j].pos.z - c.pos.z) > 2.0f) {
            continue;
        }
        const auto& b = bodies[j];
        float dx = b.pos.x - c.pos.x;
        float dy = b.pos.y - c.pos.y;
        float ahead = dx * f.x + dy * f.y;
        float angle = b.yaw - c.yaw;
        float width = std::abs(std::sin(angle)) * b.half.y + std::abs(std::cos(angle)) * b.half.x;
        if (ahead > 0.0f && ahead < 14.0f + std::max(0.0f, c.speed) * 0.7f &&
            std::abs(dx * f.y - dy * f.x) < c.model.half.x + width + 0.4f) {
            if (ahead < best_ahead) {
                best_ahead = ahead;
                best_idx = j;
            }
        }
    }
    return best_idx;
}

static std::optional<std::vector<Vec3>> traffic_bypass(
    size_t i,
    const Car& c,
    size_t j,
    std::span<const TrafficBody> bodies,
    const Phys& phys,
    const World& world
) {
    const auto& other = bodies[j];
    Vec3 f = c.forward();
    Vec2 side{-f.y, f.x};
    float angle = other.yaw - c.yaw;
    float width = std::abs(std::sin(angle)) * other.half.y + std::abs(std::cos(angle)) * other.half.x;
    float length = std::abs(std::cos(angle)) * other.half.y + std::abs(std::sin(angle)) * other.half.x;
    float dx = other.pos.x - c.pos.x;
    float dy = other.pos.y - c.pos.y;
    float ahead = dx * f.x + dy * f.y;
    float across = dx * side.x + dy * side.y;
    float pass_end = ahead + length + c.model.half.y + 3.0f;

    for (size_t iter = 0; iter < bodies.size(); ++iter) {
        for (size_t n = 0; n < bodies.size(); ++n) {
            const auto& b = bodies[n];
            float b_dx = b.pos.x - c.pos.x;
            float b_dy = b.pos.y - c.pos.y;
            float along = b_dx * f.x + b_dy * f.y;
            float lateral = b_dx * side.x + b_dy * side.y;
            if (n != i && std::abs(b.pos.z - c.pos.z) < 2.0f && along > ahead && along < pass_end + 5.0f &&
                along < 40.0f && std::abs(lateral - across) < width + b.half.x) {
                pass_end = std::max(pass_end, along + b.half.y + c.model.half.y + 3.0f);
            }
        }
    }

    std::array<float, 2> choices = {
        across + width + c.model.half.x + 1.25f,
        across - width - c.model.half.x - 1.25f
    };
    if (std::abs(choices[1]) < std::abs(choices[0])) {
        std::swap(choices[0], choices[1]);
    }

    for (float offset : choices) {
        float shift = std::clamp(ahead - length - c.model.half.y - 3.0f, 2.0f, 7.0f);
        std::vector<Vec3> points = {
            Vec3{c.pos.x + f.x * shift + side.x * offset, c.pos.y + f.y * shift + side.y * offset, c.pos.z},
            Vec3{c.pos.x + f.x * pass_end + side.x * offset, c.pos.y + f.y * pass_end + side.y * offset, c.pos.z}
        };
        Vec3 start = c.pos;
        bool clear = true;
        for (const auto& end : points) {
            float yaw = std::atan2(end.y - start.y, end.x - start.x);
            float dist = std::hypot(end.x - start.x, end.y - start.y);
            int steps = std::max(1, static_cast<int>(std::ceil(dist / 0.75f)));
            for (int step = 1; step <= steps; ++step) {
                float t = static_cast<float>(step) / static_cast<float>(steps);
                Vec3 p{start.x + (end.x - start.x) * t, start.y + (end.y - start.y) * t, start.z + (end.z - start.z) * t};
                TrafficBody body{p, yaw, c.model.half};
                if (!spawn_clear(phys, world, p, yaw, c.model.half)) {
                    clear = false;
                    break;
                }
                for (size_t n = 0; n < bodies.size(); ++n) {
                    if (n != i && traffic_overlap(body, bodies[n])) {
                        clear = false;
                        break;
                    }
                }
                if (!clear) break;
            }
            if (!clear) break;
            start = end;
        }
        if (clear) return points;
    }
    return std::nullopt;
}

static std::optional<std::vector<Vec3>> static_bypass(
    const Car& c,
    Vec3 goal,
    const Phys& phys,
    const World& world
) {
    float dist = std::hypot(c.pos.x - goal.x, c.pos.y - goal.y);
    if (dist < 3.0f || std::abs(goal.z - c.pos.z) > 2.0f) return std::nullopt;
    Vec2 f{(goal.x - c.pos.x) / dist, (goal.y - c.pos.y) / dist};
    Vec2 side{-f.y, f.x};
    float lim_dist = std::min(dist, 30.0f);
    Vec3 target_goal{c.pos.x + f.x * lim_dist, c.pos.y + f.y * lim_dist, c.pos.z};

    float yaw = std::atan2(f.y, f.x);
    bool obstructed = false;
    for (float across : {-c.model.half.x, 0.0f, c.model.half.x}) {
        Vec3 origin{c.pos.x + side.x * across, c.pos.y + side.y * across, c.pos.z + 0.85f};
        if (phys.raycast(world, origin, Vec3{std::cos(yaw), std::sin(yaw), 0.0f}, lim_dist).has_value()) {
            obstructed = true;
            break;
        }
    }
    if (!obstructed) return std::nullopt;

    float radius = std::hypot(c.model.half.x, c.model.half.y) + 0.8f;
    Vec3 half{radius, radius, c.model.half.z};
    auto clear_seg = [&](Vec3 a, Vec3 b) {
        float d = std::hypot(b.x - a.x, b.y - a.y);
        int steps = std::max(1, static_cast<int>(std::ceil(d / 0.5f)));
        for (int n = 0; n <= steps; ++n) {
            float t = static_cast<float>(n) / static_cast<float>(steps);
            Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            if (!spawn_clear(phys, world, p, 0.0f, half)) return false;
        }
        return true;
    };
    if (clear_seg(c.pos, target_goal)) return std::nullopt;

    float lock = std::clamp(c.handling.steering_lock, 1.0f, 60.0f) * (std::numbers::pi_v<float> / 180.0f);
    float turn_radius = std::max(1.0f, c.model.half.y * 1.4f) / std::tan(lock);

    for (float offset : {turn_radius + radius, turn_radius + radius + 3.0f, turn_radius + radius + 6.0f}) {
        for (float sign : {1.0f, -1.0f}) {
            for (float advance : {4.0f, 0.0f, -4.0f}) {
                auto point = [&](float along) {
                    return Vec3{
                        c.pos.x + f.x * along + side.x * offset * sign,
                        c.pos.y + f.y * along + side.y * offset * sign,
                        c.pos.z
                    };
                };
                std::vector<Vec3> points = {point(advance), point(lim_dist), target_goal};
                Vec3 start = c.pos;
                bool ok = true;
                for (const auto& end : points) {
                    if (!clear_seg(start, end)) { ok = false; break; }
                    start = end;
                }
                if (ok) {
                    float delta = std::atan2(points[0].y - c.pos.y, points[0].x - c.pos.x) - c.yaw;
                    while (delta > std::numbers::pi_v<float>) delta -= 2.0f * std::numbers::pi_v<float>;
                    while (delta < -std::numbers::pi_v<float>) delta += 2.0f * std::numbers::pi_v<float>;
                    float arc_radius = turn_radius * 1.25f;
                    int steps = std::max(1, static_cast<int>(std::ceil(std::abs(delta) * arc_radius / 0.25f)));
                    Vec3 p = c.pos;
                    float curr_yaw = c.yaw;
                    bool arc_clear = true;
                    for (int s = 0; s < steps; ++s) {
                        curr_yaw += delta / static_cast<float>(steps);
                        float step_len = std::abs(delta) * arc_radius / static_cast<float>(steps);
                        p.x += std::cos(curr_yaw) * step_len;
                        p.y += std::sin(curr_yaw) * step_len;
                        if (!spawn_clear(phys, world, p, curr_yaw, c.model.half)) {
                            arc_clear = false;
                            break;
                        }
                    }
                    if (arc_clear) return points;
                }
            }
        }
    }
    return std::nullopt;
}

static float pursuit_throttle(float speed, float limit) {
    if (speed > limit + 0.4f) {
        return (speed > 0.5f) ? -0.8f : 0.0f;
    } else if (speed < limit - 0.3f) {
        return 1.0f;
    }
    return 0.0f;
}

static float pursuit_steer(float diff, float wheelbase, float look, float lock) {
    if (std::abs(diff) > std::numbers::pi_v<float> * 0.5f) {
        return (diff > 0.0f) ? 1.0f : -1.0f;
    }
    float lock_rad = std::clamp(lock, 1.0f, 60.0f) * (std::numbers::pi_v<float> / 180.0f);
    float angle = std::clamp(std::atan(2.0f * wheelbase * std::sin(diff) / std::max(3.0f, look)) / lock_rad, -1.0f, 1.0f);
    return std::sqrt(std::abs(angle)) * ((angle >= 0.0f) ? 1.0f : -1.0f);
}

static bool turnaround_clear(
    const Phys& phys,
    const World& world,
    const Car& c,
    std::span<const TrafficBody> bodies,
    size_t i,
    std::optional<size_t> driving,
    float steer
) {
    float wheelbase = std::max(1.0f, c.model.half.y * 1.4f);
    float lock = std::clamp(c.handling.steering_lock, 1.0f, 60.0f) * (std::numbers::pi_v<float> / 180.0f);
    float curvature = steer * std::tan(lock) / wheelbase;
    if (std::abs(curvature) < 0.05f) return false;
    Vec3 p = c.pos;
    float yaw = c.yaw;
    float length = std::min(20.0f, std::numbers::pi_v<float> / std::abs(curvature));
    int steps = static_cast<int>(std::ceil(length / 0.5f));
    for (int s = 0; s < steps; ++s) {
        yaw += curvature * 0.5f;
        p.x += std::cos(yaw) * 0.5f;
        p.y += std::sin(yaw) * 0.5f;
        TrafficBody body{p, yaw, c.model.half};
        if (!spawn_clear(phys, world, p, yaw, c.model.half)) return false;
        for (size_t j = 0; j < bodies.size(); ++j) {
            if (j != i && (!driving.has_value() || *driving != j) && traffic_overlap(body, bodies[j])) {
                return false;
            }
        }
    }
    return true;
}

bool visible(const Phys& phys, const World& world, Vec3 from, Vec3 to) {
    if (std::abs(from.z - to.z) >= 8.0f) return false;
    return clear_sight(from, to, [&](Vec3 o, Vec3 d, float l) {
        return phys.raycast(world, o, d, l);
    });
}

enum class Obstruction { Clear, Left, Right, Blocked };

static float obstruction_heading(float diff, Obstruction avoid) {
    float clearance = std::atan2(2.0f, 4.0f);
    float adjusted = diff;
    if (avoid == Obstruction::Left) adjusted += clearance;
    else if (avoid == Obstruction::Right) adjusted -= clearance;
    while (adjusted > std::numbers::pi_v<float>) adjusted -= 2.0f * std::numbers::pi_v<float>;
    while (adjusted < -std::numbers::pi_v<float>) adjusted += 2.0f * std::numbers::pi_v<float>;
    return adjusted;
}

static Obstruction obstruction_steer(const Phys& phys, const World& world, Vec3 p, float yaw) {
    Vec2 f{std::cos(yaw), std::sin(yaw)};
    Vec2 side{-f.y, f.x};
    auto probe = [&](float offset) {
        Vec3 q{p.x + f.x * 4.0f + side.x * offset, p.y + f.y * 4.0f + side.y * offset, p.z + 0.8f};
        Vec3 origin{p.x, p.y, p.z + 0.8f};
        Vec3 delta{q.x - origin.x, q.y - origin.y, 0.0f};
        float dist = std::hypot(delta.x, delta.y);
        if (phys.raycast(world, origin, Vec3{delta.x / dist, delta.y / dist, 0.0f}, dist).has_value()) {
            return false;
        }
        Vec3 v = phys.push_sphere(world, q, 0.55f);
        return (v.x - q.x) * (v.x - q.x) + (v.y - q.y) * (v.y - q.y) < 0.04f;
    };
    if (probe(0.0f)) return Obstruction::Clear;
    if (probe(2.0f)) return Obstruction::Left;
    if (probe(-2.0f)) return Obstruction::Right;
    return Obstruction::Blocked;
}

Police::Police() = default;

float Police::rand_val() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed % 10000) / 10000.0f;
}

std::optional<PoliceEvent> Police::refresh() {
    uint32_t s = std::min(6u, static_cast<uint32_t>(std::floor(heat)));
    if (s != stars) {
        stars = s;
        return PoliceEvent{PoliceEvent::Stars, s};
    }
    return std::nullopt;
}

std::optional<PoliceEvent> Police::crime(Crime c) {
    float base = 0.0f;
    switch (c) {
        case Crime::Shot: base = 0.15f; break;
        case Crime::HitCar: base = 0.05f; break;
        case Crime::HitPed: base = 0.15f; break;
        case Crime::StealCar: base = 0.35f; break;
        case Crime::DestroyCar: base = 0.7f; break;
        case Crime::HitCop: base = 1.0f; break;
        case Crime::DestroyCop: base = 2.0f; break;
        case Crime::KillPed: base = 1.0f; break;
    }
    bool seen = cops_near || (c == Crime::HitCop || c == Crime::DestroyCop);
    if (!seen && c == Crime::Shot) return std::nullopt;
    heat = std::min(6.99f, heat + (seen ? base : base * 0.25f));
    unseen = 0.0f;
    return refresh();
}

std::optional<PoliceEvent> Police::lose_star() {
    heat = std::max(0.0f, static_cast<float>(stars) - 1.0f);
    return refresh();
}

std::optional<PoliceEvent> Police::clear() {
    heat = 0.0f;
    bust = 0.0f;
    unseen = 0.0f;
    last_seen = std::nullopt;
    fire_time = 0.0f;
    damage = 0.0f;
    routes.clear();
    bypasses.clear();
    return refresh();
}

std::optional<PoliceEvent> Police::set_level(uint32_t n) {
    heat = static_cast<float>(std::min(6u, n));
    unseen = 0.0f;
    return refresh();
}

std::optional<PoliceEvent> Police::response(bool seen, bool close, bool arrest, bool threat, bool rural, float dt) {
    if (dt <= 0.0f || !std::isfinite(dt)) return std::nullopt;
    bust = arrest ? (bust + dt) : 0.0f;
    if (bust >= 1.5f) {
        clear();
        return PoliceEvent{PoliceEvent::Busted, 0};
    }
    fire_time = threat ? (fire_time + dt) : 0.0f;
    if (fire_time >= 0.9f) {
        fire_time -= 0.9f;
        damage += 4.0f + static_cast<float>(stars);
    }
    unseen = seen ? 0.0f : (unseen + dt);
    if (!close && unseen > 12.0f) {
        heat = std::max(0.0f, heat - dt * (rural ? (2.0f / 60.0f) : (1.0f / 60.0f)));
        return refresh();
    }
    return std::nullopt;
}

std::optional<PoliceEvent> Police::update(
    World& world,
    GlGpu& gpu,
    const Phys& phys,
    VehicleManager& cars,
    Vec3 player,
    std::optional<size_t> driving,
    const Paths& paths,
    float dt
) {
    if (!std::isfinite(dt) || dt <= 0.0f || !std::isfinite(player.x) || !std::isfinite(player.y) || !std::isfinite(player.z)) {
        return std::nullopt;
    }
    dt = std::min(0.25f, dt);
    float player_speed = previous_player.has_value() ? (std::hypot(previous_player->x - player.x, previous_player->y - player.y) / dt) : 0.0f;
    previous_player = player;
    time += dt;
    spawn_cd -= dt;

    std::vector<size_t> cops;
    for (size_t i = 0; i < cars.cars.size(); ++i) {
        if (is_cop(cars, i) && (!driving.has_value() || *driving != i) && cars.cars[i].health > 0.0f) {
            cops.push_back(i);
        }
    }

    std::optional<PoliceEvent> event = std::nullopt;
    if (stars > 0) {
        size_t chasers = 0;
        for (size_t i : cops) {
            const auto& c = cars.cars[i];
            if (c.driver != -2) {
                bool in_roadblock = false;
                for (const auto& r : roadblocks) {
                    if ((r.x - c.pos.x) * (r.x - c.pos.x) + (r.y - c.pos.y) * (r.y - c.pos.y) < 9.0f) {
                        in_roadblock = true;
                        break;
                    }
                }
                if (!in_roadblock) chasers++;
            }
        }

        if (chasers < std::min(5ull, static_cast<size_t>(stars + 1)) && spawn_cd <= 0.0f) {
            spawn_cd = 4.0f - static_cast<float>(stars) * 0.4f;
            auto raw_spawns = paths.police_spawns(player, 70.0f, 160.0f);
            std::vector<std::pair<Vec3, float>> ring;
            for (auto [p, yaw] : raw_spawns) {
                auto gz = phys.ground(world, Vec3{p.x, p.y, p.z + 2.0f}, 4.0f);
                if (gz.has_value()) {
                    p.z = *gz;
                    ring.emplace_back(p, yaw);
                }
            }

            std::vector<std::pair<Vec3, float>> valid_ring;
            for (const auto& [p, yaw] : ring) {
                std::vector<Vec3> car_positions;
                car_positions.reserve(cars.cars.size());
                for (const auto& c : cars.cars) car_positions.push_back(c.pos);
                if (separated(p, car_positions, 24.0f) && separated(p, roadblocks, 50.0f) &&
                    vehicle_clear(phys, world, p, yaw)) {
                    bool out_of_view = true;
                    if (cars.view.has_value()) {
                        const auto& [eye, f] = *cars.view;
                        if ((p.x - eye.x) * f.x + (p.y - eye.y) * f.y >= 0.0f && visible(phys, world, eye, p)) {
                            out_of_view = false;
                        }
                    }
                    if (out_of_view) valid_ring.emplace_back(p, yaw);
                }
            }

            if (!valid_ring.empty()) {
                size_t idx = static_cast<size_t>(rand_val() * static_cast<float>(valid_ring.size())) % valid_ring.size();
                auto [p, yaw] = valid_ring[idx];
                auto ground = phys.ground(world, Vec3{p.x, p.y, p.z + 2.0f}, 4.0f);
                if (ground.has_value()) p.z = *ground;
                float r = rand_val();
                int32_t model = (stars >= 5 && r < 0.4f) ? 490 : ((stars >= 4 && r < 0.7f) ? 427 : cop_model(player));
                auto [c1, c2] = cruiser_colour(model);
                if (ground.has_value()) {
                    if (auto spawned_idx = cars.spawn(world, gpu, static_cast<uint32_t>(model), p, yaw, c1, c2)) {
                        const auto& c = cars.cars[*spawned_idx];
                        if (!spawn_clear(phys, world, c.pos, c.yaw, c.model.half)) {
                            cars.cars.pop_back();
                        }
                    }
                }
            }
        }

        roadblock_cd -= dt;
        std::vector<Vec3> keep_roadblocks;
        for (const auto& r : roadblocks) {
            if ((r.x - player.x) * (r.x - player.x) + (r.y - player.y) * (r.y - player.y) < 250.0f * 250.0f) {
                keep_roadblocks.push_back(r);
            }
        }
        roadblocks = std::move(keep_roadblocks);

        if (driving.has_value() && stars >= 3 && roadblock_cd <= 0.0f) {
            auto roads = paths.road_ring(player, 70.0f, 140.0f);
            roadblock_cd = 25.0f;
            Vec3 f = cars.cars[*driving].forward();
            std::optional<Vec3> ahead;
            float min_da = 1e9f;

            for (const auto& p : roads) {
                float dx = p.x - player.x;
                float dy = p.y - player.y;
                float l = std::hypot(dx, dy);
                if (l < 1.0f) l = 1.0f;
                if ((dx * f.x + dy * f.y) / l > 0.92f && l > 70.0f && std::abs(p.z - player.z) < 10.0f) {
                    std::vector<Vec3> car_positions;
                    for (const auto& c : cars.cars) car_positions.push_back(c.pos);
                    if (separated(p, roadblocks, 55.0f) && separated(p, car_positions, 18.0f)) {
                        float da = dx * dx + dy * dy;
                        if (da < min_da) {
                            min_da = da;
                            ahead = p;
                        }
                    }
                }
            }

            if (ahead.has_value()) {
                Vec2 side{-f.y, f.x};
                for (float s : {-2.8f, 2.8f}) {
                    Vec3 q{ahead->x + side.x * s, ahead->y + side.y * s, ahead->z};
                    auto z = phys.ground(world, Vec3{q.x, q.y, q.z + 2.0f}, 4.0f);
                    if (!z.has_value()) continue;
                    q.z = *z;
                    int32_t model = cop_model(player);
                    auto [c1, c2] = cruiser_colour(model);
                    float yaw = cars.cars[*driving].yaw + (std::numbers::pi_v<float> * 0.5f) * ((s >= 0.0f) ? 1.0f : -1.0f);
                    if (vehicle_clear(phys, world, q, yaw)) {
                        if (cars.spawn(world, gpu, static_cast<uint32_t>(model), q, yaw, c1, c2)) {
                            roadblocks.push_back(q);
                        }
                    }
                }
            }
        }

        bool seen = cops_near;
        bool close = foot_arrest;
        bool arrest = false;
        bool threat = false;
        if (!last_seen.has_value()) last_seen = player;

        for (size_t i : cops) {
            const auto& p = cars.cars[i].pos;
            float d = std::sqrt((p.x - player.x) * (p.x - player.x) + (p.y - player.y) * (p.y - player.y) + (p.z - player.z) * (p.z - player.z));
            if (d < 18.0f) close = true;
            if (d < 100.0f && clear_sight(p, player, [&](Vec3 o, Vec3 dir, float l) { return phys.raycast(world, o, dir, l); })) {
                seen = true;
            }
        }
        if (seen) last_seen = player;
        Vec3 target = last_seen.value_or(player);

        struct TargetVeh { Vec3 pos; Vec2 vel; float speed; };
        std::optional<TargetVeh> player_vehicle;
        if (driving.has_value() && *driving < cars.cars.size() && cars.cars[*driving].health > 0.0f) {
            const auto& pc = cars.cars[*driving];
            Vec3 pf = pc.forward();
            player_vehicle = TargetVeh{
                pc.pos,
                Vec2{pf.x * pc.speed - pf.y * pc.lateral_speed, pf.y * pc.speed + pf.x * pc.lateral_speed},
                std::max(0.0f, pc.speed)
            };
        }

        std::vector<TrafficBody> snapshots;
        snapshots.reserve(cars.cars.size());
        for (const auto& c : cars.cars) snapshots.push_back(TrafficBody{c.pos, c.yaw, c.model.half});

        for (auto it = bypasses.begin(); it != bypasses.end(); ) {
            size_t idx = it->first;
            Vec3 last_pos = std::get<0>(it->second);
            if (std::find(cops.begin(), cops.end(), idx) != cops.end() && idx < cars.cars.size() &&
                std::hypot(last_pos.x - cars.cars[idx].pos.x, last_pos.y - cars.cars[idx].pos.y) < 3.0f) {
                ++it;
            } else {
                it = bypasses.erase(it);
            }
        }

        for (size_t i : cops) {
            auto& c = cars.cars[i];
            c.traffic = std::nullopt;

            bool in_roadblock = false;
            for (const auto& r : roadblocks) {
                if ((r.x - c.pos.x) * (r.x - c.pos.x) + (r.y - c.pos.y) * (r.y - c.pos.y) < 9.0f) {
                    in_roadblock = true;
                    break;
                }
            }
            if (c.driver == -2 || c.dynamics.occupant_damage[0] >= 100.0f || in_roadblock) {
                c.drive(phys, world, 0.0f, 0.0f, true, dt);
                continue;
            }

            float dist = std::hypot(player.x - c.pos.x, player.y - c.pos.y);
            bool is_vis = dist < 100.0f && clear_sight(c.pos, player, [&](Vec3 o, Vec3 dir, float l) { return phys.raycast(world, o, dir, l); });
            float chase_dist = std::hypot(target.x - c.pos.x, target.y - c.pos.y);

            Vec3 midpoint{(target.x + c.pos.x) * 0.5f, (target.y + c.pos.y) * 0.5f, c.pos.z};
            Vec3 waypoint = target;
            if (chase_dist > 18.0f || !is_vis || !spawn_clear(phys, world, midpoint, c.yaw, c.model.half)) {
                bool replan = true;
                auto rit = routes.find(i);
                if (rit != routes.end()) {
                    Vec3 goal = std::get<0>(rit->second);
                    float until = std::get<3>(rit->second);
                    if (time < until && std::hypot(goal.x - target.x, goal.y - target.y) <= 15.0f) {
                        replan = false;
                    }
                }
                if (replan) {
                    auto pts = paths.pursuit_route(c.pos, target).value_or(std::vector<Vec3>{});
                    routes[i] = std::make_tuple(target, pts, 0ull, time + 6.0f, c.pos);
                }

                auto& rinfo = routes[i];
                auto& pts = std::get<1>(rinfo);
                size_t& cursor = std::get<2>(rinfo);
                Vec3 origin = std::get<4>(rinfo);

                while (cursor + 1 < pts.size()) {
                    Vec3 pt = pts[cursor];
                    Vec3 prev = (cursor == 0) ? origin : pts[cursor - 1];
                    bool passed = (c.pos.x - pt.x) * (pt.x - prev.x) + (c.pos.y - pt.y) * (pt.y - prev.y) > 0.0f;
                    if (std::hypot(c.pos.x - pt.x, c.pos.y - pt.y) < 4.0f || passed) {
                        cursor++;
                    } else {
                        break;
                    }
                }
                if (cursor < pts.size()) waypoint = pts[cursor];
            }

            bool ramming = is_vis && chase_dist < 100.0f && player_vehicle.has_value() &&
                           std::abs(player_vehicle->pos.z - c.pos.z) < 2.0f;
            if (ramming) {
                float lead = std::clamp(chase_dist / (std::max(5.0f, c.speed) + 8.0f), 0.0f, 0.65f);
                waypoint = Vec3{
                    player_vehicle->pos.x + player_vehicle->vel.x * lead,
                    player_vehicle->pos.y + player_vehicle->vel.y * lead,
                    player_vehicle->pos.z
                };
            }

            Vec3 f = c.forward();
            auto blocked_by = traffic_ahead(i, c, snapshots, driving);

            auto bit = bypasses.find(i);
            if (bit != bypasses.end()) {
                std::get<0>(bit->second) = c.pos;
                auto& bpts = std::get<1>(bit->second);
                if (!bpts.empty() && std::hypot(bpts[0].x - c.pos.x, bpts[0].y - c.pos.y) < 2.0f) {
                    bpts.erase(bpts.begin());
                }
                if (bpts.empty() && time >= std::get<2>(bit->second)) {
                    bypasses.erase(bit);
                }
            }

            if (!bypasses.contains(i)) {
                if (blocked_by.has_value()) {
                    auto pts = traffic_bypass(i, c, *blocked_by, snapshots, phys, world).value_or(std::vector<Vec3>{});
                    bypasses[i] = std::make_tuple(c.pos, pts, time + 0.5f, false);
                } else {
                    auto pts = static_bypass(c, waypoint, phys, world).value_or(std::vector<Vec3>{});
                    bypasses[i] = std::make_tuple(c.pos, pts, time + 0.5f, true);
                }
            }

            auto bit2 = bypasses.find(i);
            if (bit2 != bypasses.end()) {
                const auto& bpts = std::get<1>(bit2->second);
                if (!bpts.empty()) waypoint = bpts.front();
            }

            float diff = std::atan2(waypoint.y - c.pos.y, waypoint.x - c.pos.x) - c.yaw;
            while (diff > std::numbers::pi_v<float>) diff -= 2.0f * std::numbers::pi_v<float>;
            while (diff < -std::numbers::pi_v<float>) diff += 2.0f * std::numbers::pi_v<float>;

            bool static_route = (bit2 != bypasses.end() && std::get<3>(bit2->second) && !std::get<1>(bit2->second).empty());
            Obstruction avoid = static_route ? Obstruction::Clear : obstruction_steer(phys, world, c.pos, c.yaw);
            float look = std::clamp(std::hypot(waypoint.x - c.pos.x, waypoint.y - c.pos.y), 3.0f, 10.0f);
            float wheelbase = std::max(1.0f, c.model.half.y * 1.4f);
            float steer = pursuit_steer(obstruction_heading(diff, avoid), wheelbase, look, c.handling.steering_lock);

            TrafficBody imminent{
                Vec3{c.pos.x + f.x * (1.0f + std::max(0.0f, c.speed) * 0.3f),
                     c.pos.y + f.y * (1.0f + std::max(0.0f, c.speed) * 0.3f),
                     c.pos.z},
                c.yaw,
                c.model.half
            };
            bool has_bypass = (bit2 != bypasses.end() && !std::get<1>(bit2->second).empty());
            bool ordinary_blocked = (blocked_by.has_value() && !has_bypass);
            if (!ordinary_blocked) {
                for (size_t j = 0; j < snapshots.size(); ++j) {
                    if (j != i && (!driving.has_value() || *driving != j) && traffic_overlap(imminent, snapshots[j])) {
                        ordinary_blocked = true;
                        break;
                    }
                }
            }

            float steer_sign = (steer >= 0.0f) ? 1.0f : -1.0f;
            bool turning_around = (chase_dist > 10.0f || has_bypass) && std::abs(diff) > 2.2f &&
                                  turnaround_clear(phys, world, c, snapshots, i, driving, steer_sign);

            bool unreached_static = !has_bypass && !clear_sight(c.pos, waypoint, [&](Vec3 o, Vec3 d, float l) { return phys.raycast(world, o, d, l); });
            bool blocked = (ordinary_blocked || avoid == Obstruction::Blocked || unreached_static) && !turning_around;

            if (!turning_around && (c.wait > 2.0f || std::abs(c.speed) < 0.5f) && (chase_dist > 10.0f || blocked || has_bypass)) {
                c.wait += dt;
            } else {
                c.wait = 0.0f;
            }

            bool reverse = (c.wait > 2.0f && c.wait < 3.5f);
            Vec3 rear{c.pos.x - f.x * 3.0f, c.pos.y - f.y * 3.0f, c.pos.z};
            if (reverse) {
                if (std::hypot(rear.x - player.x, rear.y - player.y) <= 5.0f ||
                    !spawn_clear(phys, world, rear, c.yaw, c.model.half)) {
                    reverse = false;
                } else {
                    for (size_t j = 0; j < snapshots.size(); ++j) {
                        if (i != j && std::hypot(snapshots[j].pos.x - rear.x, snapshots[j].pos.y - rear.y) < 5.0f) {
                            reverse = false;
                            break;
                        }
                    }
                }
            }

            if (c.wait >= 3.5f) {
                c.wait = 0.0f;
                routes.erase(i);
                bypasses.erase(i);
            }

            float limit = 0.0f;
            if (blocked) {
                limit = 0.0f;
            } else if (!ramming && !has_bypass && (chase_dist < 7.0f || std::hypot(waypoint.x - c.pos.x, waypoint.y - c.pos.y) < 1.0f)) {
                limit = 0.0f;
            } else if (turning_around) {
                limit = 2.8f;
            } else if (has_bypass) {
                limit = 5.0f;
            } else if (avoid == Obstruction::Left || avoid == Obstruction::Right) {
                limit = 2.0f;
            } else {
                float pursuit_max = 26.0f + static_cast<float>(std::min(4u, stars)) * 1.5f;
                float straight = (ramming && chase_dist < 20.0f) ? std::clamp(player_vehicle->speed + 7.0f, 12.0f, 34.0f) : pursuit_max;
                limit = std::max(3.0f, straight / (1.0f + std::abs(diff) * 1.8f));
            }

            float throttle = reverse ? -0.6f : pursuit_throttle(c.speed, limit);
            float steer_input = reverse ? -steer : steer;
            c.drive(phys, world, throttle, steer_input, false, dt);
        }

        arrest |= (foot_arrest && !driving.has_value() && player_speed < 1.5f);
        bool rural = (get_region(player) != Region::La && get_region(player) != Region::Sf && get_region(player) != Region::Lv);
        event = response(seen, close, arrest, threat, rural, dt);
    } else {
        bust = 0.0f;
        fire_time = 0.0f;
        last_seen = std::nullopt;
        roadblocks.clear();
        bypasses.clear();
        for (size_t i : cops) {
            auto& c = cars.cars[i];
            if (std::abs(c.speed) > 0.1f) {
                c.drive(phys, world, 0.0f, 0.0f, false, dt);
            }
        }
    }
    return event;
}

std::vector<Light> Police::siren_lights(const VehicleManager& cars) const {
    if (stars == 0) return {};
    bool phase = (static_cast<uint32_t>(time * 6.0f) % 2 == 0);
    std::vector<Light> out;

    for (size_t i = 0; i < cars.cars.size(); ++i) {
        if (!is_cop(cars, i)) continue;
        const auto& c = cars.cars[i];
        Vec3 f = c.forward();
        Vec2 side{-f.y, f.x};
        float top = c.pos.z + c.model.half.z + 0.9f;

        for (float s : {0.35f, -0.35f}) {
            bool on = (s > 0.0f) ? phase : !phase;
            Light l;
            l.pos = Vec3{c.pos.x + side.x * s, c.pos.y + side.y * s, top};
            l.size = on ? 1.3f : 0.5f;
            if (s > 0.0f) {
                l.color = {255, 30, 30, static_cast<uint8_t>(on ? 255 : 40)};
            } else {
                l.color = {40, 80, 255, static_cast<uint8_t>(on ? 255 : 40)};
            }
            out.push_back(l);
        }
    }
    return out;
}

std::vector<size_t> Police::siren_vehicles(const VehicleManager& cars, std::optional<size_t> driving) const {
    if (stars == 0) return {};
    std::vector<size_t> out;
    for (size_t i = 0; i < cars.cars.size(); ++i) {
        const auto& c = cars.cars[i];
        if (is_cop(cars, i) && (!driving.has_value() || *driving != i) && c.health > 0.0f && c.driver >= 0) {
            bool in_roadblock = false;
            for (const auto& r : roadblocks) {
                if ((r.x - c.pos.x) * (r.x - c.pos.x) + (r.y - c.pos.y) * (r.y - c.pos.y) < 9.0f) {
                    in_roadblock = true;
                    break;
                }
            }
            if (!in_roadblock) out.push_back(i);
        }
    }
    return out;
}

}
