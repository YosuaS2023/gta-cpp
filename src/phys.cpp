#include "sa/phys.hpp"
#include "sa/dat.hpp"
#include <fstream>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace sa {

namespace {

inline uint64_t pack_cell(int32_t x, int32_t y) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) |
           static_cast<uint64_t>(static_cast<uint32_t>(y));
}

inline Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 mul(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline Vec3 to_local(const Mat4& m, Vec3 p) {
    Vec3 d = sub(p, {m.m[12], m.m[13], m.m[14]});
    return {
        d.x * m.m[0] + d.y * m.m[1] + d.z * m.m[2],
        d.x * m.m[4] + d.y * m.m[5] + d.z * m.m[6],
        d.x * m.m[8] + d.y * m.m[9] + d.z * m.m[10]
    };
}

inline Vec3 dir_local(const Mat4& m, Vec3 d) {
    return {
        d.x * m.m[0] + d.y * m.m[1] + d.z * m.m[2],
        d.x * m.m[4] + d.y * m.m[5] + d.z * m.m[6],
        d.x * m.m[8] + d.y * m.m[9] + d.z * m.m[10]
    };
}

inline Vec3 dir_world(const Mat4& m, Vec3 d) {
    return {
        m.m[0] * d.x + m.m[4] * d.y + m.m[8] * d.z,
        m.m[1] * d.x + m.m[5] * d.y + m.m[9] * d.z,
        m.m[2] * d.x + m.m[6] * d.y + m.m[10] * d.z
    };
}

inline bool triangle_near(Vec3 p, float r, Vec3 a, Vec3 b, Vec3 c) {
    float d2 = 0.0f;
    float pa[3] = {p.x, p.y, p.z};
    float aa[3] = {a.x, a.y, a.z};
    float ba[3] = {b.x, b.y, b.z};
    float ca[3] = {c.x, c.y, c.z};
    for (int k = 0; k < 3; ++k) {
        float lo = std::min({aa[k], ba[k], ca[k]});
        float hi = std::max({aa[k], ba[k], ca[k]});
        float d = std::max({0.0f, lo - pa[k], pa[k] - hi});
        d2 += d * d;
    }
    return d2 <= r * r;
}

inline std::optional<float> ray_tri(Vec3 o, Vec3 d, Vec3 a, Vec3 b, Vec3 c) {
    Vec3 e1 = sub(b, a);
    Vec3 e2 = sub(c, a);
    Vec3 p = cross(d, e2);
    float det = dot(e1, p);
    if (std::abs(det) < 1e-9f) return std::nullopt;
    float inv = 1.0f / det;
    Vec3 s = sub(o, a);
    float u = dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return std::nullopt;
    Vec3 q = cross(s, e1);
    float v = dot(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return std::nullopt;
    float t = dot(e2, q) * inv;
    if (t >= 0.0f) return t;
    return std::nullopt;
}

inline Vec3 closest_on_tri(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    Vec3 ab = sub(b, a);
    Vec3 ac = sub(c, a);
    Vec3 ap = sub(p, a);
    float d1 = dot(ab, ap);
    float d2 = dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;

    Vec3 bp = sub(p, b);
    float d3 = dot(ab, bp);
    float d4 = dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;

    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        return add(a, mul(ab, d1 / (d1 - d3)));
    }

    Vec3 cp = sub(p, c);
    float d5 = dot(ab, cp);
    float d6 = dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;

    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        return add(a, mul(ac, d2 / (d2 - d6)));
    }

    float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
        return add(b, mul(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }

    float den = 1.0f / (va + vb + vc);
    return add(a, add(mul(ab, vb * den), mul(ac, vc * den)));
}

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

}

