#include "sa/paths.hpp"
#include "sa/world.hpp"
#include "sa/car.hpp"
#include "sa/traffic.hpp"
#include "sa/vehdata.hpp"
#include <fstream>
#include <sstream>
#include <queue>
#include <unordered_set>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <iostream>

namespace sa {

static inline float dist2d(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

static inline uint16_t u16_at(const uint8_t* d, size_t o) {
    return static_cast<uint16_t>(d[o] | (d[o + 1] << 8));
}

static inline int16_t i16_at(const uint8_t* d, size_t o) {
    return static_cast<int16_t>(d[o] | (d[o + 1] << 8));
}

static inline uint32_t u32_at(const uint8_t* d, size_t o) {
    return static_cast<uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (d[o + 3] << 24));
}

struct RawNode {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    std::pair<uint16_t, uint16_t> key{0, 0};
    bool pedestrian = false;
    size_t link = 0;
    size_t count = 0;
    float width = 0.0f;
    uint32_t flags = 0;
    bool usable = false;
};

struct Navi {
    Vec2 pos{0.0f, 0.0f};
    std::pair<uint16_t, uint16_t> attached{0, 0};
    Vec2 dir{0.0f, 0.0f};
    bool dir_bit = false;
    uint8_t light = 0;
    uint8_t same_lanes = 0;
    uint8_t opposite_lanes = 0;
};

struct Area {
    std::vector<RawNode> nodes;
    std::vector<std::pair<uint16_t, uint16_t>> links;
    std::vector<uint16_t> navlinks;
    std::vector<Navi> nav;
};

static std::optional<Area> parse_area(const uint8_t* d, size_t len) {
    if (len < 20) return std::nullopt;
    size_t n = u32_at(d, 0);
    size_t cars = u32_at(d, 4);
    size_t peds = u32_at(d, 8);
    size_t nav = u32_at(d, 12);
    size_t links = u32_at(d, 16);

    if (cars + peds != n || n > len / 28 || nav > len / 14 || links > len / 4) {
        return std::nullopt;
    }

    size_t nodeend = 20 + n * 28;
    size_t linkstart = nodeend + nav * 14;
    size_t linkend = linkstart + links * 4;
    size_t navstart = linkend + 768;
    if (len < navstart + links * 2) return std::nullopt;

    Area area;
    area.nodes.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        size_t o = 20 + i * 28;
        const uint8_t* b = d + o;
        uint32_t flags = u32_at(b, 24);
        size_t link = u16_at(b, 16);
        size_t count = flags & 15;
        if (link + count > links) return std::nullopt;

        Vec3 pos{
            static_cast<float>(i16_at(b, 8)) / 8.0f,
            static_cast<float>(i16_at(b, 10)) / 8.0f,
            static_cast<float>(i16_at(b, 12)) / 8.0f
        };

        RawNode node;
        node.pos = pos;
        node.key = {u16_at(b, 18), u16_at(b, 20)};
        node.pedestrian = (i >= cars);
        node.link = link;
        node.count = count;
        node.width = static_cast<float>(b[22]) / 16.0f;
        node.flags = flags;
        node.usable = (i >= cars) || ((flags & ((1 << 5) | (1 << 7))) == 0);
        area.nodes.push_back(node);
    }

    area.links.reserve(links);
    for (size_t i = 0; i < links; ++i) {
        size_t o = linkstart + i * 4;
        area.links.push_back({u16_at(d, o), u16_at(d, o + 2)});
    }

    area.navlinks.reserve(links);
    for (size_t i = 0; i < links; ++i) {
        size_t o = navstart + i * 2;
        area.navlinks.push_back(u16_at(d, o));
    }

