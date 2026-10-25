#pragma once
#include "math.hpp"
#include <vector>
#include <deque>
#include <cstdint>

namespace sa {

struct SkidPoint {
    Vec3 p1;
    Vec3 p2;
    float alpha = 1.0f;
    float life = 0.0f;
    float max_life = 25.0f;
};

struct SkidRibbon {
    std::deque<SkidPoint> points;
    bool active = false;
    Vec3 last_pos{0.0f, 0.0f, 0.0f};
};

struct SmokeParticle {
    Vec3 pos;
    Vec3 vel;
    float size = 0.35f;
    float growth = 1.6f;
    float alpha = 1.0f;
    float max_alpha = 0.65f;
    float life = 0.0f;
    float max_life = 1.6f;
    float rot = 0.0f;
    float rot_speed = 0.0f;
};

class TireFxSystem {
public:
    static constexpr size_t MAX_SKID_POINTS = 3000;
    static constexpr size_t MAX_PARTICLES = 400;

    std::vector<SkidRibbon> ribbons;
    std::vector<SmokeParticle> particles;

    TireFxSystem();

    void add_wheel_sample(
        uint64_t track_id,
        const Vec3& contact_pt,
        const Vec3& ground_normal,
        const Vec3& wheel_right,
        float half_width,
        float slip,
        float speed,
        float dt
    );

    void update(float dt);
    void render(const Vec3& cam_pos, const Vec3& ambient_light = Vec3{1.0f, 1.0f, 1.0f}) const;
    void clear();

    size_t active_skid_points() const;
    size_t active_particles() const;

private:
    float m_emit_timer = 0.0f;
    std::vector<float> m_wheel_timers;
    uint32_t m_rand_seed = 1337;
    float random_f32();
};

}