GroundFaces GroundFaces::build(const ColModel& c) {
    GroundFaces out;
    if (c.faces.size() < 32) return out;

    for (size_t i = 0; i < c.faces.size(); ++i) {
        const auto& f = c.faces[i];
        if (f.indices[0] >= c.vertices.size() ||
            f.indices[1] >= c.vertices.size() ||
            f.indices[2] >= c.vertices.size()) {
            continue;
        }

        const Vec3& v0 = c.vertices[f.indices[0]];
        const Vec3& v1 = c.vertices[f.indices[1]];
        const Vec3& v2 = c.vertices[f.indices[2]];

        int32_t lo_x = static_cast<int32_t>(std::floor(std::min({v0.x, v1.x, v2.x}) / 16.0f));
        int32_t hi_x = static_cast<int32_t>(std::floor(std::max({v0.x, v1.x, v2.x}) / 16.0f));
        int32_t lo_y = static_cast<int32_t>(std::floor(std::min({v0.y, v1.y, v2.y}) / 16.0f));
        int32_t hi_y = static_cast<int32_t>(std::floor(std::max({v0.y, v1.y, v2.y}) / 16.0f));

        if (static_cast<int64_t>(hi_x - lo_x + 1) * static_cast<int64_t>(hi_y - lo_y + 1) > 256) {
            out.large.push_back(i);
            continue;
        }

        for (int32_t x = lo_x; x <= hi_x; ++x) {
            for (int32_t y = lo_y; y <= hi_y; ++y) {
                out.cells[pack_cell(x, y)].push_back(i);
            }
        }
    }
    return out;
}

std::vector<size_t> GroundFaces::candidates(const ColModel& c, Vec3 o, Vec3 d) const {
    if (c.faces.size() < 32 || d.x != 0.0f || d.y != 0.0f) {
        std::vector<size_t> all(c.faces.size());
        for (size_t i = 0; i < c.faces.size(); ++i) all[i] = i;
        return all;
    }

    std::vector<size_t> ids = large;
    int32_t cx = static_cast<int32_t>(std::floor(o.x / 16.0f));
    int32_t cy = static_cast<int32_t>(std::floor(o.y / 16.0f));

    auto it = cells.find(pack_cell(cx, cy));
    if (it != cells.end()) {
        ids.insert(ids.end(), it->second.begin(), it->second.end());
    }

    std::sort(ids.begin(), ids.end());
    return ids;
}

Phys Phys::load(World& world) {
    std::vector<ColModel> cols;

    for (auto& img : world.imgs) {
        for (const auto& entry : img.entries()) {
            if (entry.first.size() >= 4 && entry.first.substr(entry.first.size() - 4) == ".col") {
                if (auto data = img.read(entry.first)) {
                    auto parsed = parse_col(*data);
                    cols.insert(cols.end(), std::make_move_iterator(parsed.begin()), std::make_move_iterator(parsed.end()));
                }
            }
        }
    }

    if (auto gta_path = resolve_path(world.root, "data/gta.dat")) {
        std::ifstream f(*gta_path);
        if (f.is_open()) {
            std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            GtaDat gta = parse_gta_dat(text);
            for (const auto& rel_entry : gta.col) {
                std::istringstream ss{rel_entry};
                std::string token, rel;
                while (ss >> token) rel = token;
                if (!rel.empty()) {
                    if (auto col_path = resolve_path(world.root, rel)) {
                        std::ifstream cf(*col_path, std::ios::binary);
                        if (cf.is_open()) {
                            std::vector<uint8_t> data((std::istreambuf_iterator<char>(cf)), std::istreambuf_iterator<char>());
                            auto parsed = parse_col(data);
                            cols.insert(cols.end(), std::make_move_iterator(parsed.begin()), std::make_move_iterator(parsed.end()));
                        }
                    }
                }
            }
        }
    }

    std::unordered_map<std::string, uint32_t> by_name;
    for (size_t i = 0; i < cols.size(); ++i) {
        by_name.emplace(to_lower(cols[i].name), static_cast<uint32_t>(i));
    }

    std::vector<std::optional<uint32_t>> def_col(world.defs.size());
    for (size_t i = 0; i < world.defs.size(); ++i) {
        auto it = by_name.find(to_lower(world.defs[i].model));
        if (it != by_name.end()) {
            def_col[i] = it->second;
        }
    }

    std::unordered_map<uint64_t, std::vector<size_t>> grid;
    std::vector<size_t> large;

    for (size_t i = 0; i < world.insts.size(); ++i) {
        const auto& inst = world.insts[i];
        if (inst.skip || inst.is_lod) continue;
        if (inst.def >= def_col.size() || !def_col[inst.def]) continue;

        size_t ci = *def_col[inst.def];
        const auto& s = cols[ci].bounds;
        Vec3 p = add(inst.pos, dir_world(inst.mat, s.center));

        int32_t x0 = static_cast<int32_t>(std::floor((p.x - s.radius) / 100.0f));
        int32_t x1 = static_cast<int32_t>(std::floor((p.x + s.radius) / 100.0f));
        int32_t y0 = static_cast<int32_t>(std::floor((p.y - s.radius) / 100.0f));
        int32_t y1 = static_cast<int32_t>(std::floor((p.y + s.radius) / 100.0f));

        if (static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1) > 1024) {
            large.push_back(i);
            continue;
        }

        for (int32_t x = x0; x <= x1; ++x) {
            for (int32_t y = y0; y <= y1; ++y) {
                grid[pack_cell(x, y)].push_back(i);
            }
        }
    }

    std::vector<GroundFaces> ground_faces;
    ground_faces.reserve(cols.size());
    for (const auto& c : cols) {
        ground_faces.push_back(GroundFaces::build(c));
    }

    Phys phys;
    phys.cols = std::move(cols);
    phys.area = 0;
    phys.surfaces = Surfaces::load(world.root);
    phys.wetness = 0.0f;
    phys.def_col = std::move(def_col);
    phys.grid = std::move(grid);
    phys.large = std::move(large);
    phys.ground_faces = std::move(ground_faces);
    return phys;
}

