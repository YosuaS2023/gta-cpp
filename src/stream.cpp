#include "sa/stream.hpp"
#include "sa/vegetation.hpp"
#include <algorithm>
#include <cmath>

namespace sa {

constexpr float MIN_DIST = 90.0f;

static Vec3 xform_mat(const Mat4& m, const Vec3& p) {
    return Vec3{
        m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12],
        m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]
    };
}

bool ViewFrustum::sees(const Vec3& c, float r) const {
    Vec3 d{c.x - eye.x, c.y - eye.y, c.z - eye.z};
    float x = right.x * d.x + right.y * d.y + right.z * d.z;
    float y = up.x * d.x + up.y * d.y + up.z * d.z;
    float z = fwd.x * d.x + fwd.y * d.y + fwd.z * d.z;

    if (z < -r) return false;

    float rad_x = r * std::sqrt(1.0f + tan_x * tan_x);
    float rad_y = r * std::sqrt(1.0f + tan_y * tan_y);

    return (std::abs(x) <= z * tan_x + rad_x) && (std::abs(y) <= z * tan_y + rad_y);
}

Streamer::Streamer(const World& world) {
    slots.resize(world.defs.size());
    lights.resize(world.defs.size());
}

const std::unordered_map<std::string, uint32_t>* Streamer::get_txd(World& world, GlGpu& gpu, const std::string& name) {
    auto it = txds.find(name);
    if (it == txds.end()) {
        std::string filename = name + ".txd";
        auto data = world.read_file(filename);
        if (data) {
            auto images = parse_txd(*data);
            if (images) {
                std::unordered_map<std::string, uint32_t> map;
                for (const auto& img : *images) {
                    map[img.name] = gpu.texture(img);
                    ++textures;
                }
                txds[name] = std::move(map);
            } else {
                failures.push_back(filename + ": parse failed");
                txds[name] = std::nullopt;
            }
        } else {
            txds[name] = std::nullopt;
        }
        it = txds.find(name);
    }

    if (it != txds.end() && it->second.has_value()) {
        return &(*it->second);
    }
    return nullptr;
}

uint32_t Streamer::find_texture(World& world, GlGpu& gpu, const std::string& txd_name, const std::string& tex_name) {
    std::string cur = txd_name;
    for (int hops = 0; hops < 8; ++hops) {
        if (auto map = get_txd(world, gpu, cur)) {
            auto it = map->find(tex_name);
            if (it != map->end()) {
                return it->second;
            }
        }
        auto parent_it = world.txd_parent.find(cur);
        if (parent_it != world.txd_parent.end()) {
            cur = parent_it->second;
        } else {
            break;
        }
    }
    return 0;
}

void Streamer::load_def(World& world, GlGpu& gpu, size_t def) {
    if (def >= world.defs.size()) return;
    const auto& d = world.defs[def];

    auto [source, scale] = source_model(d.model);
    std::string filename = std::string(source) + ".dff";
    auto data = world.read_file(filename);
    if (!data) {
        slots[def] = ModelSlot{SlotState::Failed, 0, 0, Vec3{0, 0, 0}, 0.0f};
        failures.push_back(filename + ": not found in IMG");
        return;
    }

    auto model = parse_dff(*data);
    if (!model) {
        slots[def] = ModelSlot{SlotState::Failed, 0, 0, Vec3{0, 0, 0}, 0.0f};
        failures.push_back(filename + ": parse failed");
        return;
    }

    if (scale != 1.0f) {
        for (auto& g : model->geoms) {
            for (auto& p : g.pos) {
                p.x *= scale;
                p.y *= scale;
                p.z *= scale;
            }
        }
    }

    std::vector<std::vector<uint32_t>> tex(model->geoms.size());
    for (size_t gi = 0; gi < model->geoms.size(); ++gi) {
        const auto& g = model->geoms[gi];
        tex[gi].resize(g.materials.size(), 0);
        for (size_t mi = 0; mi < g.materials.size(); ++mi) {
            if (g.materials[mi].texture.has_value()) {
                tex[gi][mi] = find_texture(world, gpu, d.txd, *g.materials[mi].texture);
            }
        }
    }

    auto [center, radius] = model->bounds();
    bool foliage = is_foliage(d.model);
    uint32_t handle = foliage ? gpu.foliage_model(*model, tex, false) : gpu.model(*model, tex, false);
    uint32_t night_handle = 0;

    bool has_night = false;
    for (const auto& g : model->geoms) {
        if (!g.night.empty()) { has_night = true; break; }
    }
    if (has_night) {
        night_handle = foliage ? gpu.foliage_model(*model, tex, true) : gpu.model(*model, tex, true);
    }

    slots[def] = ModelSlot{SlotState::Loaded, handle, night_handle, center, radius};
    lights[def].clear();
    for (const auto& g : model->geoms) {
        for (const auto& l : g.lights) {
            lights[def].push_back(l);
        }
    }
    ++loaded;
}

