#include "sa/combat.hpp"
#include "sa/car.hpp"
#include "sa/dat.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"

#include <windows.h>
#include <GL/gl.h>

#include <sstream>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>

namespace sa {

namespace {

static std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream f(path);
    if (!f.is_open()) return {};
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static float melee_damage(std::string_view group) {
    if (group == "UNARMED") return 10.0f;
    if (group == "BBALLBAT") return 16.0f;
    if (group == "KNIFE") return 22.0f;
    if (group == "SWORD") return 30.0f;
    if (group == "CHAINSAW") return 45.0f;
    return 6.0f;
}

}

std::vector<Weapon> parse_weapons(std::string_view text) {
    std::unordered_map<std::string, std::array<uint32_t, 4>> aim_reload;
    std::istringstream stream_offsets{std::string(text)};
    std::string line;

    while (std::getline(stream_offsets, line)) {
        std::istringstream ls{line};
        std::vector<std::string> fields;
        std::string token;
        while (ls >> token) fields.push_back(token);

        if (fields.size() >= 10 && fields[0] == "%") {
            try {
                uint32_t c0 = static_cast<uint32_t>(std::stoul(fields[6]));
                uint32_t c1 = static_cast<uint32_t>(std::stoul(fields[8]));
                uint32_t c2 = static_cast<uint32_t>(std::stoul(fields[7]));
                uint32_t c3 = static_cast<uint32_t>(std::stoul(fields[9]));
                aim_reload[fields[1]] = {c0, c1, c2, c3};
            } catch (...) {}
        }
    }

    std::vector<Weapon> out;
    out.push_back(Weapon{
        "FIST", 1.6f, -1, 0, 8.0f, 0.45f, 1, 0.0f,
        Vec3{0.0f, 0.0f, 0.0f}, false, 1.0f, 1.4f, 0
    });

    std::istringstream stream_guns{std::string(text)};
    while (std::getline(stream_guns, line)) {
        std::istringstream ls{line};
        std::vector<std::string> fields;
        std::string token;
        while (ls >> token) fields.push_back(token);

        if (fields.size() >= 9 && fields[2] == "MELEE" &&
            !fields[0].starts_with("#") && !fields[0].starts_with("$")) {
            try {
                int32_t id = std::stoi(fields[5]);
                if (id >= 0) {
                    uint8_t slot = static_cast<uint8_t>(std::stoul(fields[7]));
                    out.push_back(Weapon{
                        fields[1], 1.6f, id, 0, melee_damage(fields[8]), 0.45f, 1, 0.0f,
                        Vec3{0.0f, 0.0f, 0.0f}, false, 1.0f, 1.4f, slot
                    });
                }
            } catch (...) {}
            continue;
        }

        if (fields.size() >= 22 && fields[0] == "$") {
            if (fields[2] != "INSTANT_HIT") continue;
            try {
                int skill = std::stoi(fields[14]);
                if (skill != 1) continue;

                std::string name = fields[1];
                float range = std::max(10.0f, std::stof(fields[4]));
                int32_t model_id = std::stoi(fields[5]);
                uint8_t slot = static_cast<uint8_t>(std::stoul(fields[7]));
                uint32_t clip = static_cast<uint32_t>(std::stoul(fields[9]));
                float damage = std::stof(fields[10]);
                Vec3 fire_offset{std::stof(fields[11]), std::stof(fields[12]), std::stof(fields[13])};
                float accuracy = std::clamp(std::stof(fields[16]), 0.25f, 2.0f);
                float move_speed = std::clamp(std::stof(fields[17]), 0.5f, 1.5f);

                float f18 = std::stof(fields[18]);
                float f19 = std::stof(fields[19]);
                float frames = std::max(2.0f, f19 - f18);
                float interval = std::clamp(frames / 30.0f, 0.06f, 1.5f);

                bool shotgun = (name.find("SHOTGUN") != std::string::npos || name == "SAWNOFF" || name == "SPAS12");
                uint32_t pellets = 1;
                if (name == "SPAS12") pellets = 4;
                else if (shotgun) pellets = 15;

                float spread = shotgun ? 0.05f : (0.012f / accuracy);

                uint32_t flags = 0;
                if (fields.size() > 25) {
                    try { flags = static_cast<uint32_t>(std::stoul(fields[25], nullptr, 16)); } catch (...) {}
                }

                uint32_t reload_ms = 400;
                if (flags & 0x1000) {
                    reload_ms = (flags & 0x800) ? 2000 : 1000;
                } else if (flags & 0x8000) {
                    reload_ms = 1000;
                } else {
                    auto it = aim_reload.find(fields[8]);
                    if (it != aim_reload.end()) {
                        for (uint32_t cue : it->second) {
                            uint32_t time = cue + 100;
                            if (time > 400) {
                                reload_ms = time;
                                break;
                            }
                        }
                    }
                }
                float reload_time = static_cast<float>(reload_ms) / 1000.0f;

                bool auto_fire = (name == "M4" || name == "AK47" || name == "MICRO_UZI" ||
                                  name == "MP5" || name == "TEC9" || name == "MINIGUN");

                out.push_back(Weapon{
                    name, range, model_id, clip, damage, interval, pellets, spread,
                    fire_offset, auto_fire, move_speed, reload_time, slot
                });
            } catch (...) {}
        }
    }
    return out;
}

std::unordered_map<int32_t, std::pair<std::string, std::string>> parse_weapon_models(std::string_view default_ide_text) {
    std::unordered_map<int32_t, std::pair<std::string, std::string>> out;
    std::istringstream stream{std::string(default_ide_text)};
    std::string line;
    std::string section;

    while (std::getline(stream, line)) {
        size_t hash_pos = line.find('#');
        if (hash_pos != std::string::npos) line = line.substr(0, hash_pos);
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        size_t end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        std::string low = to_lower(line);
        if (section.empty()) {
            section = low;
            continue;
        }
        if (low == "end") {
            section.clear();
            continue;
        }
        if (section != "weap") continue;

        std::istringstream ls{line};
        std::string token;
        std::vector<std::string> parts;
        while (std::getline(ls, token, ',')) {
            size_t s = token.find_first_not_of(" \t\r\n");
            size_t e = token.find_last_not_of(" \t\r\n");
            if (s != std::string::npos && e != std::string::npos) {
                parts.push_back(token.substr(s, e - s + 1));
            }
        }
        if (parts.size() >= 3) {
            try {
                int32_t id = std::stoi(parts[0]);
                out[id] = {to_lower(parts[1]), to_lower(parts[2])};
            } catch (...) {}
        }
    }
    return out;
}

float blast_strength(
    const Vec3& origin,
    const Vec3& target,
    float radius,
    const std::function<bool(const Vec3&, const Vec3&, float)>& blocked
) {
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        !std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z) ||
        !std::isfinite(radius) || radius <= 0.0f) {
        return 0.0f;
    }
    Vec3 delta{target.x - origin.x, target.y - origin.y, target.z - origin.z};
    float dist = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    if (dist >= radius) return 0.0f;
    if (dist > 0.1f) {
        Vec3 dir{delta.x / dist, delta.y / dist, delta.z / dist};
        Vec3 start{origin.x + dir.x * 0.05f, origin.y + dir.y * 0.05f, origin.z + dir.z * 0.05f};
        if (blocked && blocked(start, dir, dist - 0.1f)) return 0.0f;
    }
    return std::min(1.0f, 2.0f * (radius - dist) / radius);
}