std::pair<size_t, size_t> Phys::coverage(const World& world) const {
    size_t solid = 0;
    size_t covered = 0;
    for (const auto& inst : world.insts) {
        if (!inst.skip && !inst.is_lod) {
            solid++;
            if (inst.def < def_col.size() && def_col[inst.def].has_value()) {
                covered++;
            }
        }
    }
    return {covered, solid};
}

std::vector<size_t> Phys::query_instances(Vec3 p, float r) const {
    std::vector<size_t> indices = large;
    int32_t x0 = static_cast<int32_t>(std::floor((p.x - r) / 100.0f));
    int32_t x1 = static_cast<int32_t>(std::floor((p.x + r) / 100.0f));
    int32_t y0 = static_cast<int32_t>(std::floor((p.y - r) / 100.0f));
    int32_t y1 = static_cast<int32_t>(std::floor((p.y + r) / 100.0f));

    for (int32_t x = x0; x <= x1; ++x) {
        for (int32_t y = y0; y <= y1; ++y) {
            auto it = grid.find(pack_cell(x, y));
            if (it != grid.end()) {
                indices.insert(indices.end(), it->second.begin(), it->second.end());
            }
        }
    }

    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    return indices;
}

std::optional<float> Phys::ground(const World& world, Vec3 top, float len) const {
    if (auto hit = ground_contact(world, top, len)) {
        return hit->height;
    }
    return std::nullopt;
}

