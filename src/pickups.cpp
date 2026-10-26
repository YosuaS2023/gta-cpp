#include "sa/pickups.hpp"
#include "sa/dat.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cstring>
#include <cmath>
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

struct ScmArg {
    bool is_float = false;
    int32_t i = 0;
    float f = 0.0f;
};

static std::optional<ScmArg> read_scm_arg(std::span<const uint8_t> d, size_t& o) {
    if (o >= d.size()) return std::nullopt;
    uint8_t t = d[o++];
    switch (t) {
        case 1: { // 32-bit signed int
            if (o + 4 > d.size()) return std::nullopt;
            int32_t val = 0;
            std::memcpy(&val, &d[o], 4);
            o += 4;
            return ScmArg{.is_float = false, .i = val, .f = 0.0f};
        }
        case 4: { // 8-bit signed int
            if (o + 1 > d.size()) return std::nullopt;
            int8_t val = static_cast<int8_t>(d[o++]);
            return ScmArg{.is_float = false, .i = static_cast<int32_t>(val), .f = 0.0f};
        }
        case 5: { // 16-bit signed int
            if (o + 2 > d.size()) return std::nullopt;
            int16_t val = 0;
            std::memcpy(&val, &d[o], 2);
            o += 2;
            return ScmArg{.is_float = false, .i = static_cast<int32_t>(val), .f = 0.0f};
        }
        case 6: { // 32-bit float
            if (o + 4 > d.size()) return std::nullopt;
            float val = 0.0f;
            std::memcpy(&val, &d[o], 4);
            o += 4;
            return ScmArg{.is_float = true, .i = 0, .f = val};
        }
        default:
            return std::nullopt; // Variables or other script tokens
    }
}

std::vector<std::string> scm_models(std::span<const uint8_t> d) {
    auto read_u32 = [&](size_t o) -> std::optional<uint32_t> {
        if (o + 4 > d.size()) return std::nullopt;
        uint32_t v = 0;
        std::memcpy(&v, &d[o], 4);
        return v;
    };

    auto s2_opt = read_u32(3);
    if (!s2_opt) return {};
    size_t s2 = *s2_opt;

    auto n_opt = read_u32(s2 + 8);
    if (!n_opt) return {};
    size_t n = std::min<size_t>(*n_opt, 4096);

    std::vector<std::string> models;
    models.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        size_t start = s2 + 12 + i * 24;
        if (start + 24 > d.size()) break;
        size_t len = 0;
        while (len < 24 && d[start + len] != 0) {
            len++;
        }
        std::string s(reinterpret_cast<const char*>(&d[start]), len);
        models.push_back(to_lower(s));
    }
    return models;
}