std::vector<DrawCmd> Streamer::frame(World& world, GlGpu& gpu, const ViewFrustum& view, float budget_ms) {
    std::vector<DrawCmd> draws;
    std::vector<float> wanted_dist2(slots.size(), 1e30f);

    auto in_range = [&](size_t i) -> std::optional<float> {
        const auto& inst = world.insts[i];
        if (inst.skip || (inst.area != -1 && inst.area != area)) return std::nullopt;
        const auto& d = world.defs[inst.def];
        if (!d.visible_at(hour)) return std::nullopt;

        Vec3 p = inst.pos;
        float radius = 0.0f;
        if (slots[inst.def].state == SlotState::Loaded) {
            p = xform_mat(inst.mat, slots[inst.def].center);
            radius = slots[inst.def].radius;
        }

        float dx = p.x - view.eye.x;
        float dy = p.y - view.eye.y;
        float dz = p.z - view.eye.z;
        float dist2 = dx * dx + dy * dy + dz * dz;

        float max_range = std::max(d.draw_dist, MIN_DIST) * dist_scale + radius;
        if (dist2 < max_range * max_range) return dist2;
        return std::nullopt;
    };

    auto push_draw = [&](size_t i) {
        const auto& inst = world.insts[i];
        if (slots[inst.def].state == SlotState::Loaded) {
            uint32_t h = (night > 0.5f && slots[inst.def].night != 0) ? slots[inst.def].night : slots[inst.def].handle;
            Vec3 c = xform_mat(inst.mat, slots[inst.def].center);
            if (view.sees(c, slots[inst.def].radius)) {
                draws.push_back(DrawCmd{h, inst.mat, inst.def});
            }
        }
    };

    for (size_t i = 0; i < world.insts.size(); ++i) {
        const auto& inst = world.insts[i];
        if (inst.lod.has_value()) continue;

        if (!inst.is_lod) {
            auto dist2 = in_range(i);
            if (!dist2) continue;
            if (slots[inst.def].state == SlotState::Unloaded) {
                wanted_dist2[inst.def] = std::min(wanted_dist2[inst.def], *dist2);
            } else {
                push_draw(i);
            }
            continue;
        }

        auto it = world.children.find(i);
        const auto* kids = (it != world.children.end()) ? &it->second : nullptr;
        std::optional<float> near2;
        if (kids) {
            for (size_t c : *kids) {
                if (auto d2 = in_range(c)) {
                    near2 = near2.has_value() ? std::min(*near2, *d2) : *d2;
                }
            }
        }

        if (near2.has_value() && kids) {
            bool ready = true;
            for (size_t c : *kids) {
                const auto& child = world.insts[c];
                if (child.skip || (child.area != -1 && child.area != area) || !world.defs[child.def].visible_at(hour)) continue;
                size_t c_def = child.def;
                if (slots[c_def].state == SlotState::Unloaded) {
                    ready = false;
                    wanted_dist2[c_def] = std::min(wanted_dist2[c_def], *near2);
                } else if (slots[c_def].state == SlotState::Failed) {
                    ready = false;
                }
            }

            if (ready) {
                for (size_t c : *kids) {
                    const auto& child = world.insts[c];
                    if (!child.skip && (child.area == -1 || child.area == area) && world.defs[child.def].visible_at(hour)) {
                        push_draw(c);
                    }
                }
                continue;
            }
        }

        if (auto dist2 = in_range(i)) {
            if (slots[inst.def].state == SlotState::Unloaded) {
                wanted_dist2[inst.def] = std::min(wanted_dist2[inst.def], *dist2);
            } else {
                push_draw(i);
            }
        }
    }

    std::vector<std::pair<float, size_t>> requests;
    for (size_t def = 0; def < slots.size(); ++def) {
        if (wanted_dist2[def] < 1e29f && slots[def].state == SlotState::Unloaded) {
            requests.push_back({wanted_dist2[def], def});
        }
    }
    std::sort(requests.begin(), requests.end());

    auto start_time = std::chrono::steady_clock::now();
    for (const auto& [d2, def] : requests) {
        load_def(world, gpu, def);
        auto elapsed = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start_time).count();
        if (elapsed > budget_ms) break;
    }

    return draws;
}

bool is_traffic_light(std::string_view model) {
    auto starts_with_ci = [](std::string_view str, std::string_view prefix) {
        if (str.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(str[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) return false;
        }
        return true;
    };
    auto eq_ci = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
        }
        return true;
    };
    return starts_with_ci(model, "trafficlight") ||
           starts_with_ci(model, "mtraffic") ||
           eq_ci(model, "vgsstriptlights1");
}

std::vector<Light> frame_lights(
    const Streamer& s,
    std::span<const DrawCmd> draws,
    const Vec3& eye,
    size_t max_count,
    const std::vector<bool>& skip
) {
    struct DistLight {
        float dist_sq;
        Light light;
    };

    std::vector<DistLight> out;
    for (const auto& d : draws) {
        if (!skip.empty() && d.def < skip.size() && skip[d.def]) continue;
        if (d.def >= s.lights.size()) continue;

        for (const auto& l : s.lights[d.def]) {
            Vec3 w = xform_mat(d.mat, l.pos);
            float dx = w.x - eye.x;
            float dy = w.y - eye.y;
            float dz = w.z - eye.z;
            float dist_sq = dx * dx + dy * dy + dz * dz;
            if (dist_sq < 500.0f * 500.0f) {
                out.push_back({dist_sq, Light{w, l.color, l.corona}});
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const DistLight& a, const DistLight& b) {
        return a.dist_sq < b.dist_sq;
    });

    if (out.size() > max_count) {
        out.resize(max_count);
    }

    std::vector<Light> res;
    res.reserve(out.size());
    for (auto& item : out) {
        res.push_back(std::move(item.light));
    }
    return res;
}

}