float Explosion::damage_at(const Phys& phys, const World& world, const Vec3& target) const {
    auto blocked = [&](const Vec3& o, const Vec3& d, float len) -> bool {
        return phys.raycast(world, o, d, len).has_value();
    };
    return blast_strength(pos, target, radius, blocked) * 250.0f;
}

std::optional<float> ray_sphere(const Vec3& o, const Vec3& d, const Vec3& center, float radius) {
    Vec3 v{o.x - center.x, o.y - center.y, o.z - center.z};
    float b = v.x * d.x + v.y * d.y + v.z * d.z;
    float c = (v.x * v.x + v.y * v.y + v.z * v.z) - radius * radius;
    float disc = b * b - c;
    if (disc < 0.0f) return std::nullopt;
    float t = -b - std::sqrt(disc);
    if (t >= 0.0f) return t;
    return std::nullopt;
}

Combat Combat::load(World& world, GlGpu& gpu) {
    Combat c;
    std::string w_dat;
    if (auto p = resolve_path(world.root, "data/weapon.dat")) {
        w_dat = read_text_file(*p);
    }
    c.weapons = parse_weapons(w_dat);

    std::string def_ide;
    if (auto p = resolve_path(world.root, "data/default.ide")) {
        def_ide = read_text_file(*p);
    }
    auto wm = parse_weapon_models(def_ide);

    c.models.resize(c.weapons.size(), 0);
    c.icons.resize(c.weapons.size(), 0);

    for (size_t i = 0; i < c.weapons.size(); ++i) {
        const auto& w = c.weapons[i];
        if (w.model_id < 0) continue;
        auto it = wm.find(w.model_id);
        if (it == wm.end()) continue;

        std::string dff_name = it->second.first + ".dff";
        std::string txd_name = it->second.second + ".txd";

        auto dff_data = world.read_file(dff_name);
        auto txd_data = world.read_file(txd_name);

        if (dff_data && txd_data) {
            auto atomics_res = dff_atomics(*dff_data);
            if (atomics_res) {
                Model model;
                for (auto& atom : atomics_res->first) {
                    if (to_lower(atom.name).find("gunflash") != std::string::npos) continue;
                    transform(atom.geom, atom.matrix);
                    model.geoms.push_back(std::move(atom.geom));
                }

                auto imgs = parse_txd(*txd_data);
                std::unordered_map<std::string, uint32_t> handles;
                if (imgs) {
                    for (const auto& img : *imgs) {
                        std::string lname = to_lower(img.name);
                        uint32_t tex_id = gpu.texture(img);
                        handles[lname] = tex_id;
                        if (lname.ends_with("icon")) {
                            c.icons[i] = tex_id;
                        }
                    }
                }

                std::vector<std::vector<uint32_t>> tex_per_geom;
                for (const auto& g : model.geoms) {
                    std::vector<uint32_t> mat_tex;
                    for (const auto& mat : g.materials) {
                        uint32_t tid = 0;
                        if (mat.texture) {
                            auto hit = handles.find(to_lower(*mat.texture));
                            if (hit != handles.end()) tid = hit->second;
                        }
                        mat_tex.push_back(tid);
                    }
                    tex_per_geom.push_back(std::move(mat_tex));
                }
                c.models[i] = gpu.model(model, tex_per_geom);
            }
        }
    }

    if (auto p = resolve_path(world.root, "models/particle.txd")) {
        auto p_bytes = read_binary_file(*p);
        if (auto p_imgs = parse_txd(p_bytes)) {
            for (const auto& img : *p_imgs) {
                std::string lname = to_lower(img.name);
                if (lname == "gunflash3" || lname == "coronastar") {
                    c.flash_tex = gpu.texture(img);
                    break;
                }
            }
        }
    }

    c.owned = {0};
    c.ammo.resize(c.weapons.size(), 0);
    c.magazine.resize(c.weapons.size(), 0);
    c.current = 0;

    return c;
}