    area.nav.reserve(nav);
    for (size_t i = 0; i < nav; ++i) {
        size_t o = nodeend + i * 14;
        const uint8_t* b = d + o;
        Navi item;
        item.pos = {
            static_cast<float>(i16_at(b, 0)) / 8.0f,
            static_cast<float>(i16_at(b, 2)) / 8.0f
        };
        item.attached = {u16_at(b, 4), u16_at(b, 6)};
        item.dir = {
            static_cast<float>(static_cast<int8_t>(b[8])) / 100.0f,
            static_cast<float>(static_cast<int8_t>(b[9])) / 100.0f
        };
        item.dir_bit = (b[11] & 0x40) != 0;
        item.light = b[12] & 3;
        item.same_lanes = (b[11] >> 3) & 7;
        item.opposite_lanes = b[11] & 7;
        area.nav.push_back(item);
    }

    return area;
}

Paths Paths::load(World& world) {
    std::unordered_map<size_t, Area> areas;
    for (size_t i = 0; i < 64; ++i) {
        char name[32];
        snprintf(name, sizeof(name), "nodes%zu.dat", i);
        if (auto data = world.read_file(name)) {
            if (auto a = parse_area(data->data(), data->size())) {
                areas[i] = std::move(*a);
            }
        }
    }

    std::unordered_map<std::pair<uint16_t, uint16_t>, size_t, PairHash> keys;
    std::vector<Node> nodes;

    for (size_t i = 0; i < 64; ++i) {
        auto it = areas.find(i);
        if (it != areas.end()) {
            for (const auto& n : it->second.nodes) {
                if (n.usable) {
                    keys[n.key] = nodes.size();
                    Node node;
                    node.pos = n.pos;
                    node.pedestrian = n.pedestrian;
                    node.width = n.width;
                    node.highway = (n.flags & (1 << 13)) != 0;
                    node.not_highway = (n.flags & (1 << 12)) != 0;
                    node.dead_end = (n.flags & (1 << 4)) != 0;
                    node.parking = ((n.flags >> 20) & 15) == 2;
                    nodes.push_back(node);
                }
            }
        }
    }

    for (const auto& [_, area] : areas) {
        for (const auto& n : area.nodes) {
            if (!n.usable) continue;
            auto kit = keys.find(n.key);
            if (kit == keys.end()) continue;
            size_t index = kit->second;

            for (size_t link = n.link; link < n.link + n.count; ++link) {
                if (link >= area.links.size()) continue;
                auto target_it = keys.find(area.links[link]);
                if (target_it == keys.end()) continue;
                size_t target = target_it->second;

                if (nodes[target].pedestrian != n.pedestrian) continue;

                size_t address = (link < area.navlinks.size()) ? area.navlinks[link] : 0;
                const Navi* navi = nullptr;
                if (!n.pedestrian) {
                    size_t nav_area = address >> 10;
                    size_t nav_idx = address & 1023;
                    auto ait = areas.find(nav_area);
                    if (ait != areas.end() && nav_idx < ait->second.nav.size()) {
                        navi = &ait->second.nav[nav_idx];
                    }
                }

                if (navi != nullptr) {
                    auto ait = keys.find(navi->attached);
                    bool toward = (ait != keys.end() && ait->second == target);
                    uint8_t lanes = toward ? navi->same_lanes : navi->opposite_lanes;
                    if (lanes == 0) continue;
                }

                Edge edge;
                edge.target = target;
                if (navi != nullptr) {
                    edge.light = navi->light;
                    edge.stop = navi->pos;
                    edge.dir = navi->dir;
                    edge.dir_bit = navi->dir_bit;
                    auto ait = keys.find(navi->attached);
                    if (ait != keys.end()) edge.toward = ait->second;
                }
                nodes[index].edges.push_back(edge);
            }
        }
    }

    std::cout << "paths: " << nodes.size() << " road/ped nodes from " << areas.size() << " areas\n";
    return from_nodes(std::move(nodes));
}

