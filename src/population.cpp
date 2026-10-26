#include "sa/population.hpp"
#include "sa/car.hpp"
#include "sa/world.hpp"
#include "sa/phys.hpp"
#include "sa/gl.hpp"
#include "sa/dat.hpp"
#include "sa/txd.hpp"
#include "sa/img.hpp"
#include "sa/police.hpp"
#include "sa/traffic.hpp"
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>
#include <numbers>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

namespace sa {

static inline float dist2d(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

float angle_delta(float want, float have) {
    float d = want - have;
    while (d > std::numbers::pi_v<float>) d -= 2.0f * std::numbers::pi_v<float>;
    while (d < -std::numbers::pi_v<float>) d += 2.0f * std::numbers::pi_v<float>;
    return d;
}

bool cop_exit_ready(uint32_t wanted, bool player_stopped, bool occupied, float player_distance, float cruiser_speed, bool visible) {
    return wanted > 0 && player_stopped && occupied && player_distance < 12.0f && std::abs(cruiser_speed) < 2.5f && visible;
}

bool red_light(uint8_t group, float time) {
    return traffic::for_group(group, static_cast<uint64_t>(std::max(0.0f, time) * 1000.0f)) != traffic::GREEN;
}

float pose_lift(std::span<const Vec3> vertices) {
    float min_z = 0.0f;
    for (const auto& p : vertices) {
        if (std::isfinite(p.z)) {
            min_z = std::min(min_z, p.z);
        }
    }
    return -min_z;
}

static inline size_t lcg(size_t s) {
    return s * 1664525u + 1013904223u;
}

static inline uint32_t civilian_cash(size_t seed) {
    if (seed % 100 < 3) return 400;
    return static_cast<uint32_t>((seed / 100) % 25);
}

struct TurfDef {
    Vec2 center;
    float radius;
    uint8_t gang;
};

static const TurfDef TURF[5] = {
    {Vec2{2495.0f, -1685.0f}, 260.0f, 2}, // Grove Families
    {Vec2{2060.0f, -1650.0f}, 170.0f, 1}, // Ballas (Idlewood)
    {Vec2{1980.0f, -1200.0f}, 140.0f, 1}, // Ballas (Glen Park)
    {Vec2{2700.0f, -1200.0f}, 190.0f, 3}, // Vagos (Las Colinas)
    {Vec2{1830.0f, -2000.0f}, 150.0f, 8}  // Aztecas (El Corona)
};

static uint8_t gang_for_position(Vec3 pos) {
    for (const auto& t : TURF) {
        float dx = pos.x - t.center.x;
        float dy = pos.y - t.center.y;
        if (dx * dx + dy * dy < t.radius * t.radius) return t.gang;
    }
    return 0;
}

static uint8_t gang_for_spawn(Vec3 pos, size_t seed) {
    uint8_t local = gang_for_position(pos);
    if (local > 0 && ((seed ^ (seed >> 8)) & 1) == 1) return local;
    return 0;
}

static float vehicle_impact_damage(float speed) {
    if (!std::isfinite(speed)) return 0.0f;
    float impact = std::max(0.0f, std::abs(speed) - 3.0f);
    return impact * impact * 1.5f;
}

static std::optional<bool> apply_vehicle_impact(Person& person, float speed) {
    if (person.health <= 0.0f || person.hit_cd > 0.0f) return std::nullopt;
    float damage = vehicle_impact_damage(speed);
    if (damage <= 0.0f) return std::nullopt;
    person.health = std::max(0.0f, person.health - damage);
    person.hit_cd = 0.8f;
    bool killed = (person.health <= 0.0f);
    person.reaction = killed ? 0.0f : 1.5f;
    return killed;
}

static std::vector<std::tuple<std::string, std::string, uint8_t>> pedestrian_definitions(std::string_view text) {
    std::vector<std::tuple<std::string, std::string, uint8_t>> out;
    bool in_peds = false;
    std::istringstream stream{std::string(text)};
    std::string line;

    while (std::getline(stream, line)) {
        size_t comment_pos = line.find('#');
        if (comment_pos != std::string::npos) line = line.substr(0, comment_pos);
        auto trim = [](std::string_view s) {
            size_t start = s.find_first_not_of(" \t\r\n");
            if (start == std::string::npos) return std::string_view{};
            size_t end = s.find_last_not_of(" \t\r\n");
            return s.substr(start, end - start + 1);
        };
        auto trimmed = trim(line);
        if (trimmed.empty()) continue;

        auto str_iequals = [](std::string_view a, std::string_view b) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
            }
            return true;
        };

        if (str_iequals(trimmed, "peds")) { in_peds = true; continue; }
        if (str_iequals(trimmed, "end")) { in_peds = false; continue; }
        if (!in_peds) continue;

        std::vector<std::string> fields;
        std::string cur;
        for (char c : trimmed) {
            if (c == ',' || c == ' ' || c == '\t') {
                if (!cur.empty()) { fields.push_back(cur); cur.clear(); }
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty()) fields.push_back(cur);
        if (fields.size() < 4) continue;

        try {
            (void)std::stoul(fields[0]);
        } catch (...) {
            continue;
        }

        uint8_t gang = 0;
        if (fields[3] == "COP") gang = COP;
        else if (fields[3].rfind("GANG", 0) == 0) {
            try {
                gang = static_cast<uint8_t>(std::stoul(fields[3].substr(4)));
            } catch (...) { gang = 0; }
        }

        if (fields[3] == "CIVMALE" || fields[3] == "CIVFEMALE" || gang > 0) {
            std::string name = fields[1];
            for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            std::string txd = fields[2];
            for (char& c : txd) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            out.emplace_back(name, txd, gang);
        }
    }
    return out;
}

static std::unordered_map<std::string, std::pair<std::string, bool>> pedestrian_styles(std::string_view text) {
    std::unordered_map<std::string, std::pair<std::string, bool>> out;
    std::istringstream stream{std::string(text)};
    std::string line;

    while (std::getline(stream, line)) {
        size_t comment_pos = line.find('#');
        if (comment_pos != std::string::npos) line = line.substr(0, comment_pos);
        std::vector<std::string> fields;
        std::string cur;
        for (char c : line) {
            if (c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!cur.empty()) { fields.push_back(cur); cur.clear(); }
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty()) fields.push_back(cur);
        if (fields.size() < 6) continue;

        try {
            (void)std::stoul(fields[0]);
        } catch (...) {
            continue;
        }

        std::string name = fields[1];
        for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::string group = fields[5];
        for (char& c : group) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        bool female = (fields[3] == "CIVFEMALE" || group.find("woman") != std::string::npos ||
                       group == "shopping" || group == "pro");
        out[name] = {group, female};
    }
    return out;
}

Style style_for(std::string_view group, bool female) {
    if (group == "shuffle") return {"walk_shuffle", "run_civi", "sprint_panic", "idle_stance", 1.0f};
    if (group == "oldman") return {"walk_old", "run_old", "run_old", "idlestance_old", 0.9f};
    if (group == "gang1") return {"walk_gang1", "run_gang1", "sprint_panic", "idle_gang1", 1.25f};
    if (group == "gang2") return {"walk_gang2", "run_gang1", "sprint_panic", "idle_gang1", 1.25f};
    if (group == "fatman") return {"walk_fat", "run_fat", "run_fat", "idlestance_fat", 1.0f};
    if (group == "oldfatman") return {"walk_fatold", "run_fatold", "run_fatold", "idlestance_fat", 0.85f};
    if (group == "drunkman") return {"walk_drunk", "run_civi", "sprint_panic", "idle_stance", 0.9f};
    if (group == "shopping") return {"woman_walkshop", "woman_run", "woman_runpanic", "woman_idlestance", 1.1f};
    if (group == "busywoman") return {"woman_walkbusy", "woman_runbusy", "woman_runpanic", "woman_idlestance", 1.35f};
    if (group == "sexywoman") return {"woman_walksexy", "woman_runsexy", "woman_runpanic", "woman_idlestance", 1.1f};
    if (group == "pro") return {"woman_walkpro", "woman_run", "woman_runpanic", "woman_idlestance", 1.1f};
    if (group == "oldwoman") return {"woman_walkold", "woman_runfatold", "woman_runfatold", "woman_idlestance", 0.85f};
    if (group == "fatwoman" || group == "oldfatwoman") return {"woman_walkfatold", "woman_runfatold", "woman_runfatold", "woman_idlestance", 0.9f};
    if (female) return {"woman_walknorm", "woman_run", "woman_runpanic", "woman_idlestance", 1.2f};
    return {"walk_civi", "run_civi", "sprint_panic", "idle_stance", 1.25f};
}

static const char* ALL_CLIPS[] = {
    "walk_civi", "run_civi", "sprint_panic", "idle_stance", "walk_shuffle", "walk_old", "run_old", "idlestance_old",
    "walk_gang1", "walk_gang2", "run_gang1", "idle_gang1", "walk_fat", "run_fat", "idlestance_fat", "walk_fatold", "run_fatold", "walk_drunk",
    "woman_walkshop", "woman_run", "woman_runpanic", "woman_idlestance", "woman_walkbusy", "woman_runbusy", "woman_walksexy", "woman_runsexy",
    "woman_walkpro", "woman_walkold", "woman_runfatold", "woman_walkfatold", "woman_walknorm", "idle_chat", "cower", "handsup", "fightidle",
    "fighta_1", "fighta_2", "fighta_3", "gang_gunstand", "hit_front", "hit_back", "hit_l", "hit_r", "kd_left", "kd_right", "getup", "getup_front",
    "ko_shot_face", "ko_shot_front", "ko_shot_stom", "ko_skid_back", "ko_skid_front", "ko_spin_l", "ko_spin_r", "car_jackedlhs", "car_jackedrhs",
    "car_sit", "car_dead_lhs", "car_dead_rhs", "car_getout_lhs", "car_getout_rhs", "car_close_lhs", "car_close_rhs"
};

static bool looping(std::string_view c) {
    for (std::string_view p : {"hit_", "kd_", "ko_", "getup", "fighta_", "car_jacked"}) {
        if (c.rfind(p, 0) == 0) return false;
    }
    return true;
}

static float duration(const Animation& a) {
    float max_t = 0.1f;
    for (const auto& b : a.bones) {
        if (!b.keyframes.empty()) {
            max_t = std::max(max_t, b.keyframes.back().time);
        }
    }
    return max_t;
}

static std::optional<AimRotation> aim_rotation(
    const Ped& ped,
    std::optional<std::pair<const Animation*, float>> base,
    std::optional<std::pair<const Animation*, float>> overlay,
    float pitch,
    float yaw_delta
) {
    auto hand = ped.bone_matrix(24, base, overlay, std::nullopt);
    if (!hand.has_value()) return std::nullopt;
    float h00 = hand->m[0];
    float h10 = hand->m[1];
    float h20 = hand->m[2];
    float horizontal = std::sqrt(h00 * h00 + h10 * h10);
    return AimRotation{
        3,
        std::atan2(h00, h10) - std::clamp(yaw_delta, -1.2f, 1.2f),
        std::clamp(pitch, -1.2f, 1.2f) - std::atan2(h20, horizontal)
    };
}

static std::optional<Vec3> aimed_hand_world(
    const PedModel& model,
    Vec3 feet,
    float heading,
    std::optional<std::pair<const Animation*, float>> base,
    std::optional<std::pair<const Animation*, float>> overlay,
    std::optional<AimRotation> aim
) {
    auto hand = model.ped.bone_matrix(24, base, overlay, aim);
    if (!hand.has_value()) return std::nullopt;
    auto posed = model.ped.pose_aim(base, overlay, aim);
    float n = static_cast<float>(std::max(1ull, posed.size()));
    float sum_x = 0.0f, sum_y = 0.0f;
    for (const auto& p : posed) { sum_x += p.x; sum_y += p.y; }
    Vec2 offset{sum_x / n - model.bind_xy.x, sum_y / n - model.bind_xy.y};

    float angle = heading - std::numbers::pi_v<float> * 0.5f;
    float s = std::sin(angle), c = std::cos(angle);
    float x = hand->m[12] - offset.x;
    float y = hand->m[13] - offset.y;
    Vec3 res{
        feet.x + c * x - s * y,
        feet.y + s * x + c * y,
        feet.z + pose_lift(posed) + hand->m[14]
    };
    if (std::isfinite(res.x) && std::isfinite(res.y) && std::isfinite(res.z)) return res;
    return std::nullopt;
}

Vec2 jack_pose_offset(const Animation& animation) {
    for (const auto& b : animation.bones) {
        if (b.bone_id == 0 || b.name == "root" || b.name == "Root") {
            auto k = sample_bone(b, 0.0f);
            if (k.has_value() && k->translation.has_value()) {
                return Vec2{k->translation->x, k->translation->y};
            }
        }
    }
    return Vec2{0.0f, 0.0f};
}

Person::Person(size_t model_idx, Vec3 feet, Route r, uint32_t c, size_t s, uint8_t gang)
    : model(model_idx)
    , walker(feet)
    , route(r)
    , cash(c)
    , armed(gang == COP || (gang > 0 && ((s >> 5) % 2 == 0)))
    , brave((s >> 9) % 3 == 0)
    , fear(feet)
    , pace(0.88f + static_cast<float>(s % 13) * 0.02f)
    , pursuit_goal(feet)
{
    clip_t = static_cast<float>(s % 97) * 0.01f;
}

void Person::go(Act a, std::string_view c) {
    car_avoid.reset();
    act = a;
    act_t = 0.0f;
    stuck = 0.0f;
    if (act == Act::Walk) hold = 0.0f;
    if (clip != c || !looping(c)) {
        clip = std::string(c);
        clip_t = 0.0f;
    }
}

void Person::play(std::string_view c) {
    if (clip != c) {
        clip = std::string(c);
        clip_t = 0.0f;
    }
}

static void after_hit(Person& p, const Style& st) {
    if (p.hostile) {
        if (p.armed) p.go(Act::Shoot, "gang_gunstand");
        else p.go(Act::Fight, "fightidle");
    } else {
        p.hold = 12.0f;
        p.go(Act::Flee, st.panic);
    }
}

static void refresh_gunfire_fear(Person& q, Vec3 at, std::string_view panic, size_t variant) {
    if (!q.alive() || q.hostile || !(q.act == Act::Walk || q.act == Act::Chat || q.act == Act::HandsUp || q.act == Act::Flee || q.act == Act::Cower)) {
        return;
    }
    q.fear = at;
    q.hold = 10.0f + static_cast<float>(variant) * 3.0f;
    q.flee_safe_distance = 60.0f;
    if (q.act == Act::Flee || q.act == Act::Cower) {
        q.act_t = 0.0f;
        return;
    }
    if (dist2d(q.walker.feet, at) < 12.0f && variant == 0) {
        q.hold = 5.0f;
        q.go(Act::Cower, "cower");
    } else {
        q.go(Act::Flee, panic);
    }
}

static float traffic_braking(float brake, float traction) {
    return std::max(1.0f, std::min(std::max(0.1f, brake) * 4.0f, std::max(0.1f, traction) * 9.81f * 0.8f));
}

static float stop_speed(float gap, float braking) {
    braking = std::max(1.0f, braking);
    if (gap <= 0.0f) return 0.0f;
    return std::sqrt((braking * 0.65f) * (braking * 0.65f) + 2.0f * braking * gap) - braking * 0.65f;
}

static float following_speed(float gap, float leader, float braking) {
    if (gap <= 1.0f) return 0.0f;
    leader = std::max(0.0f, leader);
    braking = std::max(1.0f, braking);
    float safe = std::sqrt((braking * 0.65f) * (braking * 0.65f) + leader * leader + 2.0f * braking * (gap - 1.0f)) - braking * 0.65f;
    return std::min(std::max(0.0f, leader + (gap - 3.0f) / 1.2f), safe);
}

static std::optional<float> crossing_gap(
    Vec3 pos, Vec2 f, float speed, float length, Vec3 other, float yaw,
    float other_speed, float other_length, float other_width, uint64_t index, uint64_t other_index
) {
    if (other_speed < 0.5f) return std::nullopt;
    Vec2 g{std::cos(yaw), std::sin(yaw)};
    float cross = f.x * g.y - f.y * g.x;
    if (std::abs(cross) < 0.4f) return std::nullopt;
    Vec2 d{other.x - pos.x, other.y - pos.y};
    float along = (d.x * g.y - d.y * g.x) / cross;
    float theirs = (d.x * f.y - d.y * f.x) / cross;
    if (along < 0.0f || along > 35.0f || theirs < -other_length || theirs > 35.0f) return std::nullopt;
    float ours = along / std::max(2.0f, speed);
    float arrival = theirs / other_speed;
    float clearance = (other_length + length + 1.0f) / std::max(other_speed, std::max(2.0f, speed));
    if (arrival > 3.0f || ours > 4.0f || std::abs(ours - arrival) > clearance + 0.8f) return std::nullopt;
    bool committed = (theirs < other_length && along > length + 1.0f);
    if (!committed && (ours + 0.8f < arrival || (std::abs(ours - arrival) <= 0.8f && index < other_index))) {
        return std::nullopt;
    }
    return along - length - other_width - 1.2f;
}

static float cruise_speed(size_t model_idx, float max_kmh, bool highway, float length) {
    float variation = 0.82f + static_cast<float>((model_idx * 37) % 31) * 0.012f;
    float road = highway ? 17.0f : 10.0f;
    float spd = (road * variation * (length > 3.0f ? 0.8f : 1.0f));
    return std::max(2.0f, std::min(spd, std::max(10.0f, max_kmh) / 3.6f * 0.65f));
}

static bool vehicle_threat(const Car& car, Vec3 p) {
    if (car.speed < 3.0f || std::abs(car.pos.z - p.z) > 1.8f) return false;
    Vec3 f = car.forward();
    float dx = p.x - car.pos.x;
    float dy = p.y - car.pos.y;
    float ahead = dx * f.x + dy * f.y;
    return ahead > car.model.half.y && ahead < car.model.half.y + car.speed * 1.2f &&
           std::abs(dx * f.y - dy * f.x) < car.model.half.x + 0.65f;
}

static float traffic_throttle(float speed, float limit) {
    float error = limit - speed;
    if (error > 0.4f) return 0.4f;
    if (error < -0.4f) return -std::clamp(-error / 6.0f, 0.15f, 1.0f);
    return 0.0f;
}

static float native_simple_traffic_speed(float speed, float limit, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) return speed;
    limit = std::max(0.0f, limit);
    float step = dt * 50.0f;
    if (limit >= speed) return std::min(limit, speed + 0.05f * step);
    if (speed >= 0.1f) return std::max(limit, speed - 0.7f * step);
    return 0.0f;
}