std::optional<std::string> Combat::give(int32_t model_id, uint32_t count) {
    auto it = std::find_if(weapons.begin(), weapons.end(), [&](const Weapon& w) {
        return w.model_id == model_id;
    });
    if (it == weapons.end()) return std::nullopt;
    size_t wi = std::distance(weapons.begin(), it);

    auto owned_it = std::find(owned.begin(), owned.end(), wi);
    if (owned_it == owned.end()) {
        auto slot_it = std::find_if(owned.begin(), owned.end(), [&](size_t old) {
            return weapons[old].slot == weapons[wi].slot;
        });
        if (slot_it != owned.end()) {
            size_t old = *slot_it;
            if (weapons[wi].slot >= 3 && weapons[wi].slot <= 5) {
                ammo[wi] = ammo[old];
            } else {
                ammo[wi] = 0;
            }
            ammo[old] = 0;
            magazine[old] = 0;
            *slot_it = wi;
        } else {
            owned.push_back(wi);
        }
    }

    ammo[wi] = std::min(99999u, ammo[wi] + count);
    magazine[wi] = std::min(ammo[wi], weapons[wi].clip);

    auto new_pos = std::find(owned.begin(), owned.end(), wi);
    current = std::distance(owned.begin(), new_pos);
    reload = 0.0f;

    std::string clean_name = weapons[wi].name;
    std::replace(clean_name.begin(), clean_name.end(), '_', ' ');
    return clean_name;
}