std::optional<GroundHit> Phys::ground_contact(const World& world, Vec3 top, float len) const {
    if (!std::isfinite(len) || len < 0.0f ||
        !std::isfinite(top.x) || !std::isfinite(top.y) || !std::isfinite(top.z)) {
        return std::nullopt;
    }

    std::optional<GroundHit> best;
    float best_t = len;
    auto candidates = query_instances(top, len);

    for (size_t inst_idx : candidates) {
        const auto& inst = world.insts[inst_idx];
        if (inst.skip || inst.is_lod) continue;
        if (inst.area != area && inst.area != -1) continue;
        if (inst.def >= def_col.size() || !def_col[inst.def]) continue;

        size_t ci = *def_col[inst.def];
        const auto& c = cols[ci];
        const auto& s = c.bounds;

        Vec3 w = add({inst.mat.m[12], inst.mat.m[13], inst.mat.m[14]}, dir_world(inst.mat, s.center));
        Vec3 delta = sub(w, top);
        if (dot(delta, delta) > (s.radius + len) * (s.radius + len)) continue;

        Vec3 o = to_local(inst.mat, top);
        Vec3 d = dir_local(inst.mat, {0.0f, 0.0f, -1.0f});

        auto on_hit = [&](float t, Vec3 n, uint8_t mat) {
            if (t <= best_t) {
                Vec3 normal = dir_world(inst.mat, n);
                float length = std::sqrt(dot(normal, normal));
                if (length > 1e-6f) {
                    normal = mul(normal, 1.0f / length);
                    if (normal.z < 0.0f) normal = mul(normal, -1.0f);
                    best_t = t;
                    best = GroundHit{top.z - t, normal, mat};
                }
            }
        };

        auto face_indices = ground_faces[ci].candidates(c, o, d);
        for (size_t fi : face_indices) {
            const auto& f = c.faces[fi];
            if (f.indices[0] >= c.vertices.size() ||
                f.indices[1] >= c.vertices.size() ||
                f.indices[2] >= c.vertices.size()) continue;

            const Vec3& a = c.vertices[f.indices[0]];
            const Vec3& b = c.vertices[f.indices[1]];
            const Vec3& cc = c.vertices[f.indices[2]];

            if (d.x == 0.0f && d.y == 0.0f) {
                float min_x = std::min({a.x, b.x, cc.x});
                float max_x = std::max({a.x, b.x, cc.x});
                float min_y = std::min({a.y, b.y, cc.y});
                float max_y = std::max({a.y, b.y, cc.y});
                if (o.x < min_x || o.x > max_x || o.y < min_y || o.y > max_y) continue;
            }

            if (auto t = ray_tri(o, d, a, b, cc)) {
                on_hit(*t, cross(sub(b, a), sub(cc, a)), f.surface.material);
            }
        }

        for (const auto& b : c.boxes) {
            float t0 = 0.0f;
            float t1 = len;
            Vec3 normal{0.0f, 0.0f, 1.0f};
            bool ok = true;

            float o_arr[3] = {o.x, o.y, o.z};
            float d_arr[3] = {d.x, d.y, d.z};
            float mn_arr[3] = {b.min.x, b.min.y, b.min.z};
            float mx_arr[3] = {b.max.x, b.max.y, b.max.z};

            for (int k = 0; k < 3; ++k) {
                if (std::abs(d_arr[k]) < 1e-9f) {
                    if (o_arr[k] < mn_arr[k] || o_arr[k] > mx_arr[k]) {
                        ok = false;
                        break;
                    }
                    continue;
                }
                float a = (mn_arr[k] - o_arr[k]) / d_arr[k];
                float z = (mx_arr[k] - o_arr[k]) / d_arr[k];
                if (a > z) std::swap(a, z);
                if (a > t0) {
                    t0 = a;
                    normal = {0.0f, 0.0f, 0.0f};
                    if (k == 0) normal.x = (d_arr[k] < 0.0f) ? 1.0f : -1.0f;
                    else if (k == 1) normal.y = (d_arr[k] < 0.0f) ? 1.0f : -1.0f;
                    else normal.z = (d_arr[k] < 0.0f) ? 1.0f : -1.0f;
                }
                t1 = std::min(t1, z);
            }

            if (ok && t0 <= t1) {
                on_hit(t0, normal, b.surface.material);
            }
        }

        for (const auto& s_elem : c.spheres) {
            Vec3 oc = sub(o, s_elem.center);
            float bq = dot(oc, d);
            float cq = dot(oc, oc) - s_elem.radius * s_elem.radius;
            float disc = bq * bq - cq;
            if (disc >= 0.0f) {
                float t = -bq - std::sqrt(disc);
                if (t >= 0.0f) {
                    on_hit(t, sub(add(o, mul(d, t)), s_elem.center), s_elem.surface.material);
                }
            }
        }
    }

    return best;
}

std::vector<std::pair<const Mat4*, const ColModel*>> Phys::body_candidates(const World& world, Vec3 p, float r) const {
    std::vector<std::pair<const Mat4*, const ColModel*>> out;
    auto candidates = query_instances(p, r);

    for (size_t inst_idx : candidates) {
        const auto& inst = world.insts[inst_idx];
        if (inst.skip || inst.is_lod) continue;
        if (inst.area != area && inst.area != -1) continue;
        if (inst.def >= def_col.size() || !def_col[inst.def]) continue;

        size_t ci = *def_col[inst.def];
        const auto& c = cols[ci];
        const auto& s = c.bounds;

        Vec3 w = add({inst.mat.m[12], inst.mat.m[13], inst.mat.m[14]}, dir_world(inst.mat, s.center));
        Vec3 delta = sub(w, p);
        if (dot(delta, delta) <= (s.radius + r) * (s.radius + r)) {
            out.emplace_back(&inst.mat, &c);
        }
    }
    return out;
}

