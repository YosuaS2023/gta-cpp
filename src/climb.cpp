#include "sa/climb.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace sa {

static inline float dist(const Vec3& a, const Vec3& b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static inline bool clear(const Phys& phys, const World& world, Vec3 p) {
    const float heights[3] = {0.33f, 0.90f, 1.50f};
    for (float h : heights) {
        Vec3 q{p.x, p.y, p.z + h};
        Vec3 pushed = phys.push_sphere(world, q, 0.28f);
        if (dist(q, pushed) >= 0.003f) return false;
    }
    return true;
}

static inline bool sweep(const Phys& phys, const World& world, Vec3 a, Vec3 b) {
    float d = dist(a, b);
    size_t steps = static_cast<size_t>(std::max(1.0f, std::ceil(d / 0.04f)));
    for (size_t n = 0; n <= steps; ++n) {
        float t = static_cast<float>(n) / static_cast<float>(steps);
        Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        if (!clear(phys, world, p)) return false;
    }
    return true;
}

struct Probe { float y; float z; float r; };

static const Probe STAND_PROBES[] = {
    {0.6f, 1.75f, 0.35f},
    {0.6f, 1.30f, 0.35f},
    {0.6f, 0.85f, 0.35f},
    {0.3f, 0.65f, 0.35f},
    {0.0f, 0.50f, 0.35f},
    {0.0f, 0.10f, 0.35f},
    {0.0f, -0.30f, 0.35f}
};

static const Probe VAULT_PROBES[] = {
    {1.10f, -0.20f, 0.30f},
    {1.10f, 0.20f, 0.30f},
    {1.10f, 0.60f, 0.30f},
    {0.70f, 0.60f, 0.30f},
    {0.35f, 0.60f, 0.30f},
    {0.00f, 0.60f, 0.30f}
};

template <size_t N>
static inline bool probes_clear(const Phys& phys, const World& world, Vec3 origin, Vec2 f, const Probe (&probes)[N]) {
    for (size_t i = 0; i < N; ++i) {
        Vec3 p{origin.x + f.x * probes[i].y, origin.y + f.y * probes[i].y, origin.z + probes[i].z};
        Vec3 pushed = phys.push_sphere(world, p, probes[i].r);
        if (dist(p, pushed) >= 0.003f) return false;
    }
    return true;
}

std::optional<Climb> Climb::detect(const Phys& phys, const World& world, Vec3 start, float heading, float rise, float over) {
    if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) ||
        !std::isfinite(heading) || !std::isfinite(rise) || !std::isfinite(over) ||
        rise < 0.1f || over < 0.1f) {
        return std::nullopt;
    }

    Vec2 f{std::cos(heading), std::sin(heading)};
    Vec2 side{-f.y, f.x};

    auto d_opt = phys.raycast(world, Vec3{start.x, start.y, start.z + 0.5f}, Vec3{f.x, f.y, 0.0f}, 1.05f);
    if (!d_opt) return std::nullopt;
    float d = *d_opt;
    if (d < 0.32f) return std::nullopt;

    Vec3 end{start.x + f.x * (d + 0.6f), start.y + f.y * (d + 0.6f), start.z};
    auto top_opt = phys.ground_contact(world, Vec3{end.x, end.y, start.z + 2.25f}, 2.0f);
    if (!top_opt) return std::nullopt;
    const auto& top = *top_opt;
    float height_diff = top.height - start.z;
    if (top.normal.z < 0.95f || height_diff < 0.65f || height_diff > 2.05f) return std::nullopt;

    auto near_top_opt = phys.raycast(world, Vec3{start.x, start.y, top.height - 0.08f}, Vec3{f.x, f.y, 0.0f}, 1.05f);
    if (!near_top_opt) return std::nullopt;
    float near_top_d = *near_top_opt;
    if (std::abs(near_top_d - d) > 0.12f) return std::nullopt;

    end.z = top.height;
    const float offsets[2] = {-0.25f, 0.25f};
    for (float offset : offsets) {
        Vec3 p{end.x + side.x * offset, end.y + side.y * offset, top.height + 0.2f};
        auto g_opt = phys.ground_contact(world, p, 0.4f);
        if (!g_opt || g_opt->normal.z <= 0.95f || std::abs(g_opt->height - top.height) >= 0.05f) {
            return std::nullopt;
        }
    }

    Vec3 raised{start.x, start.y, top.height + 0.04f};
    if (!sweep(phys, world, start, raised) || !sweep(phys, world, raised, end)) {
        return std::nullopt;
    }

    Climb c;
    c.start = start;
    c.raised = raised;
    c.end = end;
    c.heading = heading;
    c.time = 0.0f;
    c.rise = rise;
    c.over = over;
    c.native = std::nullopt;
    return c;
}