const Weapon& Combat::weapon() const {
    if (current < owned.size() && owned[current] < weapons.size()) {
        return weapons[owned[current]];
    }
    return weapons[0];
}

void Combat::cycle(int dir) {
    if (owned.empty()) return;
    int n = static_cast<int>(owned.size());
    int cur = static_cast<int>(current) + dir;
    cur = (cur % n + n) % n;
    current = static_cast<size_t>(cur);
    reload = 0.0f;
}

void Combat::reload_weapon() {
    if (reload > 0.0f) return;
    size_t wi = owned[current];
    if (weapons[wi].clip > 0 && magazine[wi] < weapons[wi].clip && ammo[wi] > magazine[wi]) {
        reload = weapons[wi].reload_time;
    }
}

void Combat::clear_inventory() {
    owned = {0};
    current = 0;
    std::fill(ammo.begin(), ammo.end(), 0);
    std::fill(magazine.begin(), magazine.end(), 0);
    reload = 0.0f;
}

std::string Combat::ammo_text() const {
    const auto& w = weapon();
    if (w.clip == 0) return w.name;
    std::string clean_name = w.name;
    std::replace(clean_name.begin(), clean_name.end(), '_', ' ');
    return clean_name + " " + std::to_string(ammo[owned[current]]);
}

std::string Combat::ammo_label() const {
    size_t wi = owned[current];
    if (weapons[wi].clip == 0) return "";
    if (reload > 0.0f) return "RELOADING";
    uint32_t reserve = (ammo[wi] >= magazine[wi]) ? (ammo[wi] - magazine[wi]) : 0;
    return std::to_string(reserve) + "-" + std::to_string(magazine[wi]);
}

uint32_t Combat::current_icon() const {
    if (current < owned.size() && owned[current] < icons.size()) {
        return icons[owned[current]];
    }
    return 0;
}

float Combat::rand_uniform() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed % 10000u) / 10000.0f - 0.5f;
}

Vec3 Combat::muzzle_from_matrix(const Mat4& m) const {
    Vec3 p = weapon().fire_offset;
    return Vec3{
        m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12],
        m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]
    };
}

Vec3 Combat::muzzle_position(const Vec3& hand, float yaw, float pitch) const {
    Vec3 p = weapon().fire_offset;
    float sy = std::sin(yaw), cy = std::cos(yaw);
    float sp = std::sin(pitch), cp = std::cos(pitch);
    float x = p.x * cp - p.z * sp;
    float z = p.x * sp + p.z * cp;
    return Vec3{
        hand.x + x * cy - p.y * sy,
        hand.y + x * sy + p.y * cy,
        hand.z + z
    };
}

void Combat::spawn_shell(const Vec3& muzzle, const Vec3& aim, const Vec3& right, const Vec3& up, uint8_t type) {
    Vec3 shell_pos = muzzle - aim * 0.15f + right * 0.08f + up * 0.05f;
    Vec3 shell_vel = right * (2.2f + (rand_uniform() + 0.5f) * 0.8f) +
                     up * (1.6f + (rand_uniform() + 0.5f) * 0.6f) -
                     aim * (0.3f + (rand_uniform() + 0.5f) * 0.3f);
    Vec3 shell_rot{(rand_uniform() + 0.5f) * 6.28f, (rand_uniform() + 0.5f) * 6.28f, 0.0f};
    Vec3 rot_vel{rand_uniform() * 25.0f, rand_uniform() * 25.0f, rand_uniform() * 25.0f};
    shells.push_back(ShellCasing{shell_pos, shell_vel, shell_rot, rot_vel, 2.5f, type});
}