Paths Paths::from_nodes(std::vector<Node> nodes) {
    auto cells = [](Vec3 a, Vec3 b) {
        std::vector<std::pair<int, int>> res;
        int min_x = static_cast<int>(std::floor(std::min(a.x, b.x) / 32.0f));
        int max_x = static_cast<int>(std::floor(std::max(a.x, b.x) / 32.0f));
        int min_y = static_cast<int>(std::floor(std::min(a.y, b.y) / 32.0f));
        int max_y = static_cast<int>(std::floor(std::max(a.y, b.y) / 32.0f));
        for (int x = min_x; x <= max_x; ++x) {
            for (int y = min_y; y <= max_y; ++y) {
                res.push_back({x, y});
            }
        }
        return res;
    };

    std::unordered_map<std::pair<int, int>, std::vector<std::pair<size_t, size_t>>, PairHash> grid;
    std::unordered_set<std::pair<size_t, size_t>, PairHash> roads_seen;

    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (n.pedestrian) continue;
        for (const auto& e : n.edges) {
            std::pair<size_t, size_t> key{std::min(i, e.target), std::max(i, e.target)};
            if (roads_seen.contains(key) || dist2d(n.pos, nodes[e.target].pos) > 120.0f) continue;
            roads_seen.insert(key);
            for (auto c : cells(n.pos, nodes[e.target].pos)) {
                grid[c].push_back(key);
            }
        }
    }

    auto cross = [](Vec2 a, Vec2 b) {
        return a.x * b.y - a.y * b.x;
    };

    std::unordered_map<std::pair<size_t, size_t>, std::vector<Crossing>, PairHash> crossings;

    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (!n.pedestrian) continue;
        for (const auto& e : n.edges) {
            if (e.target <= i || dist2d(n.pos, nodes[e.target].pos) > 120.0f) continue;
            Vec3 b = nodes[e.target].pos;
            Vec2 r{b.x - n.pos.x, b.y - n.pos.y};

            std::unordered_set<std::pair<size_t, size_t>, PairHash> roads;
            for (auto cell : cells(n.pos, b)) {
                auto it = grid.find(cell);
                if (it != grid.end()) {
                    for (auto rk : it->second) roads.insert(rk);
                }
            }

            for (auto [a_idx, j_idx] : roads) {
                Vec3 c = nodes[a_idx].pos;
                Vec3 d = nodes[j_idx].pos;
                Vec2 s{d.x - c.x, d.y - c.y};
                float denom = cross(r, s);
                if (std::abs(denom) < 0.01f) continue;

                Vec2 delta{c.x - n.pos.x, c.y - n.pos.y};
                float t = cross(delta, s) / denom;
                float u = cross(delta, r) / denom;
                if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) continue;

                Vec3 center{
                    n.pos.x + r.x * t,
                    n.pos.y + r.y * t,
                    n.pos.z + (b.z - n.pos.z) * t
                };
                if (std::abs(center.z - (c.z + (d.z - c.z) * u)) > 2.0f) continue;

                bool signalled = false;
                for (const auto& edge : nodes[a_idx].edges) if (edge.light != 0) signalled = true;
                for (const auto& edge : nodes[j_idx].edges) if (edge.light != 0) signalled = true;

                for (auto key : {std::make_pair(i, e.target), std::make_pair(e.target, i)}) {
                    auto& list = crossings[key];
                    bool exists = false;
                    for (const auto& cr : list) {
                        if (dist2d(cr.center, center) < 2.0f) { exists = true; break; }
                    }
                    if (!exists) {
                        list.push_back(Crossing{center, signalled});
                    }
                }
            }
        }
    }

    Paths res;
    res.nodes = std::move(nodes);
    res.crossings = std::move(crossings);
    return res;
}