std::optional<Climb> Climb::detect_native(const Phys& phys, const World& world, Vec3 start, float heading, const Cj& cj) {
    if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) || !std::isfinite(heading)) {
        return std::nullopt;
    }

    Vec2 f{std::cos(heading), std::sin(heading)};
    float lift = cj.lift_height();

    auto d_opt = phys.raycast(world, Vec3{start.x, start.y, start.z + 0.85f}, Vec3{f.x, f.y, 0.0f}, 1.9f);
    if (!d_opt) return std::nullopt;
    float d = *d_opt;

    auto top_opt = phys.ground_contact(world, Vec3{start.x + f.x * (d + 0.04f), start.y + f.y * (d + 0.04f), start.z + lift + 1.4f}, lift + 1.4f);
    if (!top_opt) return std::nullopt;
    const auto& top = *top_opt;
    if (top.normal.z < 0.95f || (top.height - start.z) < 0.65f) return std::nullopt;

    auto edge_opt = phys.raycast(world, Vec3{start.x, start.y, top.height - 0.08f}, Vec3{f.x, f.y, 0.0f}, 1.9f);
    if (!edge_opt) return std::nullopt;
    float edge = *edge_opt;
    if (std::abs(edge - d) > 0.12f) return std::nullopt;

    Vec3 origin{start.x + f.x * (edge - 0.4f), start.y + f.y * (edge - 0.4f), top.height};
    if (!probes_clear(phys, world, origin, f, STAND_PROBES)) return std::nullopt;

    Vec3 anchor{origin.x, origin.y, origin.z - lift};
    if (!sweep(phys, world, start, anchor)) return std::nullopt;

    if (probes_clear(phys, world, origin, f, VAULT_PROBES)) return std::nullopt;

    const char* key = "ledge_stand";
    auto dur_opt = cj.car_clip_duration(key);
    if (!dur_opt) return std::nullopt;
    float duration = *dur_opt;

    auto track_opt = cj.climb_collision_track(key);
    if (!track_opt) return std::nullopt;

    NativeStand v;
    v.anchor = anchor;
    v.last = start;
    v.lift = lift;
    v.time = 0.0f;
    v.duration = duration;
    v.aligned = false;
    v.align_time = 0.0f;
    v.key = key;
    v.done = false;
    v.body = std::move(*track_opt);

    Vec3 finish_pt = v.finish(heading);
    if (!clear(phys, world, finish_pt) || !phys.ground(world, Vec3{finish_pt.x, finish_pt.y, finish_pt.z + 0.3f}, 3.3f)) {
        return std::nullopt;
    }

    Climb c;
    c.start = start;
    c.raised = anchor;
    c.end = finish_pt;
    c.heading = heading;
    c.time = 0.0f;
    c.rise = 0.0f;
    c.over = duration;
    c.native = std::move(v);
    return c;
}

Vec3 Climb::position() const {
    Vec3 a, b;
    float t = 0.0f;
    if (time < rise) {
        a = start;
        b = raised;
        t = (rise > 0.0f) ? (time / rise) : 1.0f;
    } else {
        a = raised;
        b = end;
        t = (over > 0.0f) ? ((time - rise) / over) : 1.0f;
    }
    t = std::clamp(t, 0.0f, 1.0f);
    t = t * t * (3.0f - 2.0f * t);
    return Vec3{
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t
    };
}

std::pair<std::string_view, float> Climb::pose() const {
    if (native.has_value()) {
        const auto& v = *native;
        if (v.done) return {"ledge_finish", 0.0f};
        if (v.aligned) return {v.key, v.time};
        return {"ledge_stand", 0.0f};
    }
    if (time < rise) {
        return {"climb_pull", time};
    } else {
        return {"climb_stand", std::min(time - rise, over)};
    }
}

