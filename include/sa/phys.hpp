#pragma once
#include "math.hpp"
#include "col.hpp"
#include "surface.hpp"
#include "world.hpp"
#include <vector>
#include <unordered_map>
#include <optional>
#include <cstdint>

namespace sa {

struct GroundHit {
    float height = 0.0f;
    Vec3 normal;
    uint8_t material = 0;
};

struct GroundFaces {
    std::unordered_map<uint64_t, std::vector<size_t>> cells;
    std::vector<size_t> large;

    static GroundFaces build(const ColModel& c);
    std::vector<size_t> candidates(const ColModel& c, Vec3 o, Vec3 d) const;
};

class Phys {
public:
    std::vector<ColModel> cols;
    int32_t area = 0;
    Surfaces surfaces;
    float wetness = 0.0f;
    std::vector<std::optional<uint32_t>> def_col;
    std::unordered_map<uint64_t, std::vector<size_t>> grid;
    std::vector<size_t> large;
    std::vector<GroundFaces> ground_faces;

    static Phys load(World& world);

    std::pair<size_t, size_t> coverage(const World& world) const;
    std::optional<float> ground(const World& world, Vec3 top, float len) const;
    std::optional<GroundHit> ground_contact(const World& world, Vec3 top, float len) const;
    Vec3 push_sphere(const World& world, Vec3 p, float r) const;
    float camera_distance(const World& world, Vec3 pivot, Vec3 direction, float wanted) const;
    std::optional<float> raycast(const World& world, Vec3 o, Vec3 d, float len) const;

    std::vector<std::pair<const Mat4*, const ColModel*>> body_candidates(const World& world, Vec3 p, float r) const;
    static Vec3 push_sphere_candidates(const std::vector<std::pair<const Mat4*, const ColModel*>>& models, Vec3 p, float r);

private:
    std::vector<size_t> query_instances(Vec3 p, float r) const;
};

inline float fall_damage(float drop_metres) {
    if (!std::isfinite(drop_metres)) return 0.0f;
    return std::min(100.0f, std::max(0.0f, drop_metres - 6.0f) * 6.0f);
}

class Walker {
public:
    static constexpr float STEP = 0.45f;
    static constexpr float RADIUS = 0.4f;

    Vec3 feet;
    float vz = 0.0f;
    bool grounded = false;
    bool crouched = false;
    bool swimming = false;
    Vec2 velocity{0.0f, 0.0f};
    float fall_peak = 0.0f;
    float pending_fall = 0.0f;

    explicit Walker(Vec3 feet_pos = Vec3{0.0f, 0.0f, 0.0f});

    float take_fall_height();
    void step(const Phys& phys, const World& world, Vec2 wish, bool jump, float dt);
    void swim_depth(const Phys& phys, const World& world, Vec2 wish, float surface, float vertical, float dt);

private:
    void substep(const Phys& phys, const World& world, Vec2 wish, bool jump, float dt);
};

}