std::vector<std::tuple<PickupKind, Vec3, bool>> parse_scm(std::span<const uint8_t> d) {
    auto names = scm_models(d);
    std::vector<std::tuple<PickupKind, Vec3, bool>> out;

    auto is_valid_pos = [](Vec3 p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
               std::abs(p.x) < 4000.0f && std::abs(p.y) < 4000.0f && std::abs(p.z) < 4000.0f &&
               (p.x != 0.0f || p.y != 0.0f);
    };

    if (d.size() < 2) return out;
    size_t limit = d.size() - 2;
    for (size_t i = 0; i <= limit; ++i) {
        uint16_t op = static_cast<uint16_t>(d[i]) | (static_cast<uint16_t>(d[i + 1]) << 8);
        size_t o = i + 2;
        if (op == 0x0213) {
            auto a1 = read_scm_arg(d, o);
            auto a2 = read_scm_arg(d, o);
            auto a3 = read_scm_arg(d, o);
            auto a4 = read_scm_arg(d, o);
            auto a5 = read_scm_arg(d, o);
            if (!a1 || a1->is_float || !a2 || a2->is_float ||
                !a3 || !a3->is_float || !a4 || !a4->is_float || !a5 || !a5->is_float) continue;

            int32_t m = a1->i;
            int32_t ty = a2->i;
            Vec3 pos{a3->f, a4->f, a5->f};
            if (!is_valid_pos(pos) || (ty != 2 && ty != 3 && ty != 15)) continue;

            PickupKind kind;
            if (m < 0) {
                size_t name_idx = static_cast<size_t>(-m);
                if (name_idx >= names.size()) continue;
                const std::string& n = names[name_idx];
                if (n == "health") kind = PickupKind{.type = PickupType::Health};
                else if (n == "bodyarmour") kind = PickupKind{.type = PickupType::Armour};
                else if (n == "bribe") kind = PickupKind{.type = PickupType::Bribe};
                else if (n == "info") kind = PickupKind{.type = PickupType::Info};
                else kind = PickupKind{.type = PickupType::Other, .other = n};
            } else if (m >= 321 && m <= 372) {
                kind = PickupKind{.type = PickupType::Weapon, .model_id = m, .ammo = 1};
            } else {
                kind = PickupKind{.type = PickupType::Other, .other = std::to_string(m)};
            }
            out.push_back({kind, pos, ty != 3});
        } else if (op == 0x032B) {
            auto a1 = read_scm_arg(d, o);
            auto a2 = read_scm_arg(d, o);
            auto a3 = read_scm_arg(d, o);
            auto a4 = read_scm_arg(d, o);
            auto a5 = read_scm_arg(d, o);
            auto a6 = read_scm_arg(d, o);
            if (!a1 || a1->is_float || !a2 || a2->is_float || !a3 || a3->is_float ||
                !a4 || !a4->is_float || !a5 || !a5->is_float || !a6 || !a6->is_float) continue;

            int32_t m = a1->i;
            int32_t ty = a2->i;
            int32_t ammo = a3->i;
            Vec3 pos{a4->f, a5->f, a6->f};
            if (!is_valid_pos(pos) || m < 321 || m > 372) continue;

            PickupKind kind{
                .type = PickupType::Weapon,
                .model_id = m,
                .ammo = static_cast<uint32_t>(std::clamp(ammo, 1, 9999))
            };
            out.push_back({kind, pos, ty != 3});
        }
    }

    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return std::get<1>(a).x < std::get<1>(b).x;
    });

    auto it = std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return std::get<0>(a) == std::get<0>(b) &&
               std::abs(std::get<1>(a).x - std::get<1>(b).x) < 0.5f &&
               std::abs(std::get<1>(a).y - std::get<1>(b).y) < 0.5f;
    });
    out.erase(it, out.end());
    return out;
}