bool Climb::step(const Phys& phys, const World& world, Walker& w, float dt) {
    if (native.has_value()) {
        return native->step(phys, world, w, dt, heading);
    }
    if (dist(w.feet, position()) > 0.2f || w.swimming) return true;
    if (!std::isfinite(dt) || dt <= 0.0f) return false;

    time = std::min(time + std::min(dt, 0.05f), rise + over);
    Vec3 next = position();
    if (!sweep(phys, world, w.feet, next)) {
        w.grounded = false;
        return true;
    }
    w.feet = next;
    w.velocity = Vec2{0.0f, 0.0f};
    w.vz = 0.0f;
    w.crouched = false;
    w.grounded = (time >= rise + over);
    return w.grounded;
}

Vec3 NativeStand::finish(float heading) const {
    float d = 0.55f;
    return Vec3{anchor.x + std::cos(heading) * d, anchor.y + std::sin(heading) * d, anchor.z + 1.0f};
}

bool NativeStand::step(const Phys& phys, const World& world, Walker& w, float dt, float heading) {
    if (w.swimming || dist(w.feet, last) > 0.2f) return true;
    if (!std::isfinite(dt) || dt <= 0.0f) return false;

    float sub_dt = std::min(dt, 0.05f);
    Vec2 f{std::cos(heading), std::sin(heading)};
    Vec3 origin{anchor.x, anchor.y, anchor.z + lift};
    if (!probes_clear(phys, world, origin, f, STAND_PROBES)) {
        w.grounded = false;
        return true;
    }

    Vec3 next;
    if (!aligned) {
        align_time += sub_dt;
        if (align_time > 1.0f) {
            w.grounded = false;
            return true;
        }
        float length = dist(w.feet, anchor);
        float amount = 0.0f;
        if (length < 0.316f) {
            amount = std::min(length, 10.0f * sub_dt);
        } else {
            amount = std::min(length * (1.0f - std::pow(0.75f, sub_dt * 50.0f)), 10.0f * sub_dt);
        }
        float inv_len = 1.0f / std::max(length, 1e-6f);
        next = Vec3{
            w.feet.x + (anchor.x - w.feet.x) * amount * inv_len,
            w.feet.y + (anchor.y - w.feet.y) * amount * inv_len,
            w.feet.z + (anchor.z - w.feet.z) * amount * inv_len
        };
        if (!sweep(phys, world, w.feet, next)) {
            w.grounded = false;
            return true;
        }
        if (dist(next, anchor) < 0.001f) {
            aligned = true;
        }
    } else {
        float new_time = std::min(time + sub_dt, duration);
        for (int i = 1; i <= 4; ++i) {
            float t_val = time + (new_time - time) * static_cast<float>(i) / 4.0f;
            float index = std::min((t_val / duration) * 120.0f, 119.999f);
            size_t lo = static_cast<size_t>(std::floor(index));
            float frac = index - static_cast<float>(lo);

            const std::pair<int, float> joints[2] = {{0, 0.25f}, {1, 0.20f}};
            for (const auto& [joint, r] : joints) {
                const auto& b0 = body[lo].second[joint];
                const auto& b1 = body[lo + 1].second[joint];
                Vec3 p{
                    b0.x * (1.0f - frac) + b1.x * frac,
                    b0.y * (1.0f - frac) + b1.y * frac,
                    b0.z * (1.0f - frac) + b1.z * frac
                };
                Vec3 q{
                    origin.x + f.x * p.y + f.y * p.x,
                    origin.y + f.y * p.y - f.x * p.x,
                    origin.z + p.z
                };
                if (dist(q, phys.push_sphere(world, q, r)) > 0.003f) {
                    w.grounded = false;
                    return true;
                }
            }
        }
        time = new_time;
        next = anchor;
    }

    w.feet = next;
    last = next;
    w.velocity = Vec2{0.0f, 0.0f};
    w.vz = 0.0f;
    w.crouched = false;
    w.grounded = false;

    if (time >= duration) {
        Vec3 finish_pt = finish(heading);
        if (!clear(phys, world, finish_pt)) return true;
        w.feet = finish_pt;
        last = finish_pt;
        done = true;
        w.velocity = f;
        w.vz = -0.5f;
        w.grounded = true;
        return true;
    }
    return false;
}

}