std::optional<std::string> Combat::fire(
    const Phys& phys,
    const World& world,
    std::vector<Car>& cars,
    const Vec3& muzzle,
    const Vec3& aim,
    bool held,
    bool pressed,
    const std::optional<Vec3>& right_dir,
    const std::optional<Vec3>& up_dir
) {
    if (cooldown > 0.0f || reload > 0.0f) return std::nullopt;
    if (!std::isfinite(muzzle.x) || !std::isfinite(muzzle.y) || !std::isfinite(muzzle.z) ||
        !std::isfinite(aim.x) || !std::isfinite(aim.y) || !std::isfinite(aim.z)) return std::nullopt;

    const auto& w = weapon();
    if (!(pressed || (held && (w.auto_fire || w.clip > 0)))) return std::nullopt;

    size_t wi = owned[current];
    if (w.clip > 0) {
        if (ammo[wi] == 0) return std::nullopt;
        if (magazine[wi] == 0) {
            reload_weapon();
            return std::nullopt;
        }
        ammo[wi]--;
        magazine[wi]--;
    }

    cooldown = w.interval;
    shots++;
    std::optional<std::string> msg;

    for (uint32_t pellet = 0; pellet < w.pellets; ++pellet) {
        float s = w.spread;
        Vec3 v{
            aim.x + rand_uniform() * s * 2.0f,
            aim.y + rand_uniform() * s * 2.0f,
            aim.z + rand_uniform() * s * 2.0f
        };
        float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (l < 1e-6f) l = 1.0f;
        Vec3 d{v.x / l, v.y / l, v.z / l};

        float end = phys.raycast(world, muzzle, d, w.range).value_or(w.range);
        std::optional<size_t> hit_car;

        for (size_t i = 0; i < cars.size(); ++i) {
            if (auto t = cars[i].ray_body(muzzle, d, end)) {
                if (*t < end) {
                    end = *t;
                    hit_car = i;
                }
            }
        }

        Vec3 hit_pt{muzzle.x + d.x * end, muzzle.y + d.y * end, muzzle.z + d.z * end};
        if (w.model_id >= 0) {
            effects.push_back(Effect{0, muzzle, hit_pt, 0.06f});
            for (int k = 0; k < 6; ++k) {
                Vec3 spark_v = -1.0f * d + Vec3{rand_uniform() * 1.5f, rand_uniform() * 1.5f, rand_uniform() * 1.5f + 0.5f};
                effects.push_back(Effect{4, hit_pt, spark_v, 0.22f + (rand_uniform() + 0.5f) * 0.12f});
            }
            effects.push_back(Effect{3, hit_pt, Vec3{0.0f, 0.0f, 0.0f}, 0.35f});
        }

        if (hit_car.has_value()) {
            auto& c = cars[*hit_car];
            if (c.health > 0.0f) {
                float mult = (w.model_id < 0) ? 0.1f : 0.15f;
                c.health = std::max(0.0f, c.health - w.damage * mult);
                if (c.health <= 0.0f) {
                    explode_car(cars, *hit_car, true);
                    msg = c.name + " destroyed";
                }
            }
        }
    }

    if (w.model_id >= 0) {
        effects.push_back(Effect{1, muzzle, aim, 0.05f});
        if (w.clip > 0) {
            Vec3 r = right_dir.value_or(Vec3{1.0f, 0.0f, 0.0f});
            Vec3 u = up_dir.value_or(Vec3{0.0f, 0.0f, 1.0f});
            uint8_t stype = 0;
            if (w.name.find("SHOTGUN") != std::string::npos || w.name == "SAWNOFF" || w.name == "SPAS12") {
                stype = 1;
            } else if (w.name == "M4" || w.name == "AK47" || w.name == "SNIPERRIFLE" || w.name == "COUNTRYRIFLE") {
                stype = 2;
            }
            spawn_shell(muzzle, aim, r, u, stype);
        }
    }

    return msg;
}

void Combat::explode_car(std::vector<Car>& cars, size_t index, bool player_caused) {
    if (index >= cars.size()) return;
    auto& c = cars[index];
    c.health = 0.0f;
    c.speed = 0.0f;
    Vec3 p{c.pos.x, c.pos.y, c.pos.z + 0.7f};
    pending_blasts.push_back(Explosion{p, 9.0f, player_caused});
    effects.push_back(Effect{2, p, Vec3{0.0f, 0.0f, 0.0f}, 1.2f});
    destroyed.push_back(index);
    destruction_events.push_back({static_cast<int32_t>(c.id), player_caused});
}