bool Paths::crossing_wait(Route route, Vec3 p, uint64_t ms, std::span<const Car> cars, float speed) const {
    auto it = crossings.find({route.previous, route.target});
    if (it == crossings.end()) return false;
    Vec3 a = nodes[route.previous].pos;
    Vec3 b = nodes[route.target].pos;
    float len = std::max(0.01f, dist2d(a, b));
    Vec2 dir{(b.x - a.x) / len, (b.y - a.y) / len};

    for (const auto& c : it->second) {
        float progress = (p.x - c.center.x) * dir.x + (p.y - c.center.y) * dir.y;
        if (progress < -4.8f || progress > -3.2f) continue;
        if (c.signalled && traffic::peds(ms) != traffic::GREEN) return true;
        for (const auto& car : cars) {
            if (car.speed <= 0.5f || std::abs(car.pos.z - c.center.z) > 2.0f) continue;
            Vec3 f = car.forward();
            float dx = c.center.x - car.pos.x;
            float dy = c.center.y - car.pos.y;
            float ahead = dx * f.x + dy * f.y;
            float off = std::abs(dx * f.y - dy * f.x);
            if (off < car.model.half.x + 4.0f &&
                ahead > -car.model.half.y &&
                ahead < car.model.half.y + car.speed * (8.0f / std::max(0.5f, speed) + 0.8f)) {
                return true;
            }
        }
    }
    return false;
}

std::optional<Vec3> Paths::pursuit_waypoint(Vec3 from, Vec3 to) const {
    return navigation_waypoint(from, to, false);
}

std::optional<std::vector<Vec3>> Paths::pursuit_route(Vec3 from, Vec3 to) const {
    return navigation_route(from, to, false);
}

std::optional<Vec3> Paths::navigation_waypoint(Vec3 from, Vec3 to, bool pedestrian) const {
    auto r = navigation_route(from, to, pedestrian);
    if (!r.has_value() || r->empty()) return std::nullopt;
    for (const auto& p : *r) {
        if (dist2d(from, p) >= 5.0f) return p;
    }
    return r->back();
}

std::optional<std::vector<Vec3>> Paths::navigation_route(Vec3 from, Vec3 to, bool pedestrian) const {
    auto nearest = [&](Vec3 p) -> std::optional<size_t> {
        size_t best_idx = 0;
        float best_d = 1e9f;
        bool found = false;
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto& n = nodes[i];
            if (n.pedestrian != pedestrian || n.edges.empty() || n.parking || std::abs(n.pos.z - p.z) >= 5.0f) continue;
            float d = dist2d(n.pos, p);
            if (d < best_d) {
                best_d = d;
                best_idx = i;
                found = true;
            }
        }
        if (found) return best_idx;
        return std::nullopt;
    };

    auto start_opt = nearest(from);
    auto goal_opt = nearest(to);
    if (!start_opt || !goal_opt) return std::nullopt;
    size_t start = *start_opt;
    size_t goal = *goal_opt;
    if (start == goal) return std::vector<Vec3>{to};

    using QueueItem = std::pair<float, size_t>;
    std::priority_queue<QueueItem, std::vector<QueueItem>, std::greater<QueueItem>> open;
    std::unordered_map<size_t, float> costs;
    std::unordered_map<size_t, size_t> parent;

    costs[start] = 0.0f;
    open.push({0.0f, start});

    for (int iter = 0; iter < 4096 && !open.empty(); ++iter) {
        auto [cur_score, node] = open.top();
        open.pop();

        if (node == goal) {
            std::vector<size_t> path_nodes = {goal};
            size_t curr = goal;
            while (curr != start) {
                curr = parent[curr];
                path_nodes.push_back(curr);
            }
            std::reverse(path_nodes.begin(), path_nodes.end());
            std::vector<Vec3> route_pts;
            for (size_t k = 0; k + 1 < path_nodes.size(); ++k) {
                route_pts.push_back(position(Route{path_nodes[k], path_nodes[k + 1]}, pedestrian));
            }
            return route_pts;
        }

        float cost = costs[node];
        for (const auto& edge : nodes[node].edges) {
            const auto& n = nodes[edge.target];
            if (n.pedestrian != pedestrian || n.parking) continue;
            float candidate = cost + std::max(0.1f, dist2d(nodes[node].pos, n.pos));
            auto cit = costs.find(edge.target);
            if (cit == costs.end() || candidate < cit->second) {
                costs[edge.target] = candidate;
                parent[edge.target] = node;
                float score = candidate + dist2d(n.pos, nodes[goal].pos);
                open.push({score, edge.target});
            }
        }
    }
    return std::nullopt;
}

