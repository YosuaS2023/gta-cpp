#pragma once
#include "sa/math.hpp"
#include <vector>
#include <string>
#include <string_view>
#include <unordered_map>
#include <optional>
#include <cstdint>
#include <span>

namespace sa {

class World;
class Car;
struct VehicleDef;

struct Route {
    size_t previous = 0;
    size_t target = 0;

    bool operator==(const Route& o) const {
        return previous == o.previous && target == o.target;
    }
};

struct Edge {
    size_t target = 0;
    uint8_t light = 0;
    Vec2 stop{0.0f, 0.0f};
    Vec2 dir{0.0f, 0.0f};
    bool dir_bit = false;
    std::optional<size_t> toward;
};

struct Node {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    bool pedestrian = false;
    float width = 0.0f;
    bool highway = false;
    bool not_highway = false;
    bool dead_end = false;
    bool parking = false;
    std::vector<Edge> edges;
};

struct Crossing {
    Vec3 center{0.0f, 0.0f, 0.0f};
    bool signalled = false;
};

struct PairHash {
    template <typename T1, typename T2>
    size_t operator()(const std::pair<T1, T2>& p) const {
        auto h1 = std::hash<T1>{}(p.first);
        auto h2 = std::hash<T2>{}(p.second);
        return h1 ^ (h2 + 0x9e3779b9 + (h1 << 6) + (h1 >> 2));
    }
};

class Paths {
public:
    std::vector<Node> nodes;
    std::unordered_map<std::pair<size_t, size_t>, std::vector<Crossing>, PairHash> crossings;

    static Paths load(World& world);
    static Paths from_nodes(std::vector<Node> nodes);

    bool crossing_wait(Route route, Vec3 p, uint64_t ms, std::span<const Car> cars, float speed) const;
    std::optional<Vec3> pursuit_waypoint(Vec3 from, Vec3 to) const;
    std::optional<std::vector<Vec3>> pursuit_route(Vec3 from, Vec3 to) const;
    std::optional<Vec3> navigation_waypoint(Vec3 from, Vec3 to, bool pedestrian) const;
    std::optional<std::vector<Vec3>> navigation_route(Vec3 from, Vec3 to, bool pedestrian) const;

    std::vector<std::pair<Vec3, float>> police_spawns(Vec3 at, float min_dist, float max_dist) const;
    std::optional<Route> nearby_ped_route(Vec3 p, size_t seed) const;
    Route next(Route route, size_t seed) const;
    Route next_away(Route route, size_t seed, Vec3 source) const;
    Route start_route(size_t node, size_t seed) const;

    Vec3 position(Route route, bool pedestrian) const;
    Vec3 traffic_target(Route route, Vec3 pos, float look, size_t seed) const;
    Vec3 traffic_target_flee(Route route, Vec3 pos, float look, size_t seed, std::optional<Vec3> source) const;

    bool red(Route route, float time) const;
    bool should_stop(Route route, Vec3 pos, uint64_t ms) const;
    std::optional<float> stop_distance(Route route, Vec3 pos, uint64_t ms) const;

    std::vector<Vec3> road_ring(Vec3 at, float min_dist, float max_dist) const;
    std::vector<size_t> candidates(Vec3 at, bool pedestrian) const;
    std::vector<size_t> candidates_out_of_view(Vec3 at, bool pedestrian, std::optional<std::pair<Vec3, Vec3>> view) const;
};

class TrafficRules {
public:
    std::unordered_map<std::string, uint16_t> masks;
    std::vector<std::vector<std::string>> gang_cars;

    static TrafficRules parse(std::string_view peds_txt, std::string_view cargrp_txt);
    bool permits(std::string_view name, std::string_view car_class) const;
    bool gang_car(uint8_t gang, std::string_view name) const;
    std::optional<size_t> pick_driver(
        size_t seed,
        const VehicleDef& car_def,
        uint8_t gang,
        std::span<const std::pair<std::string, uint8_t>> models
    ) const;
    static std::optional<std::string_view> special_driver(std::string_view car_model, size_t seed);
};

}