Vec3 Phys::push_sphere_candidates(const std::vector<std::pair<const Mat4*, const ColModel*>>& models, Vec3 p, float r) {
    for (int pass = 0; pass < 3; ++pass) {
        bool moved = false;
        std::vector<Vec3> hits;

        for (const auto& [m, c] : models) {
            Vec3 lp = to_local(*m, p);

            Vec3 delta = sub(lp, c->bounds.center);
            if (dot(delta, delta) > (c->bounds.radius + r) * (c->bounds.radius + r)) continue;

            Vec3 nearest{
                std::clamp(lp.x, c->bounds.min.x, c->bounds.max.x),
                std::clamp(lp.y, c->bounds.min.y, c->bounds.max.y),
                std::clamp(lp.z, c->bounds.min.z, c->bounds.max.z)
            };
            Vec3 b_delta = sub(lp, nearest);
            if (dot(b_delta, b_delta) > r * r) continue;

            auto test = [&](Vec3 q) {
                Vec3 d = sub(lp, q);
                float l = std::sqrt(dot(d, d));
                if (l < r && l > 1e-5f) {
                    hits.push_back(dir_world(*m, mul(d, (r - l) / l)));
                }
            };

            for (const auto& f : c->faces) {
                if (f.indices[0] >= c->vertices.size() ||
                    f.indices[1] >= c->vertices.size() ||
                    f.indices[2] >= c->vertices.size()) continue;

                const Vec3& a = c->vertices[f.indices[0]];
                const Vec3& b = c->vertices[f.indices[1]];
                const Vec3& cc = c->vertices[f.indices[2]];

                if (triangle_near(lp, r, a, b, cc)) {
                    test(closest_on_tri(lp, a, b, cc));
                }
            }

            for (const auto& b : c->boxes) {
                Vec3 q{
                    std::clamp(lp.x, b.min.x, b.max.x),
                    std::clamp(lp.y, b.min.y, b.max.y),
                    std::clamp(lp.z, b.min.z, b.max.z)
                };

                if (q.x == lp.x && q.y == lp.y && q.z == lp.z) {
                    float diffs[6] = {
                        std::abs(lp.x - b.min.x), std::abs(lp.x - b.max.x),
                        std::abs(lp.y - b.min.y), std::abs(lp.y - b.max.y),
                        std::abs(lp.z - b.min.z), std::abs(lp.z - b.max.z)
                    };
                    int min_idx = 0;
                    for (int k = 1; k < 6; ++k) {
                        if (diffs[k] < diffs[min_idx]) min_idx = k;
                    }

                    if (min_idx == 0) q.x = b.min.x;
                    else if (min_idx == 1) q.x = b.max.x;
                    else if (min_idx == 2) q.y = b.min.y;
                    else if (min_idx == 3) q.y = b.max.y;
                    else if (min_idx == 4) q.z = b.min.z;
                    else q.z = b.max.z;

                    Vec3 direction = sub(lp, q);
                    float l = std::sqrt(dot(direction, direction));
                    if (l > 1e-5f) {
                        hits.push_back(dir_world(*m, mul(direction, -(r + l) / l)));
                    }
                } else {
                    test(q);
                }
            }

            for (const auto& s_elem : c->spheres) {
                Vec3 d = sub(lp, s_elem.center);
                float l = std::max(1e-5f, std::sqrt(dot(d, d)));
                test(add(s_elem.center, mul(d, s_elem.radius / l)));
            }
        }

        if (!hits.empty()) {
            auto deepest = std::max_element(hits.begin(), hits.end(), [](const Vec3& a, const Vec3& b) {
                return dot(a, a) < dot(b, b);
            });
            p = add(p, *deepest);
            moved = true;
        }

        if (!moved) break;
    }
    return p;
}