std::vector<std::pair<Vec3, float>> Paths::police_spawns(Vec3 at, float min_dist, float max_dist) const {
    std::vector<std::pair<Vec3, float>> spawns;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (n.pedestrian || n.parking || n.dead_end) continue;
        float d = dist2d(n.pos, at);
        if (d <= min_dist || d >= max_dist || std::abs(n.pos.z - at.z) >= 5.0f) continue;

        const Edge* best_edge = nullptr;
        float best_ed = 1e9f;
        for (const auto& e : n.edges) {
            if (nodes[e.target].parking || nodes[e.target].pedestrian) continue;
            float ed = dist2d(nodes[e.target].pos, at);
            if (ed < best_ed) {
                best_ed = ed;
                best_edge = &e;
            }
        }
        if (best_edge != nullptr) {
            Vec3 b = nodes[best_edge->target].pos;
            float yaw = std::atan2(b.y - n.pos.y, b.x - n.pos.x);
            Vec3 p{n.pos.x + std::sin(yaw) * 1.8f, n.pos.y - std::cos(yaw) * 1.8f, n.pos.z};
            spawns.push_back({p, yaw});
        }
    }
    return spawns;
}

std::optional<Route> Paths::nearby_ped_route(Vec3 p, size_t seed) const {
    size_t best_idx = 0;
    float best_d = 1e9f;
    bool found = false;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (!n.pedestrian || n.edges.empty() || std::abs(n.pos.z - p.z) >= 3.0f) continue;
        float d = dist2d(n.pos, p);
        if (d < best_d) {
            best_d = d;
            best_idx = i;
            found = true;
        }
    }
    if (found) return start_route(best_idx, seed);
    return std::nullopt;
}

Route Paths::next(Route route, size_t seed) const {
    const auto& current = nodes[route.target];
    Vec2 incoming{
        current.pos.x - nodes[route.previous].pos.x,
        current.pos.y - nodes[route.previous].pos.y
    };
    float il = std::max(0.01f, std::hypot(incoming.x, incoming.y));

    std::vector<const Edge*> choices;
    for (const auto& e : current.edges) {
        if (e.target != route.previous && !nodes[e.target].dead_end && !nodes[e.target].parking) {
            choices.push_back(&e);
        }
    }

    std::vector<std::pair<size_t, float>> scores;
    float max_score = -1e9f;
    for (const auto* e : choices) {
        const auto& next_node = nodes[e->target];
        Vec2 d{next_node.pos.x - current.pos.x, next_node.pos.y - current.pos.y};
        float len = std::max(0.01f, std::hypot(d.x, d.y));
        float straight = (incoming.x * d.x + incoming.y * d.y) / (il * len);
        float road_quality = std::clamp(next_node.width - current.width, -2.0f, 2.0f) * 0.12f
                           + (next_node.highway ? 0.5f : 0.0f)
                           - (next_node.not_highway ? 0.15f : 0.0f);
        float score = straight * 2.0f + road_quality;
        scores.push_back({e->target, score});
        if (score > max_score) max_score = score;
    }

    std::vector<size_t> best;
    for (const auto& [target, score] : scores) {
        if (std::abs(score - max_score) < 0.08f) best.push_back(target);
    }

    size_t target = route.previous;
    if (!best.empty()) {
        target = best[seed % best.size()];
    } else {
        for (const auto& e : current.edges) {
            if (e.target != route.previous) { target = e.target; break; }
        }
        if (target == route.previous && !current.edges.empty()) {
            target = current.edges[0].target;
        }
    }
    return Route{route.target, target};
}