void Combat::update(std::vector<Car>& cars, float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;

    if (reload > 0.0f) {
        reload = std::max(0.0f, reload - dt);
        if (reload == 0.0f) {
            size_t wi = owned[current];
            magazine[wi] = std::min(ammo[wi], weapons[wi].clip);
        }
    }

    cooldown = std::max(0.0f, cooldown - dt);
    for (auto& s : shells) {
        s.pos += s.vel * dt;
        s.vel.z -= 11.0f * dt;
        s.rot += s.rot_vel * dt;
        s.t -= dt;
    }
    shells.erase(
        std::remove_if(shells.begin(), shells.end(), [](const ShellCasing& s) { return s.t <= 0.0f; }),
        shells.end()
    );

    for (auto& e : effects) e.t -= dt;
    effects.erase(
        std::remove_if(effects.begin(), effects.end(), [](const Effect& e) { return e.t <= 0.0f; }),
        effects.end()
    );

    for (size_t i = 0; i < cars.size(); ++i) {
        float h = cars[i].health;
        Vec3 p = cars[i].pos;
        if (h >= 40.0f || h <= 0.0f) continue;
        if (rand_uniform() + 0.5f < dt * 12.0f) {
            effects.push_back(Effect{3, Vec3{p.x, p.y, p.z + 1.2f}, Vec3{0.0f, 0.0f, 0.0f}, 1.5f});
        }
        if (h < 15.0f) {
            cars[i].health = std::max(0.0f, cars[i].health - 4.0f * dt);
            if (cars[i].health <= 0.0f) {
                explode_car(cars, i, true);
            }
        }
    }
}

void Combat::process_explosions(const Phys& phys, const World& world, std::vector<Car>& cars) {
    size_t next = 0;
    while (next < pending_blasts.size()) {
        Explosion blast = pending_blasts[next++];
        for (size_t i = 0; i < cars.size(); ++i) {
            if (cars[i].health <= 0.0f) continue;
            Vec3 target{cars[i].pos.x, cars[i].pos.y, cars[i].pos.z + 0.7f};
            float dmg = blast.damage_at(phys, world, target) * 0.44f;
            if (dmg <= 0.0f) continue;
            cars[i].health = std::max(0.0f, cars[i].health - dmg);
            if (cars[i].health == 0.0f) {
                explode_car(cars, i, blast.player_caused);
            }
        }
        blast_events.push_back(blast);
    }
    pending_blasts.clear();
}

std::vector<Explosion> Combat::take_explosions() {
    auto res = std::move(blast_events);
    blast_events.clear();
    return res;
}

std::vector<std::pair<int32_t, bool>> Combat::take_destructions() {
    auto res = std::move(destruction_events);
    destruction_events.clear();
    return res;
}

