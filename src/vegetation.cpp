#include "sa/vegetation.hpp"
#include "sa/rw.hpp"
#include "sa/dat.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <cmath>
#include <algorithm>
#include <cstdlib>

namespace sa {

static std::string trim_str(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return std::string(s.substr(start, end - start));
}

static std::string to_lower_str(std::string_view s) {
    std::string res;
    res.reserve(s.size());
    for (char c : s) {
        res.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return res;
}

std::vector<Enex> parse_enex(std::string_view text) {
    std::vector<Enex> out;
    std::istringstream stream{std::string(text)};
    std::string raw;
    std::string section;

    while (std::getline(stream, raw)) {
        size_t hash_pos = raw.find('#');
        std::string line = trim_str(hash_pos != std::string::npos ? raw.substr(0, hash_pos) : raw);
        if (line.empty()) continue;

        std::string lower = to_lower_str(line);
        if (section.empty()) {
            section = lower;
            continue;
        }
        if (lower == "end") {
            section.clear();
            continue;
        }
        if (section != "enex") continue;

        size_t first_quote = line.find('"');
        size_t last_quote = line.rfind('"');
        if (first_quote == std::string::npos || last_quote == std::string::npos || last_quote <= first_quote) {
            continue;
        }
        std::string name = line.substr(first_quote + 1, last_quote - first_quote - 1);
        std::string rest = line.substr(0, first_quote);

        std::vector<float> f;
        std::istringstream rss{rest};
        std::string item;
        while (std::getline(rss, item, ',')) {
            std::string s = trim_str(item);
            if (s.empty()) continue;
            try {
                f.push_back(std::stof(s));
            } catch (...) {}
        }

        if (f.size() < 13 || name.empty()) continue;

        Enex e;
        e.pos = Vec3{f[0], f[1], f[2]};
        e.size = Vec2{std::max(f[4], 0.8f), std::max(f[5], 0.8f)};
        e.spawn = Vec3{f[7], f[8], f[9]};
        e.spawn_angle = f[10];
        e.area = static_cast<int32_t>(f[11]);
        e.name = std::move(name);
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Enex> load_enex(const World& world) {
    std::vector<Enex> list;
    auto gta_path = resolve_path(world.root, "data/gta.dat");
    if (!gta_path) return list;

    std::ifstream gf(*gta_path, std::ios::binary);
    if (!gf.is_open()) return list;

    std::string gta_text((std::istreambuf_iterator<char>(gf)), std::istreambuf_iterator<char>());
    auto gta = parse_gta_dat(gta_text);

    for (const auto& rel : gta.ipl) {
        if (auto p = resolve_path(world.root, rel)) {
            std::ifstream f(*p, std::ios::binary);
            if (f.is_open()) {
                std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                auto enexes = parse_enex(text);
                list.insert(list.end(), std::make_move_iterator(enexes.begin()), std::make_move_iterator(enexes.end()));
            }
        }
    }
    return list;
}

bool is_foliage(std::string_view name) {
    static constexpr std::string_view prefixes[] = {
        "groveplant_", "veg_", "genveg_", "sm_veg", "sm_bush", "sm_bevh",
        "aw_streettree", "tree_hipoly", "procweegrs", "gen_tallgrs",
        "pinetree", "firtree", "ash", "cedar", "elmtree", "locust", "sjmpalm"
    };
    for (auto p : prefixes) {
        if (name.starts_with(p)) return true;
    }
    return false;
}

std::pair<std::string_view, float> source_model(std::string_view name) {
    constexpr std::string_view prefix = "groveplant_";
    if (!name.starts_with(prefix)) {
        return {name, 1.0f};
    }
    std::string_view source = name.substr(prefix.size());
    float scale = 0.65f;
    if (source == "gen_tallgrsnew") scale = 0.08f;
    else if (source == "veg_procgrasspatch") scale = 0.13f;
    else if (source == "genveg_bush12") scale = 0.35f;
    else if (source == "genveg_bush19") scale = 0.27f;
    else if (source == "new_bushsm") scale = 0.4f;
    else if (source == "genveg_bush10") scale = 0.45f;
    else if (source == "procweegrs") scale = 0.4f;
    return {source, scale};
}

uint32_t hash_coords(int32_t x, int32_t y) {
    uint32_t h = (static_cast<uint32_t>(x) * 0x9e3779b9u) ^ (static_cast<uint32_t>(y) * 0x85ebca6bu);
    h ^= h >> 16;
    h *= 0x7feb352du;
    return h ^ (h >> 15);
}

bool is_grass_surface(uint8_t material) {
    return (material >= 9 && material <= 16) ||
           (material >= 19 && material <= 20) ||
           (material >= 22 && material <= 23) ||
           material == 120 || material == 122 || material == 125 ||
           (material >= 146 && material <= 153) ||
           material == 160;
}

float segment_distance_2d(const Vec3& p, const Vec3& a, const Vec3& b) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len2 = std::max(dx * dx + dy * dy, 0.001f);
    float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0f, 1.0f);
    float qx = p.x - (a.x + t * dx);
    float qy = p.y - (a.y + t * dy);
    return std::sqrt(qx * qx + qy * qy);
}

bool path_clear(const Paths& paths, const Vec3& p, float radius) {
    for (const auto& n : paths.nodes) {
        if (std::abs(n.pos.x - p.x) < 30.0f && std::abs(n.pos.y - p.y) < 30.0f && std::abs(n.pos.z - p.z) < 3.0f) {
            for (const auto& e : n.edges) {
                if (e.target >= paths.nodes.size()) continue;
                const auto& b = paths.nodes[e.target];
                float clearance = n.pedestrian ? (1.5f + radius) : (std::max({n.width, b.width, 3.0f}) + 2.5f + radius);
                if (segment_distance_2d(p, n.pos, b.pos) < clearance) return false;
            }
        }
    }
    return true;
}

size_t populate_vegetation(World& world, const Phys& phys, const Paths& paths, std::span<const Enex> entrances) {
    const char* sa_veg = std::getenv("SA_VEGETATION");
    if (sa_veg && std::string_view(sa_veg) == "0") return 0;

    const size_t original = world.insts.size();
    std::vector<PlantDef> palette;

    const int32_t plant_ids[] = {857, 869, 870, 871, 872, 874, 804, 808, 815, 677, 678, 647, 700, 673, 619};
    for (int32_t id : plant_ids) {
        auto it = std::find_if(world.defs.begin(), world.defs.end(), [id](const ObjDef& d) { return d.id == id; });
        if (it == world.defs.end()) continue;
        size_t def_idx = std::distance(world.defs.begin(), it);
        std::string name = world.defs[def_idx].model;

        auto dff_bytes = world.read_file(name + ".dff");
        if (!dff_bytes) continue;
        auto model = parse_dff(*dff_bytes);
        if (!model) continue;

        Vec3 lo{1e30f, 1e30f, 1e30f};
        Vec3 hi{-1e30f, -1e30f, -1e30f};
        for (const auto& g : model->geoms) {
            for (const auto& p : g.pos) {
                lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
                hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
            }
        }

        float scale = 1.0f;
        if (id == 700 || id == 673 || id == 619) {
            scale = 1.0f;
        } else {
            std::string custom = "groveplant_" + name;
            scale = source_model(custom).second;
            ObjDef d = world.defs[def_idx];
            d.id = -id;
            d.model = custom;
            d.draw_dist = 110.0f;
            def_idx = world.defs.size();
            world.defs.push_back(std::move(d));
        }

        float radius = std::max({std::abs(lo.x), std::abs(hi.x), std::abs(lo.y), std::abs(hi.y)}) * scale;
        float height = (hi.z - lo.z) * scale;
        float bottom = lo.z * scale;

        if (std::getenv("SA_VEGETATION_DIAG")) {
            std::cout << "plant " << id << " " << name << ": height " << height << ", radius " << radius << "\n";
        }

        if (std::isfinite(radius) && height > 0.05f && height < 19.0f) {
            palette.push_back(PlantDef{def_idx, bottom, radius, height});
        }
    }

    std::vector<std::pair<Vec3, float>> placed;
    size_t trees = 0;

    for (int32_t y = -791; y <= -747; ++y) {
        for (int32_t x = 1100; x <= 1158; ++x) {
            uint32_t h = hash_coords(x, y);
            if (h % 5 == 0) continue;

            float px = static_cast<float>(x) * 2.2f + (static_cast<float>(h & 255) / 255.0f) * 1.3f;
            float py = static_cast<float>(y) * 2.2f + (static_cast<float>((h >> 8) & 255) / 255.0f) * 1.3f;
            float d2 = (px - 2495.0f) * (px - 2495.0f) + (py + 1685.0f) * (py + 1685.0f);
            if (d2 > 75.0f * 75.0f) continue;

            auto hit = phys.ground_contact(world, Vec3{px, py, 19.0f}, 9.0f);
            if (!hit || hit->normal.z <= 0.95f || !is_grass_surface(hit->material)) continue;

            Vec3 p{px, py, hit->height};
            bool tree = (h % 19 == 0) && (trees < 5);

            std::vector<const PlantDef*> choices;
            for (const auto& v : palette) {
                if (tree) {
                    if (v.height > 6.0f && v.radius < 9.0f) {
                        choices.push_back(&v);
                    }
                } else {
                    if (v.height < 2.2f && v.radius < 2.6f) {
                        int32_t mid = std::abs(world.defs[v.def].id);
                        bool is_special = (mid == 869 || mid == 870 || mid == 871 || mid == 677 || mid == 678);
                        if (!is_special || (h % 5 == 0)) {
                            choices.push_back(&v);
                        }
                    }
                }
            }
            if (choices.empty()) continue;

            size_t c_idx = static_cast<size_t>(h >> 16) % choices.size();
            const auto* plant = choices[c_idx];
            float radius = tree ? 1.7f : std::max(plant->radius, 0.35f);

            if (!path_clear(paths, p, radius)) continue;

            bool blocked_door = false;
            for (const auto& e : entrances) {
                if (e.area == 0) {
                    float d = std::hypot(p.x - e.pos.x, p.y - e.pos.y);
                    if (d < std::max(e.size.x, e.size.y) + radius + 2.0f) {
                        blocked_door = true;
                        break;
                    }
                }
            }
            if (blocked_door) continue;

            // Keep house approach, mission bike group, and cul-de-sac clear
            if (std::abs(p.x - 2495.0f) < 3.0f && p.y > -1695.0f && p.y < -1678.0f) continue;

            bool overlaps = false;
            for (const auto& [q, r] : placed) {
                if (std::hypot(p.x - q.x, p.y - q.y) < radius + r + 0.6f) {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps) continue;

            if (tree) {
                bool near_orig_tree = false;
                for (size_t i = 0; i < original; ++i) {
                    const auto& inst = world.insts[i];
                    const auto& d = world.defs[inst.def];
                    if (d.draw_dist >= 100.0f && (d.model.find("tree") != std::string::npos || d.model.find("palm") != std::string::npos)) {
                        if (std::hypot(inst.pos.x - p.x, inst.pos.y - p.y) < 6.0f) {
                            near_orig_tree = true;
                            break;
                        }
                    }
                }
                if (near_orig_tree) continue;
            }

            bool clear = true;
            const std::pair<float, float> offsets[4] = {
                {radius, 0.0f}, {-radius, 0.0f}, {0.0f, radius}, {0.0f, -radius}
            };
            for (auto [dx, dy] : offsets) {
                auto g = phys.ground_contact(world, Vec3{p.x + dx, p.y + dy, p.z + 0.4f}, 0.8f);
                if (!g || !is_grass_surface(g->material) || std::abs(g->height - p.z) >= 0.22f) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;

            Vec3 check{p.x, p.y, p.z + (tree ? 1.2f : 0.5f)};
            Vec3 push = phys.push_sphere(world, check, tree ? 0.8f : 0.3f);
            if (std::abs(push.x - check.x) > 0.03f ||
                std::abs(push.y - check.y) > 0.03f ||
                std::abs(push.z - check.z) > 0.03f) {
                continue;
            }

            Vec3 pos{p.x, p.y, p.z - plant->bottom - 0.035f};
            constexpr float TAU = 6.28318530717958647692f;
            float yaw = static_cast<float>(h) / 4294967295.0f * TAU;
            Vec4 q{0.0f, 0.0f, std::sin(yaw * 0.5f), std::cos(yaw * 0.5f)};
            Mat4 mat = model_matrix(pos, q, true);

            world.insts.push_back(WorldInstance{
                .def = plant->def,
                .pos = pos,
                .mat = mat,
                .lod = std::nullopt,
                .is_lod = false,
                .skip = false,
                .area = 0
            });

            placed.push_back({p, tree ? 7.0f : radius});
            if (tree) ++trees;
            if (placed.size() >= 180) break;
        }
        if (placed.size() >= 180) break;
    }

    std::cout << "Grove landscaping: " << (world.insts.size() - original) << " plants, " << trees << " additional trees\n";
    return world.insts.size() - original;
}

} // namespace sa