Vec3 Phys::push_sphere(const World& world, Vec3 p, float r) const {
    auto candidates = body_candidates(world, p, r + 1.0f);
    return push_sphere_candidates(candidates, p, r);
}

float Phys::camera_distance(const World& world, Vec3 pivot, Vec3 direction, float wanted) const {
    Vec3 mid = add(pivot, mul(direction, wanted * 0.5f));
    auto candidates = body_candidates(world, mid, wanted * 0.5f + 1.0f);

    int count = static_cast<int>(std::ceil(wanted / 0.1f));
    for (int i = 1; i <= count; ++i) {
        float distance = std::min(static_cast<float>(i) * 0.1f, wanted);
        Vec3 p = add(pivot, mul(direction, distance));
        Vec3 correction = sub(push_sphere_candidates(candidates, p, 0.22f), p);
        if (dot(correction, correction) > 0.00001f) {
            return std::max(0.3f, distance - 0.2f);
        }
    }
    return wanted;
}

std::optional<float> Phys::raycast(const World& world, Vec3 o, Vec3 d, float len) const {
    Vec3 mid = add(o, mul(d, len * 0.5f));
    auto candidates = query_instances(mid, len * 0.5f);
    std::optional<float> best;

    for (size_t inst_idx : candidates) {
        const auto& inst = world.insts[inst_idx];
        if (inst.skip || inst.is_lod) continue;
        if (inst.area != area && inst.area != -1) continue;
        if (inst.def >= def_col.size() || !def_col[inst.def]) continue;

        size_t ci = *def_col[inst.def];
        const auto& c = cols[ci];

        Vec3 lo = to_local(inst.mat, o);
        Vec3 ld = dir_local(inst.mat, d);

        auto hit = [&](float t) {
            if (t <= len && (!best || t < *best)) {
                best = t;
            }
        };

        for (const auto& f : c.faces) {
            if (f.indices[0] >= c.vertices.size() ||
                f.indices[1] >= c.vertices.size() ||
                f.indices[2] >= c.vertices.size()) continue;

            const Vec3& a = c.vertices[f.indices[0]];
            const Vec3& b = c.vertices[f.indices[1]];
            const Vec3& cc = c.vertices[f.indices[2]];

            if (auto t = ray_tri(lo, ld, a, b, cc)) {
                hit(*t);
            }
        }

        for (const auto& b : c.boxes) {
            float t0 = 0.0f;
            float t1 = len;
            bool ok = true;

            float lo_arr[3] = {lo.x, lo.y, lo.z};
            float ld_arr[3] = {ld.x, ld.y, ld.z};
            float mn_arr[3] = {b.min.x, b.min.y, b.min.z};
            float mx_arr[3] = {b.max.x, b.max.y, b.max.z};

            for (int k = 0; k < 3; ++k) {
                if (std::abs(ld_arr[k]) < 1e-9f) {
                    if (lo_arr[k] < mn_arr[k] || lo_arr[k] > mx_arr[k]) {
                        ok = false;
                        break;
                    }
                    continue;
                }
                float a = (mn_arr[k] - lo_arr[k]) / ld_arr[k];
                float z = (mx_arr[k] - lo_arr[k]) / ld_arr[k];
                if (a > z) std::swap(a, z);
                t0 = std::max(t0, a);
                t1 = std::min(t1, z);
            }
            if (ok && t0 <= t1) {
                hit(t0);
            }
        }

        for (const auto& s_elem : c.spheres) {
            Vec3 oc = sub(lo, s_elem.center);
            float bq = dot(oc, ld);
            float cq = dot(oc, oc) - s_elem.radius * s_elem.radius;
            float disc = bq * bq - cq;
            if (disc >= 0.0f) {
                float t = -bq - std::sqrt(disc);
                if (t >= 0.0f) {
                    hit(t);
                }
            }
        }
    }
    return best;
}

Walker::Walker(Vec3 feet_pos)
    : feet(feet_pos), fall_peak(feet_pos.z) {}

float Walker::take_fall_height() {
    float val = pending_fall;
    pending_fall = 0.0f;
    return val;
}