void Combat::draw(const std::optional<Mat4>& hand, const Vec3& right, const Vec3& up) const {
    if (hand.has_value()) {
        size_t wi = owned[current];
        if (wi < models.size() && models[wi] != 0) {
            glEnable(GL_TEXTURE_2D);
            glMatrixMode(GL_MODELVIEW);
            glPushMatrix();
            glMultMatrixf(hand->data());
            glCallList(models[wi]);
            glPopMatrix();
        }
    }

    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDisable(GL_TEXTURE_2D);

    glBegin(GL_LINES);
    for (const auto& e : effects) {
        if (e.kind == 0) {
            glColor4ub(255, 230, 150, 200);
            glVertex3f(e.a.x, e.a.y, e.a.z);
            glColor4ub(255, 200, 120, 40);
            glVertex3f(e.b.x, e.b.y, e.b.z);
        } else if (e.kind == 4) {
            float age = 0.34f - e.t;
            Vec3 cur = e.a + e.b * (age * 5.0f) + Vec3{0.0f, 0.0f, -4.9f * age * age};
            Vec3 prev = cur - e.b * (0.04f * 5.0f);
            uint8_t alpha = static_cast<uint8_t>(std::clamp(e.t / 0.34f * 255.0f, 0.0f, 255.0f));
            glColor4ub(255, 220, 80, alpha);
            glVertex3f(cur.x, cur.y, cur.z);
            glColor4ub(255, 130, 20, 0);
            glVertex3f(prev.x, prev.y, prev.z);
        }
    }
    glEnd();

    if (!shells.empty()) {
        glDisable(GL_TEXTURE_2D);
        for (const auto& s : shells) {
            glPushMatrix();
            glTranslatef(s.pos.x, s.pos.y, s.pos.z);
            glRotatef(s.rot.x * 57.29578f, 1.0f, 0.0f, 0.0f);
            glRotatef(s.rot.y * 57.29578f, 0.0f, 1.0f, 0.0f);
            glRotatef(s.rot.z * 57.29578f, 0.0f, 0.0f, 1.0f);

            float sx = 0.012f, sy = 0.035f, sz = 0.012f;
            if (s.type == 1) {
                glColor4ub(210, 40, 30, 255);
                sx = 0.018f; sy = 0.05f; sz = 0.018f;
            } else if (s.type == 2) {
                glColor4ub(235, 195, 70, 255);
                sx = 0.015f; sy = 0.045f; sz = 0.015f;
            } else {
                glColor4ub(220, 185, 60, 255);
            }

            glBegin(GL_QUADS);
            glVertex3f(-sx,  sy, -sz); glVertex3f( sx,  sy, -sz);
            glVertex3f( sx,  sy,  sz); glVertex3f(-sx,  sy,  sz);
            glVertex3f(-sx, -sy, -sz); glVertex3f( sx, -sy, -sz);
            glVertex3f( sx, -sy,  sz); glVertex3f(-sx, -sy,  sz);
            glVertex3f(-sx, -sy,  sz); glVertex3f( sx, -sy,  sz);
            glVertex3f( sx,  sy,  sz); glVertex3f(-sx,  sy,  sz);
            glVertex3f(-sx, -sy, -sz); glVertex3f(-sx,  sy, -sz);
            glVertex3f( sx,  sy, -sz); glVertex3f( sx, -sy, -sz);
            glEnd();
            glPopMatrix();
        }
    }

    if (flash_tex != 0) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, flash_tex);
    }

    glBegin(GL_QUADS);
    for (const auto& e : effects) {
        if (e.kind == 0 || e.kind == 4) continue;
        float size = 0.35f;
        uint8_t cr = 255, cg = 220, cb = 140, ca = 255;
        Vec3 r_quad = right;
        Vec3 u_quad = up;

        if (e.kind == 1) {
            size = 0.35f;
            cr = 255; cg = 220; cb = 140; ca = 255;
            float angle = std::fmod(e.a.x * 37.0f + e.a.y * 73.0f, 6.28318f);
            float cos_a = std::cos(angle);
            float sin_a = std::sin(angle);
            r_quad = right * cos_a + up * sin_a;
            u_quad = -1.0f * right * sin_a + up * cos_a;
        } else if (e.kind == 2) {
            size = 2.0f + (1.2f - e.t) * 9.0f;
            cr = 255;
            cg = static_cast<uint8_t>(std::clamp(150.0f * e.t, 0.0f, 255.0f));
            cb = 40;
            ca = static_cast<uint8_t>(std::clamp(200.0f * std::min(e.t, 1.0f), 0.0f, 255.0f));
        } else {
            size = 1.0f + (1.5f - e.t) * 1.5f;
            cr = 60; cg = 60; cb = 60;
            ca = static_cast<uint8_t>(std::clamp(90.0f * e.t / 1.5f, 0.0f, 255.0f));
        }

        Vec3 c = e.a;
        if (e.kind == 3) {
            c.z += (1.5f - e.t) * 2.0f;
        }

        glColor4ub(cr, cg, cb, ca);
        float coords[4][4] = {
            {0.0f, 0.0f, -1.0f, -1.0f},
            {1.0f, 0.0f,  1.0f, -1.0f},
            {1.0f, 1.0f,  1.0f,  1.0f},
            {0.0f, 1.0f, -1.0f,  1.0f}
        };
        for (auto& pt : coords) {
            glTexCoord2f(pt[0], pt[1]);
            glVertex3f(
                c.x + (r_quad.x * pt[2] + u_quad.x * pt[3]) * size,
                c.y + (r_quad.y * pt[2] + u_quad.y * pt[3]) * size,
                c.z + (r_quad.z * pt[2] + u_quad.z * pt[3]) * size
            );
        }
    }
    glEnd();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
}

}