Pickups Pickups::load(World& world, GlGpu& gpu) {
    auto scm_path = resolve_path(world.root, "data/script/main.scm");
    if (!scm_path || !std::filesystem::exists(*scm_path)) {
        return Pickups{};
    }
    std::ifstream scm_file(*scm_path, std::ios::binary);
    if (!scm_file.is_open()) return Pickups{};
    std::vector<uint8_t> scm_data((std::istreambuf_iterator<char>(scm_file)), std::istreambuf_iterator<char>());
    auto found = parse_scm(scm_data);

    std::unordered_map<int32_t, std::pair<std::string, std::string>> weap;
    auto ide_path = resolve_path(world.root, "data/default.ide");
    if (ide_path && std::filesystem::exists(*ide_path)) {
        std::ifstream ide_file(*ide_path, std::ios::binary);
        if (ide_file.is_open()) {
            std::string line;
            std::string sec;
            while (std::getline(ide_file, line)) {
                size_t comment_pos = line.find('#');
                if (comment_pos != std::string::npos) line = line.substr(0, comment_pos);
                while (!line.empty() && (line.back() == '\r' || std::isspace(static_cast<unsigned char>(line.back())))) line.pop_back();
                size_t start = 0;
                while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) start++;
                if (start >= line.size()) continue;
                std::string trimmed = line.substr(start);
                std::string low = to_lower(trimmed);
                if (sec.empty()) {
                    sec = low;
                    continue;
                }
                if (low == "end") {
                    sec.clear();
                    continue;
                }
                if (sec == "weap") {
                    std::vector<std::string> f;
                    size_t p = 0;
                    while (p < trimmed.size()) {
                        size_t comma = trimmed.find(',', p);
                        if (comma == std::string::npos) comma = trimmed.size();
                        std::string token = trimmed.substr(p, comma - p);
                        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front()))) token.erase(token.begin());
                        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back()))) token.pop_back();
                        f.push_back(token);
                        p = comma + 1;
                    }
                    if (f.size() >= 3) {
                        try {
                            int32_t id = std::stoi(f[0]);
                            std::string m_name = to_lower(f[1]);
                            std::string t_name = to_lower(f[2]);
                            weap[id] = {m_name, t_name};
                        } catch (...) {}
                    }
                }
            }
        }
    }

    std::unordered_map<std::string, uint32_t> cache;
    auto build_model = [&](std::string_view model, std::string_view txd) -> uint32_t {
        std::string m_key = to_lower(model);
        auto it = cache.find(m_key);
        if (it != cache.end()) return it->second;
        uint32_t handle = 0;
        auto dff_bytes = world.read_file(m_key + ".dff");
        if (dff_bytes) {
            auto m_opt = parse_dff(*dff_bytes);
            if (m_opt) {
                std::vector<std::pair<std::string, uint32_t>> hs;
                auto txd_bytes = world.read_file(to_lower(txd) + ".txd");
                if (txd_bytes) {
                    auto imgs = parse_txd(*txd_bytes);
                    if (imgs) {
                        for (const auto& img : *imgs) {
                            hs.push_back({img.name, gpu.texture(img)});
                        }
                    }
                }
                std::vector<std::vector<uint32_t>> tex;
                tex.resize(m_opt->geoms.size());
                for (size_t g = 0; g < m_opt->geoms.size(); ++g) {
                    tex[g].resize(m_opt->geoms[g].materials.size(), 0);
                    for (size_t mat = 0; mat < m_opt->geoms[g].materials.size(); ++mat) {
                        if (m_opt->geoms[g].materials[mat].texture.has_value()) {
                            std::string want = to_lower(*m_opt->geoms[g].materials[mat].texture);
                            for (const auto& [tex_name, thandle] : hs) {
                                if (to_lower(tex_name) == want) {
                                    tex[g][mat] = thandle;
                                    break;
                                }
                            }
                        }
                    }
                }
                handle = gpu.model(*m_opt, tex);
            }
        }
        cache[m_key] = handle;
        return handle;
    };

    std::vector<Pickup> list;
    for (auto& [kind, pos, respawn] : found) {
        std::string model;
        std::string txd;
        if (kind.type == PickupType::Weapon) {
            auto wit = weap.find(kind.model_id);
            if (wit == weap.end()) continue;
            model = wit->second.first;
            txd = wit->second.second;
        } else if (kind.type == PickupType::Health) {
            model = "health"; txd = "health";
        } else if (kind.type == PickupType::Armour) {
            model = "bodyarmour"; txd = "bodyarmour";
        } else if (kind.type == PickupType::Bribe) {
            model = "bribe"; txd = "bribe";
        } else if (kind.type == PickupType::Info) {
            model = "info"; txd = "info";
        } else {
            continue;
        }

        for (const auto& d : world.defs) {
            if (to_lower(d.model) == model) {
                txd = d.txd;
                break;
            }
        }
        uint32_t h = build_model(model, txd);
        list.push_back(Pickup{
            .kind = kind,
            .pos = pos,
            .respawn = respawn,
            .model = h,
            .taken = 0.0f
        });
    }

    uint32_t money_model = build_model("money", "dyn_cash");
    uint32_t ped_gun_model = 0;
    auto pgit = weap.find(346);
    if (pgit != weap.end()) {
        ped_gun_model = build_model(pgit->second.first, pgit->second.second);
    }

    size_t with_models = 0;
    for (const auto& p : list) if (p.model != 0) with_models++;
    std::cout << "pickups: " << list.size() << " from main.scm (" << with_models << " with models)\n";

    Pickups res;
    res.list = std::move(list);
    res.time = 0.0f;
    res.money_model = money_model;
    res.ped_gun_model = ped_gun_model;
    return res;
}