Route Paths::next_away(Route route, size_t seed, Vec3 source) const {
    const auto& current = nodes[route.target];
    Vec2 incoming{
        current.pos.x - nodes[route.previous].pos.x,
        current.pos.y - nodes[route.previous].pos.y
    };
    float il = std::max(0.01f, std::hypot(incoming.x, incoming.y));

    Vec2 away{current.pos.x - source.x, current.pos.y - source.y};
    float al = std::max(0.01f, std::hypot(away.x, away.y));

    float best_score = -1e9f;
    size_t best_target = 0;
    bool found = false;

    for (const auto& e : current.edges) {
        if (e.target == route.previous || nodes[e.target].pedestrian || nodes[e.target].dead_end || nodes[e.target].parking) continue;
        const auto& n = nodes[e.target];
        Vec2 d{n.pos.x - current.pos.x, n.pos.y - current.pos.y};
        float l = std::max(0.01f, std::hypot(d.x, d.y));
        float straight = (incoming.x * d.x + incoming.y * d.y) / (il * l);
        if (straight < -0.2f) continue;
        float score = (away.x * d.x + away.y * d.y) / (al * l) + straight * 0.15f;
        if (score > best_score) {
            best_score = score;
            best_target = e.target;
            found = true;
        }
    }

    if (found) return Route{route.target, best_target};
    return next(route, seed);
}

Route Paths::start_route(size_t node, size_t seed) const {
    const auto& edges = nodes[node].edges;
    std::vector<const Edge*> eligible;
    for (const auto& e : edges) {
        if (!nodes[e.target].dead_end && !nodes[e.target].parking) {
            eligible.push_back(&e);
        }
    }

    float max_score = -1e9f;
    std::vector<std::pair<size_t, float>> best;
    for (const auto* e : eligible) {
        const auto& n = nodes[e->target];
        float score = n.width + (n.highway ? 4.0f : 0.0f) - (n.not_highway ? 1.0f : 0.0f);
        best.push_back({e->target, score});
        if (score > max_score) max_score = score;
    }

    std::vector<size_t> tops;
    for (const auto& [target, score] : best) {
        if (std::abs(score - max_score) < 0.01f) tops.push_back(target);
    }

    size_t target = node;
    if (!tops.empty()) {
        target = tops[seed % tops.size()];
    } else if (!edges.empty()) {
        target = edges[0].target;
    }
    return Route{node, target};
}

Vec3 Paths::position(Route route, bool pedestrian) const {
    Vec3 a = nodes[route.previous].pos;
    Vec3 b = nodes[route.target].pos;
    if (!pedestrian) {
        float dx = b.x - a.x;
        float dy = b.y - a.y;
        float l = std::max(0.01f, std::hypot(dx, dy));
        b.x += dy / l * 1.8f;
        b.y -= dx / l * 1.8f;
    }
    return b;
}

Vec3 Paths::traffic_target(Route route, Vec3 pos, float look, size_t seed) const {
    return traffic_target_flee(route, pos, look, seed, std::nullopt);
}

Vec3 Paths::traffic_target_flee(Route route, Vec3 pos, float look, size_t seed, std::optional<Vec3> source) const {
    Vec3 b = position(route, false);
    Vec3 raw_a = nodes[route.previous].pos;
    Vec3 raw_b = nodes[route.target].pos;
    Vec3 a{raw_a.x + b.x - raw_b.x, raw_a.y + b.y - raw_b.y, raw_a.z};

    Vec2 d{b.x - a.x, b.y - a.y};
    float len = std::max(0.01f, std::hypot(d.x, d.y));
    float along = ((pos.x - a.x) * d.x + (pos.y - a.y) * d.y) / len;
    float remaining = std::max(0.0f, len - along);

    if (look <= remaining) {
        float t = std::clamp(along + look, 0.0f, len) / len;
        return Vec3{a.x + d.x * t, a.y + d.y * t, a.z + (b.z - a.z) * t};
    }

    Route next_r = source.has_value() ? next_away(route, seed, *source) : next(route, seed);
    Vec3 next_pt = position(next_r, false);
    float length = std::max(0.01f, dist2d(b, next_pt));
    float t = std::clamp((look - remaining) / length, 0.0f, 1.0f);
    return Vec3{
        b.x + (next_pt.x - b.x) * t,
        b.y + (next_pt.y - b.y) * t,
        b.z + (next_pt.z - b.z) * t
    };
}