void Walker::step(const Phys& phys, const World& world, Vec2 wish, bool jump, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f || !std::isfinite(wish.x) || !std::isfinite(wish.y)) return;

    size_t count = static_cast<size_t>(std::max(1.0f, std::ceil(std::min(dt, 0.1f) / (1.0f / 60.0f))));
    float subdt = std::min(dt, 0.1f) / static_cast<float>(count);

    for (size_t i = 0; i < count; ++i) {
        velocity.x += (wish.x - velocity.x) * std::min(1.0f, 12.0f * subdt);
        velocity.y += (wish.y - velocity.y) * std::min(1.0f, 12.0f * subdt);
        substep(phys, world, velocity, jump && (i == 0), subdt);
    }
}

void Walker::swim_depth(const Phys& phys, const World& world, Vec2 wish, float surface, float vertical, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f || !std::isfinite(surface) ||
        !std::isfinite(vertical) || !std::isfinite(wish.x) || !std::isfinite(wish.y)) return;

    if (!swimming) {
        feet.z = surface - 1.2f;
    }
    swimming = true;
    grounded = false;
    vz = 0.0f;
    fall_peak = feet.z;
    pending_fall = 0.0f;

    size_t count = static_cast<size_t>(std::max(1.0f, std::ceil(std::min(dt, 0.1f) * 60.0f)));
    float step_dt = std::min(dt, 0.1f) / static_cast<float>(count);

    for (size_t i = 0; i < count; ++i) {
        velocity.x += (wish.x - velocity.x) * std::min(1.0f, 8.0f * step_dt);
        velocity.y += (wish.y - velocity.y) * std::min(1.0f, 8.0f * step_dt);
        feet.x += velocity.x * step_dt;
        feet.y += velocity.y * step_dt;

        float rise = 0.35f;
        if (vertical > 0.0f) rise = 2.5f * std::min(1.0f, vertical);
        else if (vertical < 0.0f) rise = 1.8f * std::max(-1.0f, vertical);

        feet.z = std::min(surface - 1.2f, feet.z + rise * step_dt);

        float heights[2] = {RADIUS, 1.15f};
        for (float h : heights) {
            Vec3 q = phys.push_sphere(world, {feet.x, feet.y, feet.z + h}, RADIUS);
            feet = {q.x, q.y, q.z - h};
        }
    }
}

void Walker::substep(const Phys& phys, const World& world, Vec2 wish, bool jump, float dt) {
    fall_peak = grounded ? feet.z : std::max(fall_peak, feet.z);

    Vec3 p{feet.x + wish.x * dt, feet.y + wish.y * dt, feet.z};
    float heights[2] = {STEP + RADIUS, crouched ? 0.9f : 1.35f};
    for (float h : heights) {
        Vec3 c{p.x, p.y, p.z + h};
        Vec3 q = phys.push_sphere(world, c, RADIUS);
        p.x = q.x;
        p.y = q.y;
    }

    if (jump && grounded) {
        vz = 6.0f;
        grounded = false;
    }

    if (vz > 0.0f) {
        Vec3 head{p.x, p.y, p.z + (crouched ? 1.0f : 1.65f) + vz * dt};
        Vec3 corrected = phys.push_sphere(world, head, 0.2f);
        if (corrected.z < head.z - 0.001f) {
            vz = 0.0f;
        }
    }

    vz -= 20.0f * dt;
    float fall = std::max(0.0f, -vz * dt);
    float snap = grounded ? 0.5f : 0.0f;
    auto g_hit = phys.ground(world, {p.x, p.y, p.z + STEP}, STEP + fall + snap + 0.05f);
    float nz = p.z + vz * dt;

    if (g_hit && vz <= 0.0f && nz <= *g_hit + 0.02f + snap) {
        if (!grounded) {
            pending_fall = std::max(pending_fall, std::max(0.0f, fall_peak - *g_hit));
        }
        p.z = *g_hit;
        vz = 0.0f;
        grounded = true;
        fall_peak = *g_hit;
    } else {
        p.z = nz;
        grounded = false;
    }

    if (p.z < -200.0f) {
        p.z = 200.0f;
        vz = 0.0f;
    }

    feet = p;
}

}