std::vector<Collected> Pickups::update(Vec3 feet, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f ||
        !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) {
        return {};
    }

    time += dt;
    std::vector<Collected> got;

    for (auto& p : list) {
        if (p.taken > 0.0f) {
            if (p.respawn) p.taken -= dt;
            continue;
        }
        float dx = p.pos.x - feet.x;
        float dy = p.pos.y - feet.y;
        float dz = std::abs(p.pos.z - feet.z);
        if (dx * dx + dy * dy > 1.4f * 1.4f || dz > 2.2f) continue;

        Collected c;
        if (p.kind.type == PickupType::Health) {
            c.type = PickupType::Health;
        } else if (p.kind.type == PickupType::Armour) {
            c.type = PickupType::Armour;
        } else if (p.kind.type == PickupType::Bribe) {
            c.type = PickupType::Bribe;
        } else if (p.kind.type == PickupType::Weapon) {
            c.type = PickupType::Weapon;
            c.model_id = p.kind.model_id;
            c.ammo = p.kind.ammo;
        } else if (p.kind.type == PickupType::Money) {
            c.type = PickupType::Money;
            c.money = p.kind.money;
        } else {
            continue;
        }

        p.taken = p.respawn ? 30.0f : std::numeric_limits<float>::infinity();
        got.push_back(c);
    }

    auto it = std::remove_if(list.begin(), list.end(), [](const Pickup& p) {
        return p.kind.type == PickupType::Money && p.taken > 0.0f;
    });
    list.erase(it, list.end());

    return got;
}

void Pickups::drop_money(Vec3 pos, uint32_t amount) {
    if (amount == 0 || !std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
        return;
    }

    size_t money_count = 0;
    for (const auto& p : list) {
        if (p.kind.type == PickupType::Money) money_count++;
    }
    if (money_count >= 64) {
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it->kind.type == PickupType::Money) {
                list.erase(it);
                break;
            }
        }
    }

    list.push_back(Pickup{
        .kind = PickupKind{.type = PickupType::Money, .money = amount},
        .pos = pos,
        .respawn = false,
        .model = money_model,
        .taken = 0.0f
    });
}

void Pickups::drop_ped_gun(Vec3 pos) {
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
        return;
    }

    list.push_back(Pickup{
        .kind = PickupKind{.type = PickupType::Weapon, .model_id = 346, .ammo = 17},
        .pos = pos,
        .respawn = false,
        .model = ped_gun_model,
        .taken = 0.0f
    });
}

void Pickups::draw(Vec3 eye) const {
#ifdef _WIN32
    float spin = std::fmod(time * 120.0f, 360.0f);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glMatrixMode(GL_MODELVIEW);

    for (const auto& p : list) {
        if (p.taken > 0.0f || p.model == 0) continue;
        float dx = p.pos.x - eye.x;
        float dy = p.pos.y - eye.y;
        if (dx * dx + dy * dy > 150.0f * 150.0f) continue;

        glPushMatrix();
        glTranslatef(p.pos.x, p.pos.y, p.pos.z + 0.25f + 0.1f * std::sin(time * 2.0f));
        glRotatef(spin, 0.0f, 0.0f, 1.0f);
        glCallList(p.model);
        glPopMatrix();
    }
#else
    (void)eye;
#endif
}

}
