#include "sa/breakables.hpp"
#include "sa/car.hpp"
#include "sa/dat.hpp"
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <limits>
#include <cctype>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#endif

namespace sa {

static std::string to_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

std::unordered_map<std::string, Obj> parse_object_dat(std::string_view text) {
    std::unordered_map<std::string, Obj> out;
    size_t line_start = 0;
    while (line_start < text.size()) {
        size_t line_end = text.find('\n', line_start);
        if (line_end == std::string_view::npos) line_end = text.size();
        std::string_view line = text.substr(line_start, line_end - line_start);
        line_start = line_end + 1;

        size_t comment_pos = line.find(';');
        if (comment_pos != std::string_view::npos) {
            line = line.substr(0, comment_pos);
        }

        std::vector<std::string> tokens;
        size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ',' || static_cast<unsigned char>(line[i]) <= ' ')) {
                i++;
            }
            if (i >= line.size()) break;
            size_t token_start = i;
            while (i < line.size() && line[i] != ',' && static_cast<unsigned char>(line[i]) > ' ') {
                i++;
            }
            tokens.emplace_back(line.substr(token_start, i - token_start));
        }

        if (tokens.size() < 9) continue;
        try {
            float mass = std::stof(tokens[1]);
            float uproot = std::stof(tokens[6]);
            int32_t effect = static_cast<int32_t>(std::stof(tokens[8]));
            std::string name = to_lower(tokens[0]);
            out[name] = Obj{mass, uproot, effect};
        } catch (...) {
            continue;
        }
    }
    return out;
}

float break_speed(const Obj& o) {
    if (o.uproot <= 0.0f) {
        return 1.5f;
    } else {
        return std::min(3.0f + o.uproot / 50.0f, 14.0f);
    }
}

bool smashes(const Obj& o) {
    return (o.effect == 20 || o.effect == 21) || (o.uproot <= 0.0f && o.mass < 100.0f);
}

