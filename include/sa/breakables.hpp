#pragma once
#include "math.hpp"
#include "world.hpp"
#include "col.hpp"
#include "phys.hpp"
#include "stream.hpp"
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <string_view>

namespace sa {

class Car;

struct Obj {
    float mass = 0.0f;
    float uproot = 0.0f;
    int32_t effect = 0;
    bool operator==(const Obj&) const = default;
};

std::unordered_map<std::string, Obj> parse_object_dat(std::string_view text);
float break_speed(const Obj& o);
bool smashes(const Obj& o);

bool body_contact(const ColModel& col, const Mat4& object, const Mat4& body, Vec3 center, Vec3 half);

struct Debris {
    size_t inst = 0;
    size_t def = 0;
    Vec2 dir;
    float speed = 0.0f;
    float t = 0.0f;
    bool smash = false;
    bool permanent = false;
};

class Breakables {
public:
    std::vector<std::optional<Obj>> by_def;
    std::vector<std::optional<size_t>> by_col;
    std::vector<size_t> insts;
    std::vector<Debris> debris;
    size_t broken = 0;

    static Breakables load(const World& world, const Phys& phys);
    float hit(World& world, const Phys& phys, const Car& car, float dt);
    void update(World& world, Vec3 player, float dt);
    void draw(const World& world, const Streamer& streamer, float ambient) const;
};

}