bool Paths::red(Route route, float time) const {
    uint8_t light = 0;
    if (route.previous < nodes.size()) {
        for (const auto& e : nodes[route.previous].edges) {
            if (e.target == route.target) { light = e.light; break; }
        }
    }
    return traffic::for_group(light, static_cast<uint64_t>(std::max(0.0f, time) * 1000.0f)) != traffic::GREEN;
}

bool Paths::should_stop(Route route, Vec3 pos, uint64_t ms) const {
    auto dist = stop_distance(route, pos, ms);
    return dist.has_value() && *dist < 12.0f;
}

std::optional<float> Paths::stop_distance(Route route, Vec3 pos, uint64_t ms) const {
    if (route.previous >= nodes.size()) return std::nullopt;
    const Edge* edge = nullptr;
    for (const auto& e : nodes[route.previous].edges) {
        if (e.target == route.target) { edge = &e; break; }
    }
    if (edge == nullptr || edge->light == 0 || traffic::for_group(edge->light, ms) == traffic::GREEN) {
        return std::nullopt;
    }
    bool heading_to = (edge->toward == route.target);
    if (edge->dir_bit != heading_to) return std::nullopt;
    float s = heading_to ? 1.0f : -1.0f;
    float ahead = ((edge->stop.x - pos.x) * edge->dir.x + (edge->stop.y - pos.y) * edge->dir.y) * s;
    if (ahead > 0.0f) return ahead;
    return std::nullopt;
}

std::vector<Vec3> Paths::road_ring(Vec3 at, float min_dist, float max_dist) const {
    std::vector<Vec3> res;
    for (const auto& n : nodes) {
        if (n.pedestrian || n.edges.empty()) continue;
        float d = dist2d(n.pos, at);
        if (d > min_dist && d < max_dist) res.push_back(n.pos);
    }
    return res;
}

std::vector<size_t> Paths::candidates(Vec3 at, bool pedestrian) const {
    return candidates_out_of_view(at, pedestrian, std::nullopt);
}

std::vector<size_t> Paths::candidates_out_of_view(
    Vec3 at, bool pedestrian, std::optional<std::pair<Vec3, Vec3>> view
) const {
    std::vector<size_t> res;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (n.pedestrian != pedestrian || n.edges.empty() || std::abs(n.pos.z - at.z) > (pedestrian ? 15.0f : 25.0f)) continue;
        if (!pedestrian) {
            if (n.parking || n.dead_end) continue;
            bool has_valid_next = false;
            for (const auto& e : n.edges) {
                if (!nodes[e.target].parking && !nodes[e.target].dead_end) {
                    has_valid_next = true;
                    break;
                }
            }
            if (!has_valid_next) continue;
        }
        float d = dist2d(n.pos, at);
        if (d < 40.0f || d > 190.0f) continue;
        if (d > 90.0f) {
            res.push_back(i);
        } else if (view.has_value()) {
            Vec3 eye = view->first;
            Vec3 f = view->second;
            if ((n.pos.x - eye.x) * f.x + (n.pos.y - eye.y) * f.y < 0.0f) {
                res.push_back(i);
            }
        }
    }
    return res;
}