static inline float dot_v3(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline Vec3 sub_v3(const Vec3& a, const Vec3& b) {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

static inline Vec3 cross_v3(const Vec3& a, const Vec3& b) {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

static inline Vec3 transform_point(const Mat4& m, const Vec3& p) {
    return Vec3{
        m.m[12] + m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z,
        m.m[13] + m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z,
        m.m[14] + m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z
    };
}

static const Vec3 AXES[3] = {
    {1.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f},
    {0.0f, 0.0f, 1.0f}
};

static inline bool separated(const Vec3* points, size_t count, const Vec3& axis, const Vec3& half) {
    float radius = std::abs(axis.x) * half.x + std::abs(axis.y) * half.y + std::abs(axis.z) * half.z;
    float lo = std::numeric_limits<float>::infinity();
    float hi = -std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < count; ++i) {
        float d = dot_v3(points[i], axis);
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    return lo > radius || hi < -radius;
}

static inline bool triangle_box(const std::array<Vec3, 3>& points, const Vec3& half) {
    std::array<Vec3, 3> edges = {
        sub_v3(points[1], points[0]),
        sub_v3(points[2], points[1]),
        sub_v3(points[0], points[2])
    };
    for (const auto& a : AXES) {
        if (separated(points.data(), 3, a, half)) return false;
    }
    if (separated(points.data(), 3, cross_v3(edges[0], edges[1]), half)) return false;
    for (const auto& e : edges) {
        for (const auto& a : AXES) {
            if (separated(points.data(), 3, cross_v3(e, a), half)) return false;
        }
    }
    return true;
}

bool body_contact(const ColModel& col, const Mat4& object, const Mat4& body, Vec3 center, Vec3 half) {
    auto local = [&](const Vec3& p) -> Vec3 {
        Vec3 world_pt = transform_point(object, p);
        Vec3 d = sub_v3(world_pt, Vec3{body.m[12], body.m[13], body.m[14]});
        return Vec3{
            dot_v3(d, Vec3{body.m[0], body.m[1], body.m[2]}) - center.x,
            dot_v3(d, Vec3{body.m[4], body.m[5], body.m[6]}) - center.y,
            dot_v3(d, Vec3{body.m[8], body.m[9], body.m[10]}) - center.z
        };
    };

    for (const auto& s : col.spheres) {
        Vec3 p = local(s.center);
        float dx = std::max(std::abs(p.x) - half.x, 0.0f);
        float dy = std::max(std::abs(p.y) - half.y, 0.0f);
        float dz = std::max(std::abs(p.z) - half.z, 0.0f);
        float distance_sq = dx * dx + dy * dy + dz * dz;
        if (distance_sq <= s.radius * s.radius) return true;
    }

    for (const auto& b : col.boxes) {
        std::array<Vec3, 8> points;
        for (int i = 0; i < 8; ++i) {
            Vec3 corner{
                (i & 1) ? b.max.x : b.min.x,
                (i & 2) ? b.max.y : b.min.y,
                (i & 4) ? b.max.z : b.min.z
            };
            points[i] = local(corner);
        }
        std::array<Vec3, 3> axes = {
            sub_v3(points[1], points[0]),
            sub_v3(points[2], points[0]),
            sub_v3(points[4], points[0])
        };

        bool has_sep = false;
        for (const auto& a : AXES) {
            if (separated(points.data(), 8, a, half)) { has_sep = true; break; }
        }
        if (!has_sep) {
            for (const auto& a : axes) {
                if (separated(points.data(), 8, a, half)) { has_sep = true; break; }
            }
        }
        if (!has_sep) {
            for (const auto& e : axes) {
                for (const auto& a : AXES) {
                    if (separated(points.data(), 8, cross_v3(e, a), half)) {
                        has_sep = true;
                        break;
                    }
                }
                if (has_sep) break;
            }
        }
        if (!has_sep) return true;
    }

    for (const auto& face : col.faces) {
        if (face.indices[0] < col.vertices.size() &&
            face.indices[1] < col.vertices.size() &&
            face.indices[2] < col.vertices.size()) {
            std::array<Vec3, 3> tri = {
                local(col.vertices[face.indices[0]]),
                local(col.vertices[face.indices[1]]),
                local(col.vertices[face.indices[2]])
            };
            if (triangle_box(tri, half)) return true;
        }
    }
    return false;
}

Breakables Breakables::load(const World& world, const Phys& phys) {
    std::unordered_map<std::string, Obj> objs;
    auto dat_path = resolve_path(world.root, "data/object.dat");
    if (dat_path && std::filesystem::exists(*dat_path)) {
        std::ifstream file(*dat_path, std::ios::binary);
        if (file.is_open()) {
            std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            objs = parse_object_dat(content);
        }
    }

    std::vector<std::optional<Obj>> by_def(world.defs.size());
    for (size_t i = 0; i < world.defs.size(); ++i) {
        auto it = objs.find(to_lower(world.defs[i].model));
        if (it != objs.end()) {
            by_def[i] = it->second;
        }
    }

    std::vector<std::optional<size_t>> by_col(world.defs.size());
    for (size_t i = 0; i < world.defs.size(); ++i) {
        if (i < phys.def_col.size() && phys.def_col[i].has_value()) {
            by_col[i] = static_cast<size_t>(*phys.def_col[i]);
        } else {
            std::string lower_m = to_lower(world.defs[i].model);
            for (size_t c = 0; c < phys.cols.size(); ++c) {
                if (to_lower(phys.cols[c].name) == lower_m) {
                    by_col[i] = c;
                    break;
                }
            }
        }
    }

    std::vector<size_t> insts;
    for (size_t i = 0; i < world.insts.size(); ++i) {
        const auto& inst = world.insts[i];
        if (!inst.skip && !inst.is_lod && inst.def < by_def.size() && by_def[inst.def].has_value()) {
            insts.push_back(i);
        }
    }

    std::cout << "breakables: " << objs.size() << " object.dat entries, " << insts.size() << " placed in the map\n";
    return Breakables{
        .by_def = std::move(by_def),
        .by_col = std::move(by_col),
        .insts = std::move(insts),
        .debris = {},
        .broken = 0
    };
}

float Breakables::hit(World& world, const Phys& phys, const Car& car, float dt) {
    float factor = 1.0f;
    if (!std::isfinite(dt) || dt <= 0.0f) return factor;

    Vec3 f = car.forward();
    Vec2 left{-f.y, f.x};
    Vec3 v{
        f.x * car.speed + left.x * car.lateral_speed,
        f.y * car.speed + left.y * car.lateral_speed,
        car.vertical_speed
    };
    float speed = std::sqrt(dot_v3(v, v));
    if (speed < 1.0f) return factor;

    Vec2 dir{v.x / speed, v.y / speed};
    Mat4 body = car.matrix();
    Vec3 half = car.model.body_half;
    Vec3 center = car.model.center;
    float distance = speed * dt;
    size_t samples = static_cast<size_t>(std::clamp(std::ceil(distance / 0.03f), 1.0f, 32.0f));
    float bound = std::sqrt(dot_v3(half, half)) + distance;
    Vec3 at = transform_point(body, center);

    for (size_t i : insts) {
        if (i >= world.insts.size()) continue;
        auto& inst = world.insts[i];
        if (inst.skip || (inst.area != phys.area && inst.area != -1)) continue;
        if (inst.def >= by_col.size() || !by_col[inst.def].has_value()) continue;
        size_t ci = *by_col[inst.def];
        if (ci >= phys.cols.size()) continue;
        const auto& col = phys.cols[ci];

        Vec3 col_center_world = transform_point(inst.mat, col.bounds.center);
        Vec3 delta = sub_v3(col_center_world, at);
        float r_sum = bound + col.bounds.radius;
        if (dot_v3(delta, delta) > r_sum * r_sum) continue;

        if (inst.def >= by_def.size() || !by_def[inst.def].has_value()) continue;
        const Obj& o = *by_def[inst.def];
        if (speed < break_speed(o)) continue;

        bool contact = false;
        for (size_t s = 0; s <= samples; ++s) {
            Mat4 moved = body;
            float time = dt * static_cast<float>(s) / static_cast<float>(samples);
            moved.m[12] += v.x * time;
            moved.m[13] += v.y * time;
            moved.m[14] += v.z * time;
            if (body_contact(col, inst.mat, moved, center, half)) {
                contact = true;
                break;
            }
        }
        if (!contact) continue;

        float car_mass = car.handling.mass;
        factor *= std::clamp(car_mass / (car_mass + o.mass * 0.6f), 0.4f, 1.0f);
        inst.skip = true;
        broken++;
        debris.push_back(Debris{
            .inst = i,
            .def = inst.def,
            .dir = dir,
            .speed = speed,
            .t = 0.0f,
            .smash = smashes(o),
            .permanent = (o.effect == 202)
        });
    }
    return factor;
}

void Breakables::update(World& world, Vec3 player, float dt) {
    for (auto& d : debris) {
        d.t += dt;
    }
    auto it = std::remove_if(debris.begin(), debris.end(), [&](const Debris& d) {
        if (d.inst >= world.insts.size()) return true;
        const auto& p = world.insts[d.inst].pos;
        float dx = p.x - player.x;
        float dy = p.y - player.y;
        bool is_far = (dx * dx + dy * dy) > (120.0f * 120.0f);
        if (d.t > 20.0f && is_far) {
            if (!d.permanent) {
                world.insts[d.inst].skip = false;
            }
            return true;
        }
        return false;
    });
    debris.erase(it, debris.end());
}

void Breakables::draw(const World& world, const Streamer& streamer, float ambient) const {
#ifdef _WIN32
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    float a[4] = {ambient, ambient, ambient, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, a);
    glMatrixMode(GL_MODELVIEW);

    for (const auto& d : debris) {
        if (d.def >= streamer.slots.size()) continue;
        const auto& slot = streamer.slots[d.def];
        if (slot.state != SlotState::Loaded) continue;
        if (d.smash && d.t > 3.0f) continue;
        if (d.inst >= world.insts.size()) continue;

        const auto& inst = world.insts[d.inst];
        Mat4 r = inst.mat;
        r.m[12] = 0.0f;
        r.m[13] = 0.0f;
        r.m[14] = 0.0f;

        float slide = 0.0f;
        float angle = 0.0f;
        float lift = 0.0f;
        if (d.smash) {
            float t = std::min(d.t, 3.0f);
            slide = d.speed * 0.6f * t;
            angle = d.t * 540.0f;
            lift = std::max(4.0f * t - 4.9f * t * t, -0.5f);
        } else {
            float k = std::min(d.t / 0.7f, 1.0f);
            slide = std::min(d.speed * 0.25f, 3.0f) * k;
            angle = 85.0f * k * k;
            lift = 0.0f;
        }

        glPushMatrix();
        glTranslatef(inst.pos.x + d.dir.x * slide, inst.pos.y + d.dir.y * slide, inst.pos.z + lift);
        glRotatef(angle, -d.dir.y, d.dir.x, 0.0f);
        glMultMatrixf(r.data());
        glCallList(slot.handle);
        glPopMatrix();
    }

    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
#else
    (void)world; (void)streamer; (void)ambient;
#endif
}

}