static void ped_mesh_draw(const PedModel& model, std::span<const Vec3> vertices, Vec2 offset, float light) {
    uint8_t l = static_cast<uint8_t>(std::clamp(light * 255.0f, 60.0f, 255.0f));
    glColor4ub(l, l, l, 255);
    size_t start = 0;

    for (size_t gi = 0; gi < model.ped.geometries.size(); ++gi) {
        const auto& g = model.ped.geometries[gi];
        for (size_t mi = 0; mi < g.parts.size(); ++mi) {
            uint32_t tex = (gi < model.textures.size() && mi < model.textures[gi].size()) ? model.textures[gi][mi] : 0;
            glBindTexture(GL_TEXTURE_2D, tex);
            glBegin(GL_TRIANGLES);
            for (uint32_t idx : g.parts[mi]) {
                size_t vert_idx = start + idx;
                if (vert_idx < vertices.size() && idx < g.uv.size()) {
                    glTexCoord2f(g.uv[idx].x, g.uv[idx].y);
                    glVertex3f(vertices[vert_idx].x - offset.x, vertices[vert_idx].y - offset.y, vertices[vert_idx].z);
                }
            }
            glEnd();
        }
        start += g.pos.size();
    }
}

static uint32_t build_ped_display_list(const PedModel& model, std::span<const Vec3> vertices, Vec2 offset) {
    if (vertices.empty()) return 0;
    uint32_t list = glGenLists(1);
    if (list == 0) return 0;
    glNewList(list, GL_COMPILE);
    ped_mesh_draw(model, vertices, offset, 1.0f);
    glEndList();
    return list;
}

static void distant_traffic_step(Car& car, const Phys& phys, const World& world, float limit, float angle, float look, float dt) {
    car.speed = native_simple_traffic_speed(car.speed, limit, dt);
    float rate = std::clamp(2.0f * car.speed * std::sin(angle) / look, -0.8f, 0.8f);
    float heading = car.yaw + rate * dt * 0.5f;
    Vec3 pos{car.pos.x + std::cos(heading) * car.speed * dt, car.pos.y + std::sin(heading) * car.speed * dt, car.pos.z};
    auto hit = phys.ground_contact(world, Vec3{pos.x, pos.y, pos.z + 2.0f}, 4.0f);
    if (!hit.has_value() || std::abs(hit->height - pos.z) > 1.5f) {
        car.speed = 0.0f;
        return;
    }
    car.pos = Vec3{pos.x, pos.y, hit->height};
    car.yaw += rate * dt;
    car.yaw_rate = rate;
    car.pitch = -std::atan((hit->normal.x * std::cos(heading) + hit->normal.y * std::sin(heading)) / std::max(0.1f, hit->normal.z));
    car.roll = 0.0f;
    car.lateral_speed = 0.0f;
    car.vertical_speed = 0.0f;
    car.grounded = true;
    car.spin += car.speed * dt / std::max(0.1f, car.model.wheel_radius);
    car.dynamics.wheel_contact = {true, true, true, true};
    car.dynamics.wheel_state = {TyreState::Normal, TyreState::Normal, TyreState::Normal, TyreState::Normal};
    car.animate_wheels(0.0f, dt);
}