TrafficRules TrafficRules::parse(std::string_view peds_txt, std::string_view cargrp_txt) {
    TrafficRules rules;
    std::istringstream pstream{std::string(peds_txt)};
    std::string line;

    while (std::getline(pstream, line)) {
        size_t hash_pos = line.find('#');
        if (hash_pos != std::string::npos) line.erase(hash_pos);
        std::vector<std::string> tokens;
        std::string token;
        for (char ch : line) {
            if (ch == ',' || std::isspace(static_cast<unsigned char>(ch))) {
                if (!token.empty()) { tokens.push_back(token); token.clear(); }
            } else {
                token += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
        }
        if (!token.empty()) tokens.push_back(token);

        if (tokens.size() >= 7) {
            try {
                (void)std::stoul(tokens[0]);
                uint16_t mask = static_cast<uint16_t>(std::stoul(tokens[6], nullptr, 16));
                rules.masks[tokens[1]] = mask;
            } catch (...) {}
        }
    }

    std::istringstream cstream{std::string(cargrp_txt)};
    std::vector<std::vector<std::string>> all_groups;

    while (std::getline(cstream, line)) {
        size_t hash_pos = line.find('#');
        if (hash_pos != std::string::npos) line.erase(hash_pos);
        std::vector<std::string> tokens;
        std::string token;
        for (char ch : line) {
            if (ch == ',' || std::isspace(static_cast<unsigned char>(ch))) {
                if (!token.empty()) { tokens.push_back(token); token.clear(); }
            } else {
                token += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
        }
        if (!token.empty()) tokens.push_back(token);
        if (!tokens.empty()) all_groups.push_back(std::move(tokens));
    }

    for (size_t i = 18; i < 28; ++i) {
        if (i < all_groups.size()) {
            rules.gang_cars.push_back(all_groups[i]);
        } else {
            rules.gang_cars.push_back({});
        }
    }

    return rules;
}

bool TrafficRules::permits(std::string_view name, std::string_view car_class) const {
    std::string n{name};
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    auto it = masks.find(n);
    if (it == masks.end()) return false;

    int bit = -1;
    if (car_class == "normal") bit = 0;
    else if (car_class == "poorfamily") bit = 1;
    else if (car_class == "richfamily") bit = 2;
    else if (car_class == "executive") bit = 3;
    else if (car_class == "worker") bit = 4;
    else if (car_class == "big") bit = 5;
    else if (car_class == "taxi") bit = 6;
    else if (car_class == "moped") bit = 7;
    else if (car_class == "motorbike") bit = 8;
    else if (car_class == "leisureboat") bit = 9;
    else if (car_class == "workerboat") bit = 10;
    else if (car_class == "bicycle") bit = 11;
    else if (car_class == "on_foot") bit = 12;

    if (bit < 0) return false;
    return (it->second & (1 << bit)) != 0;
}

bool TrafficRules::gang_car(uint8_t gang, std::string_view name) const {
    if (gang == 0 || gang > gang_cars.size()) return false;
    std::string n{name};
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto& fleet = gang_cars[gang - 1];
    return std::find(fleet.begin(), fleet.end(), n) != fleet.end();
}

std::optional<std::string_view> TrafficRules::special_driver(std::string_view car_model, size_t seed) {
    if (car_model == "stretch") return "wmych";
    if (car_model == "mrwhoop") return "wmoice";
    if (car_model == "securica") return "wmysgrd";
    if (car_model == "pizzaboy") return "wmypizz";
    if (car_model == "bmx") return "wmybmx";
    if (car_model == "freeway") {
        if (seed % 3 == 0) return "bikera";
        if (seed % 3 == 1) return "bikerb";
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<size_t> TrafficRules::pick_driver(
    size_t seed,
    const VehicleDef& car_def,
    uint8_t gang,
    std::span<const std::pair<std::string, uint8_t>> models
) const {
    if (gang == 0) {
        if (auto want = special_driver(car_def.model, seed)) {
            for (size_t i = 0; i < models.size(); ++i) {
                if (models[i].first == *want) return i;
            }
        }
    }
    std::vector<size_t> choices;
    for (size_t i = 0; i < models.size(); ++i) {
        const auto& [name, g] = models[i];
        if (gang > 0) {
            if (g == gang && gang_car(gang, car_def.model)) choices.push_back(i);
        } else {
            if (g == 0 && permits(name, car_def.vehicle_class)) choices.push_back(i);
        }
    }
    if (choices.empty()) return std::nullopt;
    size_t rot = ((seed << 13) | (seed >> (sizeof(size_t) * 8 - 13))) % choices.size();
    return choices[rot];
}

}