Population Population::load(World& world, GlGpu& gpu) {
    Population pop;
    pop.paths = Paths::load(world);

    auto peds_path = resolve_path(world.root, "data/peds.ide");
    std::string peds_txt;
    if (peds_path.has_value()) {
        std::ifstream f(*peds_path);
        if (f.is_open()) peds_txt.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }

    auto cargrp_path = resolve_path(world.root, "data/cargrp.dat");
    std::string cargrp_txt;
    if (cargrp_path.has_value()) {
        std::ifstream f(*cargrp_path);
        if (f.is_open()) cargrp_txt.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }

    pop.traffic_rules = TrafficRules::parse(peds_txt, cargrp_txt);
    auto styles = pedestrian_styles(peds_txt);

    for (const auto& [name, txd, gang] : pedestrian_definitions(peds_txt)) {
        auto dff_data = world.read_file(name + ".dff");
        if (!dff_data.has_value()) continue;
        auto ped_opt = Ped::load(*dff_data);
        if (!ped_opt.has_value()) continue;

        auto txd_data = world.read_file(txd + ".txd");
        if (!txd_data.has_value()) continue;
        auto images = parse_txd(*txd_data);
        if (!images.has_value()) continue;

        std::unordered_map<std::string, uint32_t> handles;
        for (const auto& im : *images) {
            handles[im.name] = gpu.texture(im);
        }

        std::vector<std::vector<uint32_t>> textures;
        for (const auto& g : ped_opt->geometries) {
            std::vector<uint32_t> mat_tex;
            for (const auto& m : g.materials) {
                if (m.texture.has_value()) {
                    auto it = handles.find(*m.texture);
                    mat_tex.push_back((it != handles.end()) ? it->second : 0);
                } else {
                    mat_tex.push_back(0);
                }
            }
            textures.push_back(std::move(mat_tex));
        }

        auto bind = ped_opt->bind_pose();
        float lift = pose_lift(bind);
        float sum_x = 0.0f, sum_y = 0.0f;
        float n = static_cast<float>(std::max(1ull, bind.size()));
        for (const auto& p : bind) { sum_x += p.x; sum_y += p.y; }
        Vec2 bind_xy{sum_x / n, sum_y / n};

        Style st = style_for("", false);
        bool female = false;
        auto sit = styles.find(name);
        if (sit != styles.end()) {
            st = style_for(sit->second.first, sit->second.second);
            female = sit->second.second;
        }

        PedModel pm;
        pm.bind_xy = bind_xy;
        pm.name = name;
        pm.ped = std::move(*ped_opt);
        pm.textures = std::move(textures);
        pm.lift = lift;
        pm.gang = gang;
        pm.style = st;
        pm.female = female;
        pop.models.push_back(std::move(pm));
    }

    auto ifp_path = resolve_path(world.root, "anim/ped.ifp");
    if (ifp_path.has_value()) {
        std::ifstream f(*ifp_path, std::ios::binary);
        if (f.is_open()) {
            std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            if (auto pkg = parse_ifp(bytes)) {
                for (const char* c : ALL_CLIPS) {
                    for (const auto& a : pkg->animations) {
                        auto eq_ci = [](std::string_view s1, std::string_view s2) {
                            if (s1.size() != s2.size()) return false;
                            for (size_t i = 0; i < s1.size(); ++i) {
                                if (std::tolower(static_cast<unsigned char>(s1[i])) != std::tolower(static_cast<unsigned char>(s2[i]))) return false;
                            }
                            return true;
                        };
                        if (eq_ci(a.name, c)) {
                            pop.anims[c] = a;
                            break;
                        }
                    }
                }
            }
        }
    }

    auto anim_img_path = resolve_path(world.root, "anim/anim.img");
    if (anim_img_path.has_value()) {
        if (auto img = ImgArchive::open(*anim_img_path)) {
            if (auto bikes_data = img->read("bikes.ifp")) {
                if (auto pkg = parse_ifp(*bikes_data)) {
                    for (const auto& a : pkg->animations) {
                        if (a.name == "BIKES_Ride" || a.name == "bikes_ride") {
                            pop.anims["bikes_ride"] = a;
                            break;
                        }
                    }
                }
            }
            if (auto colt_data = img->read("colt45.ifp")) {
                if (auto pkg = parse_ifp(*colt_data)) {
                    for (const auto& a : pkg->animations) {
                        if (a.name == "colt45_fire_2hands") {
                            pop.anims["cop_aim"] = a;
                            break;
                        }
                    }
                }
            }
            if (auto gangs_data = img->read("gangs.ifp")) {
                if (auto pkg = parse_ifp(*gangs_data)) {
                    for (const char* n : {"prtial_gngtlkA", "smkcig_prtl", "prtial_gngtlkB", "drnkbr_prtl",
                                          "prtial_gngtlkC", "prtial_gngtlkD", "prtial_gngtlkE", "prtial_gngtlkF",
                                          "prtial_gngtlkG", "prtial_gngtlkH"}) {
                        for (const auto& a : pkg->animations) {
                            if (a.name == n) {
                                pop.hang_clips.push_back(a);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }

    for (auto& m : pop.models) {
        auto car_sit_it = pop.anims.find("car_sit");
        if (car_sit_it != pop.anims.end()) {
            m.sit = m.ped.pose(car_sit_it->second, 0.0f);
            m.sit_list = build_ped_display_list(m, m.sit, Vec2{0.0f, 0.0f});
        }
        auto idle_it = pop.anims.find(m.style.idle);
        if (idle_it == pop.anims.end()) idle_it = pop.anims.find("idle_stance");
        if (idle_it != pop.anims.end()) {
            m.stand = m.ped.pose(idle_it->second, 0.0f);
            m.stand_list = build_ped_display_list(m, m.stand, m.bind_xy);
        }
        auto ride_it = pop.anims.find("bikes_ride");
        if (ride_it != pop.anims.end()) {
            m.ride = m.ped.pose(ride_it->second, 0.0f);
            m.ride_list = build_ped_display_list(m, m.ride, Vec2{0.0f, 0.0f});
        }
        auto walk_anim_it = pop.anims.find(m.style.walk);
        if (walk_anim_it == pop.anims.end()) walk_anim_it = pop.anims.find("walk_civi");
        if (walk_anim_it != pop.anims.end()) {
            float dur = duration(walk_anim_it->second);
            for (size_t f = 0; f < m.walk_lists.size(); ++f) {
                float tf = dur * (static_cast<float>(f) / static_cast<float>(m.walk_lists.size()));
                auto verts = m.ped.pose(walk_anim_it->second, tf);
                m.walk_lists[f] = build_ped_display_list(m, verts, m.bind_xy);
            }
        }
    }

    auto walk_it = pop.anims.find("walk_civi");
    if (walk_it != pop.anims.end()) pop.walk = walk_it->second;
    auto idle_it = pop.anims.find("idle_stance");
    if (idle_it != pop.anims.end()) pop.idle = idle_it->second;
    auto chat_it = pop.anims.find("idle_chat");
    if (chat_it != pop.anims.end()) pop.chat = chat_it->second;

    std::cout << "population: " << pop.models.size() << " pedestrian models, " << pop.anims.size() << " animation clips\n";
    return pop;
}

std::optional<std::pair<const Animation*, float>> Population::anim_at(std::string_view clip, float t) const {
    auto it = anims.find(std::string(clip));
    if (it == anims.end()) it = anims.find("idle_stance");
    if (it == anims.end()) return std::nullopt;
    float d = duration(it->second);
    float clamped_t = looping(clip) ? std::fmod(std::fmod(t, d) + d, d) : std::clamp(t, 0.0f, d - 0.001f);
    return std::make_pair(&it->second, clamped_t);
}

std::optional<size_t> Population::pick_model(uint8_t gang) const {
    std::vector<size_t> pool;
    for (size_t i = 0; i < models.size(); ++i) {
        if (models[i].gang == gang && traffic_rules.permits(models[i].name, "on_foot")) {
            pool.push_back(i);
        }
    }
    if (pool.empty()) {
        for (size_t i = 0; i < models.size(); ++i) {
            if (models[i].gang == 0 && traffic_rules.permits(models[i].name, "on_foot")) {
                pool.push_back(i);
            }
        }
    }
    if (pool.empty()) return std::nullopt;
    size_t rot = ((seed << 13) | (seed >> (sizeof(size_t) * 8 - 13))) % pool.size();
    return pool[rot];
}

std::optional<size_t> Population::pick_driver(const VehicleDef& car, uint8_t gang) const {
    std::vector<std::pair<std::string, uint8_t>> names;
    names.reserve(models.size());
    for (const auto& m : models) names.emplace_back(m.name, m.gang);
    return traffic_rules.pick_driver(seed, car, gang, names);
}

Route Population::route_near(Vec3 pos) const {
    size_t best_node = 0;
    float best_dist = 1e9f;
    bool found = false;

    for (size_t i = 0; i < paths.nodes.size(); ++i) {
        const auto& n = paths.nodes[i];
        if (n.pedestrian && !n.edges.empty() && std::abs(n.pos.z - pos.z) < 6.0f) {
            float d = dist2d(n.pos, pos);
            if (d < best_dist) {
                best_dist = d;
                best_node = i;
                found = true;
            }
        }
    }
    if (found) {
        return Route{best_node, paths.nodes[best_node].edges[0].target};
    }
    return Route{0, 0};
}

bool Population::spawn_idle(const World& world, const Phys& phys, Vec3 pos, float heading, uint8_t gang, uint8_t hang, size_t seed_val) {
    std::vector<size_t> pool;
    for (size_t i = 0; i < models.size(); ++i) {
        if (models[i].gang == gang) pool.push_back(i);
    }
    if (pool.empty()) return false;
    size_t model_idx = pool[(seed_val * 2654435761u) % pool.size()];
    auto z = phys.ground(world, Vec3{pos.x, pos.y, pos.z + 2.0f}, 5.0f);
    if (!z.has_value()) return false;

    for (const auto& p : people) {
        if (dist2d(p.walker.feet, pos) < 0.7f) return false;
    }
    Route route = route_near(pos);
    Person p{model_idx, Vec3{pos.x, pos.y, *z}, route, civilian_cash(seed_val), seed_val, models[model_idx].gang};
    p.hang = hang;
    p.heading = heading;
    p.moving = false;
    p.t = static_cast<float>(seed_val % 97) * 0.13f;
    p.clip = models[model_idx].style.idle;
    people.push_back(std::move(p));
    return true;
}

void Population::spawn_ped(const World& world, const Phys& phys, Vec3 at) {
    size_t alive_count = 0;
    for (const auto& p : people) if (p.alive() && p.hang == 0) alive_count++;
    if (alive_count >= max_peds || models.empty()) return;

    auto candidates = paths.candidates_out_of_view(at, true, view);
    if (candidates.empty()) return;
    size_t node = candidates[seed % candidates.size()];
    const auto& n = paths.nodes[node];
    if (n.edges.empty()) return;

    Vec3 pos = n.pos;
    const auto& edge = n.edges[seed % n.edges.size()];
    for (const auto& p : people) {
        if (dist2d(p.walker.feet, pos) < 6.0f) return;
    }
    auto z = phys.ground(world, Vec3{pos.x, pos.y, pos.z + 2.0f}, 5.0f);
    if (!z.has_value()) return;

    uint8_t gang = gang_for_spawn(pos, seed);
    auto model_idx = pick_model(gang);
    if (!model_idx.has_value()) return;

    Route route{node, edge.target};
    Person p{*model_idx, Vec3{pos.x, pos.y, *z}, route, civilian_cash(seed), seed, models[*model_idx].gang};

    size_t chat_count = 0;
    for (const auto& person : people) if (person.alive() && person.act == Act::Chat) chat_count++;
    if (((seed >> 11) % 18 == 0) && chat_count < 5) {
        seed = lcg(seed);
        if (auto m2 = pick_model(gang)) {
            float a = static_cast<float>((seed >> 4) % 628) * 0.01f;
            Vec3 o{pos.x + std::cos(a) * 1.1f, pos.y + std::sin(a) * 1.1f, *z};
            Person q{*m2, o, route, civilian_cash(seed), seed, models[*m2].gang};
            float hold_val = 7.0f + static_cast<float>((seed >> 7) % 10);
            p.fear = o;
            q.fear = p.walker.feet;
            p.hold = hold_val;
            q.hold = hold_val + 4.0f;
            p.heading = a;
            q.heading = a + std::numbers::pi_v<float>;
            p.go(Act::Chat, "idle_chat");
            q.go(Act::Chat, "idle_chat");
            people.push_back(std::move(q));
        }
    }
    people.push_back(std::move(p));
}

void Population::spawn_traffic(World& world, const Phys& phys, GlGpu& gpu, VehicleManager& cars, Vec3 at) {
    size_t traffic_count = 0;
    for (const auto& c : cars.cars) if (c.traffic.has_value()) traffic_count++;
    if (traffic_count >= max_traffic || cars.cars.size() >= 70) return;

    size_t to_spawn = (traffic_count < 6) ? 2 : 1;
    for (size_t s_iter = 0; s_iter < to_spawn && traffic_count < max_traffic; ++s_iter) {
        seed = lcg(seed);
        auto candidates = paths.candidates_out_of_view(at, false, view);
        if (candidates.empty()) return;
        size_t node = candidates[seed % candidates.size()];
        const auto& n = paths.nodes[node];
        Route route = paths.start_route(node, seed);
        Vec3 target = paths.nodes[route.target].pos;
        float yaw = std::atan2(target.y - n.pos.y, target.x - n.pos.x);
        Vec3 pos = n.pos;
        pos.x += std::sin(yaw) * 1.8f;
        pos.y -= std::cos(yaw) * 1.8f;

        bool too_close = false;
        for (const auto& c : cars.cars) {
            if (dist2d(c.pos, pos) < 12.0f) { too_close = true; break; }
        }
        if (too_close) continue;

        auto z = phys.ground(world, Vec3{pos.x, pos.y, pos.z + 4.0f}, 12.0f);
        if (!z.has_value()) continue;
        pos.z = *z;

        uint8_t gang = gang_for_spawn(pos, seed >> 3);
        std::vector<const VehicleDef*> choices;
        for (const auto& d : cars.defs) {
            if (!ambient_vehicle(d)) continue;
            if (gang > 0) {
                if (traffic_rules.gang_car(gang, d.model)) choices.push_back(&d);
            } else {
                choices.push_back(&d);
            }
        }
        if (choices.empty()) {
            for (const auto& d : cars.defs) {
                if (ambient_vehicle(d)) choices.push_back(&d);
            }
        }
        if (choices.empty()) return;

        const auto* def = choices[(seed / 97) % choices.size()];
        auto driver_idx = pick_driver(*def, gang);
        if (!driver_idx.has_value()) {
            driver_idx = pick_model(gang > 0 ? gang : 0);
        }
        if (!driver_idx.has_value() && !models.empty()) {
            driver_idx = seed % models.size();
        }
        if (!driver_idx.has_value()) return;

        if (auto car_idx = cars.spawn(world, gpu, def->id, pos, yaw)) {
            auto& c = cars.cars[*car_idx];
            if ((c.model.half.x > 1.2f || c.model.half.y > 3.5f) && (!n.highway && n.width < 2.0f)) {
                cars.cars.pop_back();
                continue;
            }
            if (!spawn_clear(phys, world, c.pos, c.yaw, c.model.half)) {
                cars.cars.pop_back();
                continue;
            }
            c.traffic = route;
            c.driver = static_cast<int32_t>(*driver_idx);
            traffic_count++;
        }
    }
}

void Population::traffic_gunfire(const Phys& phys, const World& world, const VehicleManager& cars, std::optional<size_t> driving) {
    for (auto it = traffic_fear.begin(); it != traffic_fear.end(); ) {
        uint64_t id = it->first;
        float until = it->second.until;
        Vec3 source = it->second.source;
        bool keep = false;
        if (until > time) {
            for (const auto& c : cars.cars) {
                if (c.id == id && c.traffic.has_value() && c.driver >= 0 && c.health > 0.0f &&
                    c.dynamics.occupant_damage[0] < 100.0f && dist2d(c.pos, source) < 60.0f) {
                    keep = true;
                    break;
                }
            }
        }
        if (keep) ++it;
        else it = traffic_fear.erase(it);
    }

    for (const auto& [source, quiet] : traffic_shots) {
        for (size_t i = 0; i < cars.cars.size(); ++i) {
            if (driving.has_value() && *driving == i) continue;
            const auto& c = cars.cars[i];
            if (!c.traffic.has_value() || c.driver < 0 || c.health <= 0.0f ||
                c.dynamics.occupant_damage[0] >= 100.0f || c.mission_role != 0 || is_cop(cars, i)) {
                continue;
            }
            float dx = c.pos.x - source.x;
            float dy = c.pos.y - source.y;
            float dz = c.pos.z - source.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < 0.09f || d2 > 2025.0f) continue;
            if (quiet) {
                Vec3 f = c.forward();
                if ((source.x - c.pos.x) * f.x + (source.y - c.pos.y) * f.y <= 0.0f ||
                    !visible(phys, world, c.pos, source)) {
                    continue;
                }
            }
            traffic_fear[c.id] = TrafficFear{source, time + 12.0f};
        }
    }
    traffic_shots.clear();
}

std::vector<std::tuple<Vec3, uint32_t, std::optional<int32_t>>> Population::take_dead_loot() {
    std::vector<std::tuple<Vec3, uint32_t, std::optional<int32_t>>> drops;
    for (auto& p : people) {
        if (p.health <= 0.0f && !p.loot_dropped) {
            p.loot_dropped = true;
            if (p.cash > 0 || p.armed) {
                drops.emplace_back(p.walker.feet, p.cash, p.armed ? std::make_optional(346) : std::nullopt);
            }
        }
    }
    return drops;
}

std::vector<PedImpact> Population::update(
    World& world,
    const Phys& phys,
    GlGpu& gpu,
    VehicleManager& cars,
    Vec3 at,
    std::optional<size_t> driving,
    float dt
) {
    std::vector<PedImpact> impacts;
    if (!std::isfinite(dt) || dt <= 0.0f) return impacts;

    time += dt;
    timer -= dt;
    seed = lcg(seed);

    std::vector<Person> keep_people;
    for (auto& p : people) {
        float d = dist2d(p.walker.feet, at);
        if (p.walker.feet.z > -100.0f && d < 230.0f && (p.alive() || p.act_t < 90.0f || d < 25.0f)) {
            keep_people.push_back(std::move(p));
        }
    }
    people = std::move(keep_people);

    if (timer <= 0.0f) {
        timer = 0.25f;
        for (int k = 0; k < 2; ++k) {
            seed = lcg(seed);
            spawn_ped(world, phys, at);
        }
        spawn_traffic(world, phys, gpu, cars, at);
    }
    traffic_gunfire(phys, world, cars, driving);

    struct CarSnap {
        Vec3 pos;
        float half_x;
        float half_y;
        float speed;
        float yaw;
        uint64_t id;
        bool active;
    };
    std::vector<CarSnap> snapshots;
    snapshots.reserve(cars.cars.size());
    for (const auto& c : cars.cars) {
        bool act = c.traffic.has_value() &&
                   (traffic_fear.contains(c.id) || !paths.stop_distance(*c.traffic, c.pos, static_cast<uint64_t>(time * 1000.0f)).has_value());
        snapshots.push_back(CarSnap{c.pos, c.model.half.x, c.model.half.y, c.speed, c.yaw, c.id, act});
    }

    for (size_t i = 0; i < cars.cars.size(); ++i) {
        if (driving.has_value() && *driving == i) continue;
        auto& car = cars.cars[i];
        if (!car.traffic.has_value()) continue;
        Route route = *car.traffic;

        auto fear_it = traffic_fear.find(car.id);
        bool fleeing = (fear_it != traffic_fear.end());
        std::optional<Vec3> fear_source = fleeing ? std::make_optional(fear_it->second.source) : std::nullopt;

        if (car.dynamics.occupant_damage[0] >= 100.0f) {
            car.drive(phys, world, (car.speed > 0.5f) ? -1.0f : 0.0f, 0.0f, true, dt);
            continue;
        }

        Vec3 target = paths.position(route, false);
        Vec3 raw_a = paths.nodes[route.previous].pos;
        Vec3 raw_b = paths.nodes[route.target].pos;
        bool passed = (car.pos.x - target.x) * (raw_b.x - raw_a.x) + (car.pos.y - target.y) * (raw_b.y - raw_a.y) > 0.0f;
        size_t route_seed = static_cast<size_t>(car.id);

        if (dist2d(car.pos, target) < 2.0f || passed) {
            route = fleeing ? paths.next_away(route, route_seed, *fear_source) : paths.next(route, route_seed);
            car.traffic = route;
        }

        float look = std::clamp(4.0f + std::max(0.0f, car.speed) * 0.65f, 4.0f, 12.0f);
        target = paths.traffic_target_flee(route, car.pos, look, route_seed, fear_source);
        float desired = std::atan2(target.y - car.pos.y, target.x - car.pos.x);
        float angle = angle_delta(desired, car.yaw);
        Vec3 f = car.forward();

        float braking = traffic_braking(car.handling.brake_deceleration, car.handling.traction_multiplier);
        float follow = 1e9f;
        bool blocked = false;

        for (size_t j = 0; j < snapshots.size(); ++j) {
            if (i == j) continue;
            const auto& s = snapshots[j];
            float dx = s.pos.x - car.pos.x;
            float dy = s.pos.y - car.pos.y;
            float ahead = dx * f.x + dy * f.y;
            float rel_yaw = angle_delta(s.yaw, car.yaw);
            float along = s.half_y * std::abs(std::cos(rel_yaw)) + s.half_x * std::abs(std::sin(rel_yaw));
            float across = s.half_x * std::abs(std::cos(rel_yaw)) + s.half_y * std::abs(std::sin(rel_yaw));

            if (ahead > 0.0f && ahead < 40.0f &&
                std::abs(dx * f.y - dy * f.x) < car.model.half.x + across + (std::abs(std::sin(rel_yaw)) > 0.4f ? 0.1f : 0.3f) &&
                std::abs(s.pos.z - car.pos.z) < 3.0f) {
                float gap = ahead - car.model.half.y - along;
                follow = std::min(follow, following_speed(gap, s.speed * std::cos(rel_yaw), braking));
                blocked |= (gap < 3.0f);
            }

            if (std::abs(s.pos.z - car.pos.z) < 1.8f) {
                float o_spd = s.active ? std::max(2.0f, s.speed) : s.speed;
                if (auto gap = crossing_gap(car.pos, Vec2{f.x, f.y}, car.speed, car.model.half.y, s.pos, s.yaw, o_spd, s.half_y, s.half_x, car.id, s.id)) {
                    follow = std::min(follow, stop_speed(*gap, braking));
                    blocked |= (*gap < 3.0f);
                }
            }
        }

        if (fleeing) {
            float lookahead = std::min(45.0f, std::max(0.0f, car.speed) * 0.65f + (car.speed * car.speed) / (2.0f * braking) + car.model.half.y + 3.0f);
            for (float side : {-car.model.half.x, 0.0f, car.model.half.x}) {
                Vec3 origin{car.pos.x - f.y * side, car.pos.y + f.x * side, car.pos.z + 0.85f};
                if (auto hit = phys.raycast(world, origin, Vec3{f.x, f.y, 0.0f}, lookahead)) {
                    float gap = *hit - car.model.half.y - 0.8f;
                    follow = std::min(follow, (gap <= 1.0f) ? 0.0f : stop_speed(gap, braking));
                    blocked |= (gap < 3.0f);
                }
            }
        }

        auto in_path = [&](Vec3 p) {
            float dx = p.x - car.pos.x;
            float dy = p.y - car.pos.y;
            float ahead = dx * f.x + dy * f.y;
            float speed_val = std::max(0.0f, car.speed);
            float stopping = speed_val * 0.65f + (speed_val * speed_val) / (2.0f * braking) + 2.0f;
            return ahead > 0.0f && ahead < car.model.half.y + std::max(6.0f, stopping) &&
                   std::abs(dx * f.y - dy * f.x) < car.model.half.x + 0.5f &&
                   std::abs(p.z - car.pos.z) < 1.8f;
        };

        bool people_blocked = (!driving.has_value() && in_path(at));
        if (!people_blocked) {
            for (const auto& p : people) {
                if (!p.alive()) continue;
                if (in_path(p.walker.feet)) { people_blocked = true; break; }
                if (p.act != Act::Walk || p.hold > 0.0f || !p.moving) continue;
                Vec3 end = paths.position(p.route, true);
                Vec3 feet = p.walker.feet;
                float d = std::max(0.01f, dist2d(end, feet));
                float spd = models[p.model].style.speed * p.pace;
                float t_lead = std::min(d / std::max(0.1f, spd), std::clamp(dist2d(car.pos, feet) / std::max(2.0f, car.speed), 0.0f, 1.5f));
                Vec3 predicted{feet.x + (end.x - feet.x) / d * spd * t_lead, feet.y + (end.y - feet.y) / d * spd * t_lead, feet.z};
                if (in_path(predicted)) { people_blocked = true; break; }
            }
        }

        auto stop_line = fleeing ? std::nullopt : paths.stop_distance(route, car.pos, static_cast<uint64_t>(time * 1000.0f));
        bool red = stop_line.has_value();

        const auto& road_node = paths.nodes[route.target];
        float calm_cruise = cruise_speed(car.def_index, car.handling.max_velocity, road_node.highway, car.model.half.y);
        float cruise = fleeing ? std::min(18.0f, std::min(calm_cruise * 1.5f, car.handling.max_velocity / 3.6f * 0.8f)) : calm_cruise;
        float turn_speed = std::clamp(cruise - std::abs(angle) * cruise, 2.0f, cruise);
        float signal_limit = stop_line.has_value() ? stop_speed(*stop_line - car.model.half.y - 0.8f, braking) : 1e9f;
        float limit = people_blocked ? 0.0f : std::min(turn_speed, std::min(follow, signal_limit));

        float throttle = (fleeing && limit - car.speed > 0.4f) ? 0.8f : traffic_throttle(car.speed, limit);
        float wheelbase = std::max(1.0f, car.model.half.y * 1.4f);
        float steer_lock_rad = std::clamp(car.handling.steering_lock, 1.0f, 60.0f) * (std::numbers::pi_v<float> / 180.0f);
        float raw_steer_val = std::clamp(std::atan(2.0f * wheelbase * std::sin(angle) / look) / steer_lock_rad, -1.0f, 1.0f);
        float steer = fleeing ? (std::sqrt(std::abs(raw_steer_val)) * (raw_steer_val >= 0.0f ? 1.0f : -1.0f)) : raw_steer_val;

        if (!red && !people_blocked && !blocked && (car.wait > 3.0f || (std::abs(car.speed) < 0.5f && std::abs(angle) > 1.5f))) {
            car.wait = std::min(5.0f, car.wait + dt);
        } else {
            car.wait = 0.0f;
        }

        if (car.wait > 3.0f) {
            Vec3 rear{car.pos.x - f.x * 3.0f, car.pos.y - f.y * 3.0f, car.pos.z};
            bool rear_clear = true;
            for (size_t j = 0; j < snapshots.size(); ++j) {
                if (i != j && dist2d(snapshots[j].pos, rear) < 4.0f) { rear_clear = false; break; }
            }
            if (rear_clear) {
                for (const auto& p : people) {
                    if (p.alive() && dist2d(p.walker.feet, rear) < car.model.half.y + 1.0f) { rear_clear = false; break; }
                }
            }
            if (rear_clear && (driving.has_value() || dist2d(at, rear) > car.model.half.y + 1.0f) &&
                spawn_clear(phys, world, rear, car.yaw, car.model.half)) {
                auto r_copy = car.traffic;
                car.drive(phys, world, -0.5f, (angle >= 0.0f) ? -1.0f : 1.0f, false, dt);
                car.traffic = r_copy;
                if (car.wait >= 4.0f) car.wait = 0.0f;
                continue;
            }
        }

        bool near_player = (dist2d(car.pos, at) < 8.0f) || fleeing;
        if (!near_player) {
            distant_traffic_step(car, phys, world, limit, angle, look, dt);
        } else {
            car.drive(phys, world, throttle, steer, false, dt);
        }
        if (car.speed < 0.0f) car.speed = 0.0f;
    }

    social_timer -= dt;
    if (social_timer <= 0.0f) {
        social_timer = 4.0f;
        size_t chatting_peds = 0;
        for (const auto& p : people) if (p.act == Act::Chat) chatting_peds++;
        if (chatting_peds <= 4) {
            auto calm = [&](const Person& p) {
                return p.alive() && p.hang == 0 && !p.hostile && p.act == Act::Walk &&
                       models[p.model].gang != COP && !paths.crossings.contains({p.route.previous, p.route.target});
            };
            for (size_t i = 0; i < people.size(); ++i) {
                if (!calm(people[i])) continue;
                for (size_t j = i + 1; j < people.size(); ++j) {
                    if (!calm(people[j])) continue;
                    float d = dist2d(people[i].walker.feet, people[j].walker.feet);
                    if (std::abs(people[i].walker.feet.z - people[j].walker.feet.z) < 0.5f &&
                        d >= 1.2f && d <= 2.5f && models[people[i].model].gang == models[people[j].model].gang) {
                        bool near_car = false;
                        for (const auto& c : cars.cars) {
                            if (dist2d(c.pos, people[i].walker.feet) < 6.0f) { near_car = true; break; }
                        }
                        if (!near_car) {
                            people[i].fear = people[j].walker.feet;
                            people[j].fear = people[i].walker.feet;
                            float hold_val = 3.0f + static_cast<float>(seed % 3);
                            people[i].hold = hold_val;
                            people[j].hold = hold_val;
                            people[i].go(Act::Chat, "idle_chat");
                            people[j].go(Act::Chat, "idle_chat");
                            goto social_done;
                        }
                    }
                }
            }
        }
    }
social_done:

    bool on_foot = !driving.has_value();
    bool arrest = false;
    float hurt = 0.0f;
    std::vector<std::pair<Vec3, Vec3>> new_shots;
    std::vector<std::pair<Vec3, bool>> new_blood;
    std::vector<size_t> boarded_cops;

    for (size_t i = 0; i < people.size(); ++i) {
        auto& p = people[i];
        p.hit_cd = std::max(0.0f, p.hit_cd - dt);
        p.reaction = std::max(0.0f, p.reaction - dt);
        p.attack_cd -= dt;
        p.act_t += dt;
        p.clip_t += dt * (p.act == Act::Walk ? p.pace : 1.0f);
        p.t += dt;

        if (p.alive() && !p.hostile && models[p.model].gang != COP &&
            (p.act == Act::Walk || p.act == Act::Chat || p.act == Act::HandsUp)) {
            for (const auto& c : cars.cars) {
                if (vehicle_threat(c, p.walker.feet)) {
                    p.fear = c.pos;
                    p.hold = 4.0f;
                    p.go(Act::Flee, models[p.model].style.panic);
                    break;
                }
            }
        }

        if (p.hang > 0) {
            if (p.reaction > 0.0f || p.act != Act::Walk || !p.alive()) {
                p.hang = 0;
            } else {
                p.moving = false;
                continue;
            }
        }

        const auto& m = models[p.model];
        const auto& st = m.style;
        Vec3 f = p.walker.feet;

        if (p.exit.has_value()) {
            if (p.alive() && p.act == Act::Exit) {
                Car* target_car = nullptr;
                for (auto& c : cars.cars) {
                    if (c.id == p.exit->car) { target_car = &c; break; }
                }
                if (target_car != nullptr) {
                    size_t door_idx = p.exit->right ? 1 : 0;
                    if (p.act_t < p.exit->getout) {
                        target_car->door_angles[door_idx] = std::clamp(p.act_t / 0.35f, 0.0f, 1.0f);
                    } else if (p.act_t < p.exit->getout + p.exit->close) {
                        p.jack_origin = std::nullopt;
                        p.clip = p.exit->right ? "car_close_rhs" : "car_close_lhs";
                        p.clip_t = p.act_t - p.exit->getout;
                        target_car->door_angles[door_idx] = std::clamp(1.0f - p.clip_t / p.exit->close, 0.0f, 1.0f);
                    } else {
                        target_car->door_angles[door_idx] = 0.0f;
                        door_sounds.emplace_back(target_car->pos, false);
                        p.exit = std::nullopt;
                        p.jack_origin = std::nullopt;
                        p.go(wanted >= 2 ? Act::Shoot : (wanted > 0 ? Act::Fight : Act::Walk),
                             wanted >= 2 ? "gang_gunstand" : (wanted > 0 ? st.run : st.walk));
                    }
                    p.moving = false;
                    continue;
                }
            }
            p.exit = std::nullopt;
            p.jack_origin = std::nullopt;
        }

        float px = at.x - f.x;
        float py = at.y - f.y;
        float pd = (std::abs(at.z - f.z) > 8.0f) ? 1000.0f : std::max(0.01f, std::hypot(px, py));
        float to_player = std::atan2(py, px);
        Vec2 wish{0.0f, 0.0f};
        std::optional<float> face = std::nullopt;

        if (p.alive() && p.cop_seat.has_value()) {
            uint64_t car_id = p.cop_seat->first;
            bool car_ok = false;
            for (const auto& c : cars.cars) {
                if (c.id == car_id && c.health > 0.0f) { car_ok = true; break; }
            }
            if (!car_ok) {
                p.cop_seat = std::nullopt;
            } else if (p.act == Act::ReturnCar && wanted > 0 && pd < 24.0f) {
                p.hostile = true;
                p.go(Act::Fight, st.run);
            } else if (p.act != Act::Exit && (wanted == 0 || pd > (driving.has_value() ? 20.0f : 35.0f)) && p.act != Act::ReturnCar) {
                p.hostile = false;
                p.go(Act::ReturnCar, st.walk);
            }
        }

        auto dur_fn = [&](std::string_view c) {
            auto it = anims.find(std::string(c));
            return (it != anims.end()) ? duration(it->second) : 0.8f;
        };

        if (!p.alive()) {
            if (p.act != Act::Dying) p.go(Act::Dying, "ko_shot_front");
            if (!p.pooled && p.act_t > dur_fn(p.clip)) {
                p.pooled = true;
                new_blood.emplace_back(f, true);
            }
            wish = p.slide;
        } else {
            if (!p.hostile && p.brave && m.gang != 0 && m.gang != 2 && m.gang != COP && on_foot && pd < 11.0f &&
                (p.act == Act::Walk || p.act == Act::Chat)) {
                p.hostile = true;
                if (p.armed) p.go(Act::Shoot, "gang_gunstand");
                else p.go(Act::Fight, st.run);
            }

            if (m.gang == COP) {
                if (wanted == 0) {
                    if (p.hostile) {
                        p.hostile = false;
                        p.go(Act::Walk, st.walk);
                    }
                } else if (!p.hostile && !(p.cop_seat.has_value() && p.act == Act::ReturnCar) &&
                           pd < 60.0f && visible(phys, world, f, at) &&
                           (p.act == Act::Walk || p.act == Act::Chat || p.act == Act::Flee || p.act == Act::Cower || p.act == Act::HandsUp)) {
                    p.hostile = true;
                    if (wanted >= 2) p.go(Act::Shoot, "gang_gunstand");
                    else p.go(Act::Fight, st.run);
                } else if (wanted >= 2 && p.act == Act::Fight) {
                    p.go(Act::Shoot, "gang_gunstand");
                } else if (wanted == 1 && p.act == Act::Shoot) {
                    p.go(Act::Fight, st.run);
                }
            }

            Vec2 chase{px / pd, py / pd};
            if (m.gang == COP && visible(phys, world, f, at)) {
                p.pursuit_goal = at;
            }
            if (m.gang == COP && p.hostile && !visible(phys, world, f, at)) {
                p.hold -= dt;
                if (p.hold <= 0.0f || dist2d(f, p.fear) < 1.0f) {
                    p.fear = paths.navigation_waypoint(f, p.pursuit_goal, true).value_or(f);
                    p.hold = 1.0f;
                }
                float length = std::max(0.1f, dist2d(f, p.fear));
                chase = Vec2{(p.fear.x - f.x) / length, (p.fear.y - f.y) / length};
            }

            switch (p.act) {
                case Act::Walk: {
                    Vec3 target = paths.position(p.route, true);
                    if (p.hold <= 0.0f && (dist2d(f, target) < 1.0f || p.stuck > 3.0f)) {
                        bool reached = (dist2d(f, target) < 1.0f);
                        p.route = paths.next(p.route, seed + i);
                        p.stuck = 0.0f;
                        if (reached && ((seed ^ (i * 7919) ^ p.route.previous) % 17 == 0)) {
                            p.hold = 1.5f + static_cast<float>((seed >> 9) % 25) * 0.1f;
                        }
                    }
                    if (p.hold > 0.0f) {
                        p.hold = std::max(0.0f, p.hold - dt);
                        p.play(st.idle);
                    } else {
                        target = paths.position(p.route, true);
                        float dx = target.x - f.x;
                        float dy = target.y - f.y;
                        float l = std::max(0.1f, std::hypot(dx, dy));
                        bool blocked = paths.crossing_wait(p.route, f, static_cast<uint64_t>(time * 1000.0f), cars.cars, st.speed * p.pace);
                        if (!blocked) {
                            for (const auto& c : cars.cars) {
                                if (dist2d(c.pos, f) < c.model.half.x + 0.8f && std::abs(c.speed) > 1.0f) {
                                    blocked = true;
                                    break;
                                }
                            }
                        }
                        if (pd < 1.3f) blocked = true;
                        if (!blocked) {
                            wish = Vec2{dx / l * st.speed * p.pace, dy / l * st.speed * p.pace};
                        }
                        p.play(p.moving ? st.walk : st.idle);
                    }
                    break;
                }
                case Act::Chat: {
                    face = std::atan2(p.fear.y - f.y, p.fear.x - f.x);
                    p.play("idle_chat");
                    if (p.act_t > p.hold) p.go(Act::Walk, st.walk);
                    break;
                }
                case Act::Flee: {
                    float dx = f.x - p.fear.x;
                    float dy = f.y - p.fear.y;
                    float l = std::max(0.1f, std::hypot(dx, dy));
                    float s = 5.0f * st.speed / 1.25f;
                    wish = Vec2{dx / l * s, dy / l * s};
                    p.play(st.panic);
                    if (p.stuck > 1.2f) {
                        p.hold = 5.0f;
                        p.go(Act::Cower, "cower");
                    } else if (p.act_t > p.hold && l > p.flee_safe_distance) {
                        if (auto nr = paths.nearby_ped_route(f, seed + i)) p.route = *nr;
                        p.go(Act::Walk, st.walk);
                    }
                    break;
                }
                case Act::Cower: {
                    p.play("cower");
                    if (p.act_t > p.hold) {
                        p.hold = 10.0f;
                        p.go(Act::Flee, st.panic);
                    }
                    break;
                }
                case Act::HandsUp: {
                    face = to_player;
                    p.play("handsup");
                    if (p.act_t > 2.5f) {
                        p.fear = at;
                        p.hold = 10.0f;
                        p.go(Act::Flee, st.panic);
                    }
                    break;
                }
                case Act::Fight: {
                    if (pd > 45.0f) {
                        p.hostile = false;
                        p.go(p.cop_seat.has_value() ? Act::ReturnCar : Act::Walk, st.walk);
                    } else if (!on_foot) {
                        face = to_player;
                        if (pd > 2.0f) {
                            wish = Vec2{chase.x * 2.8f, chase.y * 2.8f};
                            p.play(st.run);
                        } else {
                            p.play("gang_gunstand");
                        }
                    } else {
                        face = to_player;
                        bool busy = (p.clip.rfind("fighta_", 0) == 0 && p.clip_t < dur_fn(p.clip));
                        if (pd > 1.3f && !busy) {
                            wish = Vec2{chase.x * 4.2f, chase.y * 4.2f};
                            p.play(st.run);
                        } else if (m.gang == COP) {
                            arrest |= visible(phys, world, f, at);
                            p.play("gang_gunstand");
                        } else if (p.attack_cd <= 0.0f) {
                            p.attack_cd = 0.9f;
                            p.combo = (p.combo + 1) % 3;
                            p.clip = (p.combo == 0) ? "fighta_1" : (p.combo == 1 ? "fighta_2" : "fighta_3");
                            p.clip_t = 0.0f;
                            if (pd < 1.7f) hurt += (p.combo == 2) ? 7.0f : 4.0f;
                        } else if (!busy) {
                            p.play("fightidle");
                        }
                    }
                    break;
                }
                case Act::Shoot: {
                    if (m.gang == COP) {
                        p.aim_yaw = angle_delta(to_player, p.heading);
                        auto base = anim_at((p.clip == "gang_gunstand") ? st.idle : p.clip, p.clip_t);
                        auto over = anim_at("cop_aim", 0.2f);
                        Vec3 fallback{f.x + std::cos(to_player) * 0.45f, f.y + std::sin(to_player) * 0.45f, f.z + 1.4f};
                        Vec3 neutral = aimed_hand_world(m, f, p.heading, base, over, std::nullopt).value_or(fallback);
                        p.aim_pitch = std::clamp(std::atan((at.z + 1.0f - neutral.z) / std::max(0.1f, pd)), -1.2f, 1.2f);
                    }
                    if (m.gang == COP && on_foot && pd < 1.5f && visible(phys, world, f, at)) {
                        arrest = true;
                        p.play("gang_gunstand");
                    } else if (pd > 60.0f) {
                        p.hostile = false;
                        p.go(Act::Walk, st.walk);
                    } else if (pd > 28.0f || (m.gang == COP && !visible(phys, world, f, at))) {
                        face = std::atan2(chase.y, chase.x);
                        wish = Vec2{chase.x * 4.0f, chase.y * 4.0f};
                        p.play(st.run);
                    } else {
                        face = to_player;
                        p.play("gang_gunstand");
                        if (p.attack_cd <= 0.0f) {
                            p.attack_cd = 0.8f + static_cast<float>((seed >> (i % 16)) % 7) * 0.1f;
                            Vec3 hand{f.x + std::cos(to_player) * 0.45f, f.y + std::sin(to_player) * 0.45f, f.z + 1.4f};
                            if (m.gang == COP) {
                                auto base = anim_at((p.clip == "gang_gunstand") ? st.idle : p.clip, p.clip_t);
                                auto over = anim_at("cop_aim", 0.2f);
                                auto aim = aim_rotation(m.ped, base, over, p.aim_pitch, angle_delta(to_player, p.heading));
                                hand = aimed_hand_world(m, f, p.heading, base, over, aim).value_or(hand);
                            }
                            Vec3 tgt{at.x, at.y, at.z + 1.0f};
                            Vec3 d{tgt.x - hand.x, tgt.y - hand.y, tgt.z - hand.z};
                            float l = std::max(0.1f, std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
                            Vec3 dir{d.x / l, d.y / l, d.z / l};
                            float wall = phys.raycast(world, hand, dir, l).value_or(l);
                            float roll = static_cast<float>((seed >> ((i * 3) % 20)) % 100) / 100.0f;
                            bool hit = (wall >= l - 0.8f && roll < std::max(0.12f, 0.6f - pd / 60.0f));
                            Vec3 end = hit ? tgt : Vec3{
                                hand.x + dir.x * std::min(wall, l + 6.0f) + (roll - 0.5f) * 1.4f,
                                hand.y + dir.y * std::min(wall, l + 6.0f) + (0.5f - roll) * 1.4f,
                                hand.z + dir.z * std::min(wall, l + 6.0f) + (roll - 0.5f)
                            };
                            new_shots.emplace_back(hand, end);
                            if (hit) {
                                if (driving.has_value() && *driving < cars.cars.size()) {
                                    cars.cars[*driving].health = std::max(1.0f, cars.cars[*driving].health - 2.5f);
                                } else {
                                    hurt += 6.0f;
                                }
                            }
                        }
                    }
                    break;
                }
                case Act::Hit: {
                    if (p.act_t > dur_fn(p.clip)) after_hit(p, st);
                    break;
                }
                case Act::Down: {
                    wish = p.slide;
                    if (p.act_t > dur_fn(p.clip) + 0.8f) {
                        p.go(Act::Getup, (p.clip == "kd_right") ? "getup_front" : "getup");
                    }
                    break;
                }
                case Act::Getup: {
                    if (p.act_t > dur_fn(p.clip)) after_hit(p, st);
                    break;
                }
                case Act::Jacked: {
                    wish = p.slide;
                    if (p.act_t > dur_fn(p.clip)) {
                        if (p.brave && !m.female) {
                            p.hostile = true;
                            p.go(Act::Fight, st.run);
                        } else {
                            p.hold = 10.0f;
                            p.go(Act::Flee, st.panic);
                        }
                    }
                    break;
                }
                case Act::ReturnCar: {
                    if (p.cop_seat.has_value()) {
                        uint64_t car_id = p.cop_seat->first;
                        bool right = p.cop_seat->second;
                        Car* target_car = nullptr;
                        for (auto& c : cars.cars) {
                            if (c.id == car_id) { target_car = &c; break; }
                        }
                        if (target_car != nullptr) {
                            Vec3 cf = target_car->forward();
                            float side_sign = right ? -1.0f : 1.0f;
                            float lateral = target_car->model.half.x + 0.5f;
                            Vec3 door{
                                target_car->pos.x - cf.y * side_sign * lateral,
                                target_car->pos.y + cf.x * side_sign * lateral,
                                target_car->pos.z
                            };
                            Vec2 delta{door.x - p.walker.feet.x, door.y - p.walker.feet.y};
                            float d = std::hypot(delta.x, delta.y);
                            if (d > 1.25f) {
                                wish = Vec2{delta.x / d * 3.0f, delta.y / d * 3.0f};
                                face = std::atan2(delta.y, delta.x);
                                p.play(st.run);
                            } else if (p.hold <= 0.0f) {
                                target_car->door_angles[right ? 1 : 0] = 0.8f;
                                door_sounds.emplace_back(target_car->pos, true);
                                p.hold = 0.4f;
                                p.play(right ? "car_close_rhs" : "car_close_lhs");
                            } else {
                                p.hold -= dt;
                                if (p.hold <= 0.0f) {
                                    target_car->door_angles[right ? 1 : 0] = 0.0f;
                                    if (right) target_car->passenger = static_cast<int32_t>(p.model);
                                    else target_car->driver = static_cast<int32_t>(p.model);
                                    target_car->dynamics.occupant_damage[right ? 1 : 0] = 100.0f - p.health;
                                    door_sounds.emplace_back(target_car->pos, false);
                                    boarded_cops.push_back(i);
                                }
                            }
                        }
                    }
                    break;
                }
                default: break;
            }
        }

        p.slide.x *= std::max(0.0f, 1.0f - 3.0f * dt);
        p.slide.y *= std::max(0.0f, 1.0f - 3.0f * dt);

        bool car_near = false;
        if (pd < 18.0f) {
            for (const auto& c : cars.cars) {
                if (std::abs(c.pos.x - p.walker.feet.x) < 10.0f && std::abs(c.pos.y - p.walker.feet.y) < 10.0f) {
                    car_near = true;
                    break;
                }
            }
        }
        if (p.act == Act::Walk && car_near) {
            wish = p.car_avoid.steer(p.walker.feet, wish, cars.cars, phys, world);
        } else {
            p.car_avoid.reset();
        }

        Vec3 before = p.walker.feet;
        if (p.act == Act::Walk && pd > 10.0f && !p.hostile && p.alive()) {
            p.walker.feet.x += wish.x * dt;
            p.walker.feet.y += wish.y * dt;
            p.walker.velocity = wish;
            p.walker.grounded = true;
            Vec3 target = paths.position(p.route, true);
            p.walker.feet.z += (target.z - p.walker.feet.z) * std::min(1.0f, 6.0f * dt);
        } else {
            p.walker.step(phys, world, wish, false, dt);
        }

        for (size_t ci = 0; ci < cars.cars.size(); ++ci) {
            const auto& c = cars.cars[ci];
            Vec3 b = p.walker.feet;
            Vec3 pushed = c.push_person(b);
            if (dist2d(b, pushed) > 0.01f) {
                if (auto killed = apply_vehicle_impact(p, c.speed)) {
                    impacts.push_back(PedImpact{driving.has_value() && *driving == ci, *killed});
                    Vec3 fw = c.forward();
                    float s = std::clamp(c.speed, -25.0f, 25.0f) * 0.35f;
                    p.slide = Vec2{fw.x * s, fw.y * s};
                    p.walker.vz = std::min(5.0f, std::abs(c.speed) * 0.18f);
                    p.fear = c.pos;
                    new_blood.emplace_back(Vec3{b.x, b.y, b.z + 0.9f}, false);
                    bool odd = ((seed + i) % 2 == 0);
                    if (*killed) {
                        p.go(Act::Dying, odd ? "ko_skid_back" : "ko_spin_l");
                    } else {
                        p.go(Act::Down, odd ? "kd_left" : "kd_right");
                    }
                }
            }
            p.walker.feet = pushed;
        }

        p.moving = (dist2d(before, p.walker.feet) > dt * 0.3f);
        if (p.moving) {
            p.stuck = 0.0f;
        } else if (wish.x != 0.0f || wish.y != 0.0f) {
            p.stuck += dt;
        }

        if (face.has_value()) {
            p.heading += angle_delta(*face, p.heading) * std::min(1.0f, 8.0f * dt);
        } else if (p.moving && (p.act == Act::Walk || p.act == Act::Flee || p.act == Act::Fight || p.act == Act::Shoot)) {
            float dx = p.walker.feet.x - before.x;
            float dy = p.walker.feet.y - before.y;
            p.heading += angle_delta(std::atan2(dy, dx), p.heading) * std::min(1.0f, 6.0f * dt);
        }
    }

    if (!boarded_cops.empty()) {
        std::vector<Person> surviving;
        for (size_t i = 0; i < people.size(); ++i) {
            if (std::find(boarded_cops.begin(), boarded_cops.end(), i) == boarded_cops.end()) {
                surviving.push_back(std::move(people[i]));
            }
        }
        people = std::move(surviving);
    }

    arresting = arrest;
    player_damage += hurt;
    shots.insert(shots.end(), new_shots.begin(), new_shots.end());
    blood.insert(blood.end(), new_blood.begin(), new_blood.end());
    return impacts;
}

std::optional<bool> Population::damage(size_t i, float amount, Vec3 from, Hit hit, bool player) {
    if (i >= people.size()) return std::nullopt;
    size_t seed_val = seed + i * 7919;
    auto& p = people[i];
    if (!p.alive()) return std::nullopt;

    const auto& m = models[p.model];
    uint8_t gang = m.gang;
    bool female = m.female;
    Vec3 f = p.walker.feet;

    if (player && amount > 0.0f && gang == COP) {
        player_cop_hits++;
    }

    float mult = 1.0f;
    if (hit == Hit::Head) mult = 2.5f;
    else if (hit == Hit::Legs) mult = 0.7f;
    float final_amount = amount * mult;

    p.health = std::max(0.0f, p.health - final_amount);
    bool killed = (p.health <= 0.0f);
    p.reaction = 3.0f;
    p.hit_cd = 0.2f;

    float dx = f.x - from.x;
    float dy = f.y - from.y;
    float l = std::max(0.01f, std::hypot(dx, dy));
    Vec2 away{dx / l, dy / l};

    float rel = angle_delta(std::atan2(-dy, -dx), p.heading);
    int side = 0;
    if (std::abs(rel) < 0.8f) side = 0;
    else if (std::abs(rel) > 2.35f) side = 1;
    else if (rel > 0.0f) side = 2;
    else side = 3;

    float height = 1.15f;
    if (hit == Hit::Head) height = 1.6f;
    else if (hit == Hit::Legs || hit == Hit::Kick) height = 0.5f;
    blood.emplace_back(Vec3{f.x, f.y, f.z + height}, false);

    float push = 0.5f;
    if (hit == Hit::Blast) push = 5.0f;
    else if (hit == Hit::Punch3 || hit == Hit::Kick) push = 1.8f;
    else if (hit == Hit::Head || hit == Hit::Torso) push = 0.8f;
    p.slide = Vec2{away.x * push, away.y * push};
    p.fear = from;
    if (gang == COP) p.pursuit_goal = from;

    if (killed) {
        const char* clip_name = "ko_shot_front";
        if (hit == Hit::Head) clip_name = "ko_shot_face";
        else if (hit == Hit::Blast) clip_name = "ko_skid_back";
        else if (side == 1) clip_name = "ko_skid_front";
        else if (side == 2) clip_name = "ko_spin_r";
        else if (side == 3) clip_name = "ko_spin_l";
        else if (hit == Hit::Punch1 || hit == Hit::Punch2 || hit == Hit::Punch3 || hit == Hit::Kick) clip_name = "ko_skid_back";
        else clip_name = (seed_val % 2 == 0) ? "ko_shot_front" : "ko_shot_stom";
        p.go(Act::Dying, clip_name);
        if (hit == Hit::Blast) p.walker.vz = 4.0f;
    } else if (hit == Hit::Punch3 || hit == Hit::Blast || (hit == Hit::Kick && p.act != Act::Down)) {
        p.go(Act::Down, (side == 3) ? "kd_right" : "kd_left");
    } else if (p.act != Act::Down && p.act != Act::Getup) {
        const char* hit_clips[4] = {"hit_front", "hit_back", "hit_l", "hit_r"};
        p.go(Act::Hit, hit_clips[side]);
    }

    if (player && !killed && (gang != 0 || (p.brave && !female && (hit == Hit::Punch1 || hit == Hit::Punch2 || hit == Hit::Punch3 || hit == Hit::Kick)))) {
        p.hostile = true;
    }
    if (player && gang != 0) {
        for (size_t j = 0; j < people.size(); ++j) {
            auto& q = people[j];
            if (j == i || !q.alive() || q.hostile || models[q.model].gang != gang || dist2d(q.walker.feet, f) > 45.0f) continue;
            q.hostile = true;
            if (q.act == Act::Walk || q.act == Act::Chat || q.act == Act::Flee || q.act == Act::Cower || q.act == Act::HandsUp) {
                if (q.armed) q.go(Act::Shoot, "gang_gunstand");
                else q.go(Act::Fight, "fightidle");
            }
        }
    }

    bool melee = (hit == Hit::Punch1 || hit == Hit::Punch2 || hit == Hit::Punch3 || hit == Hit::Kick);
    alarm_except(f, melee ? 12.0f : 28.0f, !melee, i, from);
    return killed;
}

void Population::alarm(Vec3 at, float radius, bool gunfire) {
    alarm_except(at, radius, gunfire, SIZE_MAX, at);
}

void Population::alarm_except(Vec3 at, float radius, bool gunfire, size_t skip, Vec3 from) {
    for (size_t j = 0; j < people.size(); ++j) {
        auto& q = people[j];
        if (j == skip || !q.alive() || q.hostile || !(q.act == Act::Walk || q.act == Act::Chat || q.act == Act::HandsUp)) continue;
        float d = dist2d(q.walker.feet, at);
        if (d > radius) continue;
        const auto& st = models[q.model].style;
        size_t r = (seed >> (j % 23)) % 4;
        q.fear = from;
        q.hold = 10.0f + static_cast<float>(r) * 3.0f;
        if (gunfire && d < 12.0f && r == 0) {
            q.hold = 5.0f;
            q.go(Act::Cower, "cower");
        } else {
            q.go(Act::Flee, st.panic);
        }
    }
}

void Population::gunshot(const Phys& phys, const World& world, Vec3 at, bool quiet) {
    if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) return;
    if (traffic_shots.size() < 32) traffic_shots.emplace_back(at, quiet);

    for (size_t j = 0; j < people.size(); ++j) {
        auto& q = people[j];
        if (models[q.model].gang == COP) continue;
        float dx = q.walker.feet.x - at.x;
        float dy = q.walker.feet.y - at.y;
        float dz = q.walker.feet.z - at.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        float d = std::sqrt(d2);
        if (d2 > 45.0f * 45.0f || d < 0.3f) continue;
        if (quiet) {
            if (dx * std::cos(q.heading) + dy * std::sin(q.heading) <= 0.0f ||
                !visible(phys, world, q.walker.feet, at)) continue;
        }
        refresh_gunfire_fear(q, at, models[q.model].style.panic, (seed >> (j % 23)) % 4);
    }
}

void Population::aimed_at(Vec3 eye, Vec3 dir) {
    for (auto& q : people) {
        if (!q.alive()) continue;
        Vec3 c{q.walker.feet.x - eye.x, q.walker.feet.y - eye.y, q.walker.feet.z + 1.1f - eye.z};
        float t = c.x * dir.x + c.y * dir.y + c.z * dir.z;
        if (t < 1.0f || t > 25.0f) continue;
        Vec3 off{c.x - dir.x * t, c.y - dir.y * t, c.z - dir.z * t};
        if (off.x * off.x + off.y * off.y + off.z * off.z > 0.8f) continue;
        uint8_t gang = models[q.model].gang;
        if (gang != 0 && gang != 2 && gang != COP) {
            if (!q.hostile) {
                q.hostile = true;
                if (q.armed) q.go(Act::Shoot, "gang_gunstand");
                else q.go(Act::Fight, "fightidle");
            }
        } else if (gang == 0 && (q.act == Act::Walk || q.act == Act::Chat || q.act == Act::HandsUp)) {
            if (q.act == Act::HandsUp) q.act_t = 0.0f;
            else q.go(Act::HandsUp, "handsup");
        }
    }
}

std::optional<size_t> Population::melee_target(Vec3 feet, float facing) const {
    std::optional<size_t> best_idx;
    float best_val = 1e9f;

    for (size_t i = 0; i < people.size(); ++i) {
        const auto& p = people[i];
        if (!p.alive() || std::abs(p.walker.feet.z - feet.z) >= 1.2f) continue;
        float dx = p.walker.feet.x - feet.x;
        float dy = p.walker.feet.y - feet.y;
        float d = std::hypot(dx, dy);
        float a = std::abs(angle_delta(std::atan2(dy, dx), facing));
        if (d < 2.3f && (a < 1.3f || d < 1.0f)) {
            float val = d + a;
            if (val < best_val) {
                best_val = val;
                best_idx = i;
            }
        }
    }
    return best_idx;
}

int32_t Population::cop_model(int32_t vehicle) const {
    const char* want = "lapd1";
    switch (vehicle) {
        case 597: want = "sfpd1"; break;
        case 598: want = "lvpd1"; break;
        case 599: want = "csher"; break;
        case 427: want = "swat"; break;
        case 490: want = "fbi"; break;
        default: want = "lapd1"; break;
    }
    for (size_t i = 0; i < models.size(); ++i) {
        if (models[i].name == want) return static_cast<int32_t>(i);
    }
    for (size_t i = 0; i < models.size(); ++i) {
        if (models[i].gang == COP) return static_cast<int32_t>(i);
    }
    return -1;
}

bool Population::cop_exit(Car& car, size_t /*index*/, const Phys& phys, const World& world) {
    Vec3 f = car.forward();
    Vec2 left{-f.y, f.x};
    float s = car.model.half.x + 0.6f;
    int made = 0;

    for (float side : {1.0f, -1.0f}) {
        bool right = (side < 0.0f);
        if (car.dynamics.occupant_damage[right ? 1 : 0] >= 100.0f) continue;
        int32_t occupant = right ? car.passenger : car.driver;
        if (occupant < 0 || static_cast<size_t>(occupant) >= models.size()) continue;

        Vec3 feet{car.pos.x + left.x * s * side, car.pos.y + left.y * s * side, car.pos.z};
        auto z = phys.ground(world, Vec3{feet.x, feet.y, feet.z + 0.5f}, 1.2f);
        if (!z.has_value()) continue;
        feet.z = *z;

        Vec3 torso{feet.x, feet.y, feet.z + 0.9f};
        Vec3 q = phys.push_sphere(world, torso, 0.4f);
        float q_dx = q.x - torso.x, q_dy = q.y - torso.y, q_dz = q.z - torso.z;
        if (q_dx * q_dx + q_dy * q_dy + q_dz * q_dz > 0.001f) continue;

        Route r = route_near(feet);
        seed = lcg(seed);
        Person p{static_cast<size_t>(occupant), feet, r, 0, seed, COP};
        p.health = 100.0f - car.dynamics.occupant_damage[right ? 1 : 0];

        const char* getout_clip = right ? "car_getout_rhs" : "car_getout_lhs";
        const char* close_clip = right ? "car_close_rhs" : "car_close_lhs";
        auto go_it = anims.find(getout_clip);
        auto cl_it = anims.find(close_clip);
        if (go_it == anims.end() || cl_it == anims.end()) continue;

        ExitPose ep{car.id, right, duration(go_it->second), duration(cl_it->second)};
        Mat4 m = car.matrix();
        Vec3 seat = car.model.seat;
        if (right) seat.x = std::abs(seat.x);
        p.jack_origin = Vec3{
            m.m[12] + m.m[0] * seat.x + m.m[4] * seat.y + m.m[8] * seat.z,
            m.m[13] + m.m[1] * seat.x + m.m[5] * seat.y + m.m[9] * seat.z,
            m.m[14] + m.m[2] * seat.x + m.m[6] * seat.y + m.m[10] * seat.z
        };
        p.heading = car.yaw;
        p.hostile = true;
        p.go(Act::Exit, getout_clip);
        p.exit = ep;
        p.cop_seat = std::make_pair(car.id, right);

        if (right) car.passenger = -2;
        else car.driver = -2;
        door_sounds.emplace_back(car.pos, true);
        people.push_back(std::move(p));
        made++;
    }
    return made > 0;
}

bool Population::jack(const Car& car) {
    return jack_side(car, false);
}

bool Population::jack_side(const Car& car, bool right) {
    if (car.driver < 0 || static_cast<size_t>(car.driver) >= models.size()) return false;
    size_t model_idx = static_cast<size_t>(car.driver);
    Vec3 f = car.forward();
    float side_sign = right ? -1.0f : 1.0f;
    Vec2 left{-f.y * side_sign, f.x * side_sign};
    float s = car.model.half.x + 0.45f;
    Vec3 feet{car.pos.x + left.x * s, car.pos.y + left.y * s, car.pos.z};
    Route r = route_near(feet);

    Person p{model_idx, feet, r, civilian_cash(seed), seed, models[model_idx].gang};
    p.heading = car.yaw;
    p.slide = Vec2{left.x * 0.8f, left.y * 0.8f};
    p.fear = car.pos;
    p.go(Act::Jacked, right ? "car_jackedrhs" : "car_jackedlhs");

    if (!car.bike) {
        Mat4 m = car.matrix();
        Vec3 seat = car.model.seat;
        p.jack_origin = Vec3{
            m.m[12] + m.m[0] * seat.x + m.m[4] * seat.y + m.m[8] * seat.z,
            m.m[13] + m.m[1] * seat.x + m.m[5] * seat.y + m.m[9] * seat.z,
            m.m[14] + m.m[2] * seat.x + m.m[6] * seat.y + m.m[10] * seat.z
        };
    }
    p.health = std::max(0.0f, 100.0f - car.dynamics.occupant_damage[0]);
    if (!p.alive()) {
        p.jack_origin = std::nullopt;
        p.go(Act::Dying, "ko_shot_front");
    }
    people.push_back(std::move(p));
    return true;
}

void Population::render(const Vec3& eye, float light, uint32_t gun_dl) const {
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glMatrixMode(GL_MODELVIEW);

    Vec3 fwd{0.0f, 1.0f, 0.0f};
    bool has_fwd = false;
    if (view.has_value()) {
        fwd = view->second;
        has_fwd = true;
    }

    for (const auto& person : people) {
        float d = dist2d(person.walker.feet, eye);
        if (d > 120.0f) continue;
        if (has_fwd && d > 3.0f) {
            float dx = person.walker.feet.x - eye.x;
            float dy = person.walker.feet.y - eye.y;
            float dz = person.walker.feet.z - eye.z;
            if (dx * fwd.x + dy * fwd.y + dz * fwd.z < -2.0f) continue;
        }

        size_t m_idx = person.model;
        auto sw_it = visual_swaps.find(m_idx);
        if (sw_it != visual_swaps.end()) m_idx = sw_it->second;
        if (m_idx >= models.size()) continue;
        const auto& model = models[m_idx];

        Vec3 feet = (person.act == Act::Jacked || person.act == Act::Exit) && person.jack_origin.has_value()
            ? *person.jack_origin : person.walker.feet;

        // FAST PATH: Any pedestrian beyond 10m, or chatting, or idle uses precompiled static display list
        if (model.stand_list != 0 && (d > 10.0f || person.act == Act::Chat || !person.moving)) {
            glPushMatrix();
            glTranslatef(feet.x, feet.y, feet.z + model.lift);
            glRotatef(person.heading * (180.0f / std::numbers::pi_v<float>) - 90.0f, 0.0f, 0.0f, 1.0f);
            glCallList(model.stand_list);
            glPopMatrix();
            continue;
        }

        // FAST PATH: Walking pedestrian using precompiled walk cycle display list
        if (person.act == Act::Walk && person.moving && model.walk_lists[0] != 0) {
            auto walk_it = anims.find(person.clip);
            float dur = (walk_it != anims.end()) ? duration(walk_it->second) : 1.0f;
            float t_norm = (dur > 0.0f) ? std::fmod(person.clip_t, dur) / dur : 0.0f;
            size_t frame_idx = static_cast<size_t>(t_norm * static_cast<float>(model.walk_lists.size())) % model.walk_lists.size();
            uint32_t wdl = model.walk_lists[frame_idx];
            if (wdl != 0) {
                glPushMatrix();
                glTranslatef(feet.x, feet.y, feet.z + model.lift);
                glRotatef(person.heading * (180.0f / std::numbers::pi_v<float>) - 90.0f, 0.0f, 0.0f, 1.0f);
                glCallList(wdl);
                glPopMatrix();
                continue;
            }
        }

        bool chatting = (person.clip == "idle_chat");
        bool cop_aim = (models[person.model].gang == COP && person.act == Act::Shoot && anims.contains("cop_aim"));
        bool cop_standing = (cop_aim && person.clip == "gang_gunstand");

        auto base = anim_at((chatting || cop_standing) ? model.style.idle : person.clip, person.clip_t);
        const Animation* layer_anim = nullptr;
        if (cop_aim) {
            auto it = anims.find("cop_aim");
            if (it != anims.end()) layer_anim = &it->second;
        } else if (chatting) {
            auto it = anims.find("idle_chat");
            if (it != anims.end()) layer_anim = &it->second;
        } else if (!person.moving && person.hang >= 2 && person.act == Act::Walk && !hang_clips.empty()) {
            layer_anim = &hang_clips[(person.hang - 2) % hang_clips.size()];
        }

        std::optional<std::pair<const Animation*, float>> layer = std::nullopt;
        if (layer_anim != nullptr) {
            float t_layer = (cop_aim ? 0.2f : (chatting ? 0.2f : std::fmod(person.t, duration(*layer_anim))));
            layer = std::make_pair(layer_anim, t_layer);
        }

        std::optional<AimRotation> aim = std::nullopt;
        if (cop_aim) {
            aim = aim_rotation(model.ped, base, layer, person.aim_pitch, person.aim_yaw);
        }

        bool far_lod = person.alive() && !model.stand.empty() &&
                       (person.act == Act::Walk || person.act == Act::Chat) &&
                       d > 35.0f;

        std::vector<Vec3> vertices;
        if (far_lod) {
            vertices = model.stand;
        } else if (cop_aim) {
            vertices = model.ped.pose_aim(base, layer, aim);
        } else if (base.has_value() && layer.has_value()) {
            vertices = model.ped.pose_layered(*base->first, base->second, *layer->first, layer->second);
        } else if (base.has_value()) {
            vertices = model.ped.pose(*base->first, base->second);
        } else {
            vertices = model.ped.bind_pose();
        }

        float n = static_cast<float>(std::max(1ull, vertices.size()));
        bool jacking = (person.act == Act::Jacked || person.act == Act::Exit) && person.jack_origin.has_value();

        Vec2 offset{0.0f, 0.0f};
        if (jacking) {
            if (base.has_value()) offset = jack_pose_offset(*base->first);
        } else {
            float sx = 0.0f, sy = 0.0f;
            for (const auto& v : vertices) { sx += v.x; sy += v.y; }
            offset = Vec2{sx / n - model.bind_xy.x, sy / n - model.bind_xy.y};
        }

        feet = jacking ? *person.jack_origin : person.walker.feet;
        float lift = jacking ? std::max(0.0f, person.walker.feet.z - feet.z + pose_lift(vertices)) : pose_lift(vertices);

        glPushMatrix();
        glTranslatef(feet.x, feet.y, feet.z + lift);
        glRotatef(person.heading * (180.0f / std::numbers::pi_v<float>) - 90.0f, 0.0f, 0.0f, 1.0f);
        ped_mesh_draw(model, vertices, offset, light);

        if (gun_dl != 0 && person.alive() && person.act == Act::Shoot) {
            auto h = model.ped.bone_matrix(24, base, layer, aim);
            if (h.has_value()) {
                Mat4 mat = *h;
                mat.m[12] -= offset.x;
                mat.m[13] -= offset.y;
                glPushMatrix();
                glMultMatrixf(mat.data());
                glCallList(gun_dl);
                glPopMatrix();
                glEnable(GL_TEXTURE_2D);
            }
        }
        glPopMatrix();
    }
}

void Population::render_drivers(const std::vector<Car>& cars, std::optional<size_t> skip, const Vec3& eye, float light) const {
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glMatrixMode(GL_MODELVIEW);

    Vec3 fwd{0.0f, 1.0f, 0.0f};
    bool has_fwd = false;
    if (view.has_value()) {
        fwd = view->second;
        has_fwd = true;
    }

    for (size_t i = 0; i < cars.size(); ++i) {
        if (skip.has_value() && *skip == i) continue;
        const auto& c = cars[i];
        float d = dist2d(c.pos, eye);
        if (c.health <= 0.0f || d > 65.0f) continue;
        if (has_fwd && d > 4.0f) {
            float dx = c.pos.x - eye.x;
            float dy = c.pos.y - eye.y;
            float dz = c.pos.z - eye.z;
            if (dx * fwd.x + dy * fwd.y + dz * fwd.z < -3.0f) continue;
        }

        std::array<std::pair<bool, int32_t>, 2> seats = {
            std::make_pair(false, c.driver),
            std::make_pair(true, c.passenger)
        };

        for (const auto& [right, occupant] : seats) {
            if (right && c.bike) continue;
            if (occupant < 0) continue;
            size_t m_idx = static_cast<size_t>(occupant);
            auto sw_it = visual_swaps.find(m_idx);
            if (sw_it != visual_swaps.end()) m_idx = sw_it->second;
            if (m_idx >= models.size()) continue;
            const auto& model = models[m_idx];

            uint32_t dl = c.bike ? model.ride_list : model.sit_list;
            if (dl != 0) {
                Mat4 m = c.matrix();
                Vec3 s = c.model.seat;
                if (right) s.x = std::abs(s.x);
                glPushMatrix();
                glMultMatrixf(m.data());
                glTranslatef(s.x, s.y, s.z);
                glCallList(dl);
                glPopMatrix();
                continue;
            }
        }
    }
}

}
