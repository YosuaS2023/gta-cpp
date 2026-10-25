#include "sa/car.hpp"
#include "sa/dat.hpp"
#include "sa/gl.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>

namespace sa {

static std::string read_file_string(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return "";
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    f.seekg(0, std::ios::end);
    size_t sz = static_cast<size_t>(f.tellg());
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(sz);
    f.read(reinterpret_cast<char*>(buf.data()), sz);
    return buf;
}

static bool str_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::string to_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

Vec3 Car::forward() const {
    float cp = std::cos(pitch);
    return Vec3{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
}

Vec3 Car::right() const {
    return Vec3{std::sin(yaw), -std::cos(yaw), 0.0f};
}

Vec3 Car::up() const {
    Vec3 f = forward();
    Vec3 r = right();
    return Vec3{
        r.y * f.z - r.z * f.y,
        r.z * f.x - r.x * f.z,
        r.x * f.y - r.y * f.x
    };
}

Mat4 Car::matrix() const {
    float a = yaw - (3.14159265f * 0.5f);
    float ca = std::cos(a), sa = std::sin(a);
    float cp = std::cos(pitch), sp = std::sin(pitch);
    float cr = std::cos(roll), sr = std::sin(roll);

    Vec3 x{ca * cr - sa * sp * sr, sa * cr + ca * sp * sr, -cp * sr};
    Vec3 y{-sa * cp, ca * cp, sp};
    Vec3 z{ca * sr + sa * sp * cr, sa * sr - ca * sp * cr, cp * cr};

    Mat4 m;
    m.m[0] = x.x;
    m.m[1] = x.y;
    m.m[2] = x.z;
    m.m[3] = 0.0f;

    m.m[4] = y.x;
    m.m[5] = y.y;
    m.m[6] = y.z;
    m.m[7] = 0.0f;

    m.m[8] = z.x;
    m.m[9] = z.y;
    m.m[10] = z.z;
    m.m[11] = 0.0f;

    m.m[12] = pos.x;
    m.m[13] = pos.y;
    m.m[14] = pos.z;
    m.m[15] = 1.0f;
    return m;
}

void Car::step(const Phys& phys, const World& world, float throttle, float steer_input, bool handbrake, float dt) {
    if (dt <= 0.0f) return;
    dt = std::min(dt, 0.1f);

    float max_steer = handling.steering_lock * (3.14159265f / 180.0f);
    float target_steer = steer_input * max_steer;
    steer += (target_steer - steer) * std::min(1.0f, 10.0f * dt);

    Vec3 f = forward();
    Vec3 r = right();
    Vec3 u = up();

    std::vector<SuspensionContact> contacts;
    contacts.reserve(model.wheels.size());

    float front_sum_z = 0.0f; int front_count = 0;
    float rear_sum_z = 0.0f;  int rear_count = 0;
    float left_sum_z = 0.0f;  int left_count = 0;
    float right_sum_z = 0.0f; int right_count = 0;
    float total_ground_z = 0.0f;
    int ground_contact_count = 0;

    for (size_t i = 0; i < model.wheels.size(); ++i) {
        const auto& w = model.wheels[i];
        float radius = model.radius_at(w.pos);
        Vec3 arm{
            r.x * w.pos.x + f.x * w.pos.y + u.x * w.pos.z,
            r.y * w.pos.x + f.y * w.pos.y + u.y * w.pos.z,
            r.z * w.pos.x + f.z * w.pos.y + u.z * w.pos.z
        };
        Vec3 w_world{pos.x + arm.x, pos.y + arm.y, pos.z + arm.z};

        float rest_len = std::max(0.45f, radius * 0.9f);
        float probe_up = std::max(0.35f, radius * 0.7f);
        auto hit = phys.ground_contact(world, {w_world.x, w_world.y, w_world.z + probe_up}, probe_up + rest_len + 0.35f);

        SuspensionContact sc;
        sc.arm = Vec3{w.pos.x - handling.centre_of_mass.x, w.pos.y - handling.centre_of_mass.y, w.pos.z - handling.centre_of_mass.z};
        sc.bias = (w.pos.y > 0.0f) ? handling.suspension_bias : (1.0f - handling.suspension_bias);

        if (hit && hit->height <= w_world.z + probe_up) {
            float dist = (w_world.z + probe_up) - hit->height;
            sc.compression = std::clamp(dist / (probe_up + rest_len), 0.0f, 1.0f);
            sc.normal = Vec3{0.0f, 0.0f, 1.0f};
            if (i < wheel_contacts.size()) {
                wheel_contacts[i] = true;
                wheel_compressions[i] = sc.compression;
            }
            ground_contact_count++;
            total_ground_z += hit->height;

            if (w.pos.y > 0.0f) {
                front_sum_z += hit->height;
                front_count++;
            } else {
                rear_sum_z += hit->height;
                rear_count++;
            }

            if (w.is_left || w.pos.x < 0.0f) {
                left_sum_z += hit->height;
                left_count++;
            } else {
                right_sum_z += hit->height;
                right_count++;
            }
        } else {
            sc.compression = 1.0f;
            sc.normal = Vec3{0.0f, 0.0f, 1.0f};
            if (i < wheel_contacts.size()) {
                wheel_contacts[i] = false;
                wheel_compressions[i] = 1.0f;
            }
        }
        contacts.push_back(sc);
    }

    grounded = (ground_contact_count >= 2);

    float wheel_ground_offset = 0.55f;
    if (!model.wheels.empty()) {
        float min_wheel_bottom = 0.0f;
        for (const auto& w : model.wheels) {
            float bottom = w.pos.z - model.radius_at(w.pos);
            if (bottom < min_wheel_bottom) min_wheel_bottom = bottom;
        }
        wheel_ground_offset = -min_wheel_bottom;
    }

    if (grounded) {
        float avg_ground_z = total_ground_z / static_cast<float>(ground_contact_count);
        float target_z = avg_ground_z + wheel_ground_offset;

        if (pos.z < target_z) {
            pos.z += (target_z - pos.z) * std::min(1.0f, 25.0f * dt);
            if (vertical_speed < 0.0f) vertical_speed = 0.0f;
        } else {
            float diff = pos.z - target_z;
            if (diff < 0.25f) {
                pos.z -= diff * std::min(1.0f, 20.0f * dt);
                vertical_speed = 0.0f;
            } else {
                vertical_speed -= 20.0f * dt;
                pos.z += vertical_speed * dt;
            }
        }

        float target_pitch = 0.0f;
        if (front_count > 0 && rear_count > 0) {
            float front_z = front_sum_z / static_cast<float>(front_count);
            float rear_z = rear_sum_z / static_cast<float>(rear_count);
            float wheelbase = std::max(1.5f, model.half.y * 1.6f);
            target_pitch = std::atan2(front_z - rear_z, wheelbase);
        }
        if (throttle > 0.0f && speed < handling.max_velocity) {
            target_pitch += handling.engine_acceleration * throttle * 0.0012f;
        } else if (throttle < 0.0f && speed > 0.5f) {
            target_pitch -= handling.brake_deceleration * (-throttle) * 0.0018f;
        }
        target_pitch = std::clamp(target_pitch, -0.25f, 0.25f);
        pitch += (target_pitch - pitch) * std::min(1.0f, 15.0f * dt);

        float target_roll = 0.0f;
        if (left_count > 0 && right_count > 0) {
            float left_z = left_sum_z / static_cast<float>(left_count);
            float right_z = right_sum_z / static_cast<float>(right_count);
            float track_width = std::max(1.2f, model.half.x * 1.6f);
            target_roll = std::atan2(right_z - left_z, track_width);
        }
        target_roll -= lateral_speed * 0.0035f;
        target_roll = std::clamp(target_roll, -0.20f, 0.20f);
        roll += (target_roll - roll) * std::min(1.0f, 15.0f * dt);

        if (throttle > 0.0f) {
            if (speed < handling.max_velocity) {
                speed += handling.engine_acceleration * throttle * dt;
            }
        } else if (throttle < 0.0f) {
            if (speed > 0.5f) {
                speed -= handling.brake_deceleration * (-throttle) * dt;
            } else if (speed > -12.0f) {
                speed -= 8.0f * (-throttle) * dt;
            }
        } else {
            speed *= std::max(0.0f, 1.0f - 0.5f * dt);
        }

        if (handbrake) {
            speed *= std::max(0.0f, 1.0f - 6.0f * dt);
        }

        float drag_force = (handling.drag * speed * speed) / 2000.0f;
        if (speed > 0.0f) speed = std::max(0.0f, speed - drag_force * dt);
        else speed = std::min(0.0f, speed + drag_force * dt);

        float grip_mult = handbrake ? 0.35f : 1.0f;
        lateral_speed *= std::max(0.0f, 1.0f - 14.0f * grip_mult * dt);

        float wheelbase = std::max(1.5f, model.half.y * 1.6f);
        yaw_rate = (speed / wheelbase) * std::tan(steer);
        if (handbrake && std::abs(speed) > 3.0f) {
            yaw_rate += steer * 1.5f;
            lateral_speed += steer * speed * 0.4f * dt;
        }
        yaw += yaw_rate * dt;
    } else {
        vertical_speed -= 20.0f * dt;
        pos.z += vertical_speed * dt;
        pitch *= std::max(0.0f, 1.0f - 2.0f * dt);
        roll *= std::max(0.0f, 1.0f - 2.0f * dt);
    }

    pos.x += (f.x * speed + r.x * lateral_speed) * dt;
    pos.y += (f.y * speed + r.y * lateral_speed) * dt;

    Vec3 front_bumper = pos + f * (model.half.y * 0.85f) + Vec3{0.0f, 0.0f, 0.30f};
    Vec3 rear_bumper = pos - f * (model.half.y * 0.85f) + Vec3{0.0f, 0.0f, 0.30f};
    float bumper_r = std::clamp(model.half.x * 0.45f, 0.3f, 0.45f);

    Vec3 pf = phys.push_sphere(world, front_bumper, bumper_r);
    Vec3 pr = phys.push_sphere(world, rear_bumper, bumper_r);

    float dfx = pf.x - front_bumper.x;
    float dfy = pf.y - front_bumper.y;
    float drx = pr.x - rear_bumper.x;
    float dry = pr.y - rear_bumper.y;

    if (dfx * dfx + dfy * dfy > 0.01f) {
        pos.x += dfx * 0.6f;
        pos.y += dfy * 0.6f;
        if (speed > 0.0f) speed *= 0.6f;
    }
    if (drx * drx + dry * dry > 0.01f) {
        pos.x += drx * 0.6f;
        pos.y += dry * 0.6f;
        if (speed < 0.0f) speed *= 0.6f;
    }

    for (size_t i = 0; i < model.wheels.size() && i < wheel_rotations.size(); ++i) {
        float rad = model.radius_at(model.wheels[i].pos);
        wheel_rotations[i] -= (speed / std::max(0.1f, rad)) * dt;
    }
}

void Car::render() const {
    glPushMatrix();
    Mat4 m = matrix();
    glMultMatrixf(m.data());

    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);

    if (model.body_list != 0) {
        glCallList(model.body_list);
    }
    if (model.glass_list != 0) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glCallList(model.glass_list);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    if (model.wheel_list != 0) {
        for (size_t i = 0; i < model.wheels.size(); ++i) {
            const auto& w = model.wheels[i];
            glPushMatrix();

            float susp_offset = 0.0f;
            if (i < wheel_compressions.size()) {
                susp_offset = (1.0f - wheel_compressions[i]) * 0.2f;
            }

            glTranslatef(w.pos.x, w.pos.y, w.pos.z + susp_offset);

            if (w.pos.y > 0.0f) {
                glRotatef(steer * (180.0f / 3.14159265f), 0.0f, 0.0f, 1.0f);
            }

            if (i < wheel_rotations.size()) {
                glRotatef(wheel_rotations[i] * (180.0f / 3.14159265f), 1.0f, 0.0f, 0.0f);
            }

            if (w.is_left) {
                glScalef(-1.0f, 1.0f, 1.0f);
            }

            float rad = model.radius_at(w.pos);
            float scale = (model.wheel_radius > 0.001f) ? (rad / model.wheel_radius) : 1.0f;
            if (std::abs(scale - 1.0f) > 0.01f) {
                glScalef(scale, scale, scale);
            }

            glCallList(model.wheel_list);
            glPopMatrix();
        }
    }

    glPopMatrix();
}

VehicleManager VehicleManager::load(World& world, GlGpu& gpu) {
    VehicleManager mgr;
    if (auto p = resolve_path(world.root, "data/vehicles.ide")) {
        mgr.defs = parse_vehicles_ide(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "data/handling.cfg")) {
        mgr.handling_table = parse_handling(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "data/carcols.dat")) {
        mgr.carcols = parse_carcols(read_file_string(*p));
    }
    if (auto p = resolve_path(world.root, "models/generic/vehicle.txd")) {
        auto buf = read_binary_file(*p);
        if (!buf.empty()) {
            if (auto images = parse_txd(buf)) {
                for (const auto& img : *images) {
                    mgr.m_generic_textures[to_lower(img.name)] = gpu.texture(img);
                }
            }
        }
    }
    if (mgr.m_generic_textures.empty()) {
        if (auto d = world.read_file("vehicle.txd")) {
            if (auto images = parse_txd(*d)) {
                for (const auto& img : *images) {
                    mgr.m_generic_textures[to_lower(img.name)] = gpu.texture(img);
                }
            }
        }
    }
    return mgr;
}

uint32_t VehicleManager::get_or_load_texture(World& world, GlGpu& gpu, const std::string& txd_name, const std::string& tex_name) {
    std::string txd_low = to_lower(txd_name);
    std::string tex_low = to_lower(tex_name);

    auto txd_it = m_txd_cache.find(txd_low);
    if (txd_it != m_txd_cache.end()) {
        auto tex_it = txd_it->second.find(tex_low);
        if (tex_it != txd_it->second.end()) {
            return tex_it->second;
        }
    } else {
        auto d = world.read_file(txd_name + ".txd");
        if (d) {
            auto images = parse_txd(*d);
            if (images) {
                for (const auto& img : *images) {
                    m_txd_cache[txd_low][to_lower(img.name)] = gpu.texture(img);
                }
            }
        } else {
            m_txd_cache[txd_low] = {};
        }
        auto tex_it = m_txd_cache[txd_low].find(tex_low);
        if (tex_it != m_txd_cache[txd_low].end()) {
            return tex_it->second;
        }
    }

    auto gen_it = m_generic_textures.find(tex_low);
    if (gen_it != m_generic_textures.end()) {
        return gen_it->second;
    }

    return gpu.white_texture();
}

std::optional<CarModel> VehicleManager::load_model(World& world, GlGpu& gpu, size_t def_idx, const std::array<Color3, 4>& paint) {
    if (def_idx >= defs.size()) return std::nullopt;
    const auto& def = defs[def_idx];

    auto dff_data = world.read_file(def.model + ".dff");
    if (!dff_data) return std::nullopt;

    auto atomics = dff_atomics(*dff_data);
    if (!atomics) return std::nullopt;

    Model body_opaque;
    Model body_glass;
    std::optional<Geometry> own_wheel;

    std::vector<std::pair<std::string, FrameMatrix>> frames;
    for (const auto& f : atomics->second) {
        frames.push_back({f.name, f.matrix});
    }

    for (auto& atom : atomics->first) {
        std::string n = to_lower(atom.name);
        if (n.rfind("wheel", 0) == 0) {
            if (!own_wheel) own_wheel = atom.geom;
            continue;
        }
        if (n.find("_dam") != std::string::npos ||
            n.find("_vlo") != std::string::npos ||
            n.find("_lo") != std::string::npos ||
            n.rfind("ug_", 0) == 0 ||
            n.find("shadow") != std::string::npos) {
            continue;
        }

        transform(atom.geom, atom.matrix);

        Geometry opaque_g = atom.geom;
        Geometry glass_g = atom.geom;
        for (size_t mi = 0; mi < atom.geom.materials.size(); ++mi) {
            auto& mat = opaque_g.materials[mi];
            mat.color = paint_color(mat.color, paint);

            if (mat.color[3] < 255) {
                if (mi < opaque_g.parts.size()) opaque_g.parts[mi].clear();
            } else {
                if (mi < glass_g.parts.size()) glass_g.parts[mi].clear();
            }
        }
        body_opaque.geoms.push_back(std::move(opaque_g));
        body_glass.geoms.push_back(std::move(glass_g));
    }

    if (body_opaque.geoms.empty()) return std::nullopt;

    auto build_tex_table = [&](const Model& m) {
        std::vector<std::vector<uint32_t>> table;
        for (const auto& g : m.geoms) {
            std::vector<uint32_t> row;
            for (const auto& mat : g.materials) {
                if (mat.texture) {
                    row.push_back(get_or_load_texture(world, gpu, def.txd, *mat.texture));
                } else {
                    row.push_back(gpu.white_texture());
                }
            }
            table.push_back(row);
        }
        return table;
    };

    uint32_t body_list = gpu.vehicle_model(body_opaque, build_tex_table(body_opaque));
    uint32_t glass_list = gpu.vehicle_model(body_glass, build_tex_table(body_glass));

    if (!own_wheel && def.wheel_model_id && *def.wheel_model_id > 0) {
        for (const auto& obj : world.defs) {
            if (obj.id == *def.wheel_model_id) {
                if (auto wd = world.read_file(obj.model + ".dff")) {
                    if (auto watom = dff_atomics(*wd)) {
                        if (!watom->first.empty()) {
                            own_wheel = watom->first[0].geom;
                        }
                    }
                }
                break;
            }
        }
    }

    uint32_t wheel_list = 0;
    float wheel_radius = def.wheel_scale_front.value_or(0.7f) * 0.5f;
    float wheel_radius_rear = def.wheel_scale_rear.value_or(wheel_radius * 2.0f) * 0.5f;

    if (own_wheel) {
        float min_z = 1e9f, max_z = -1e9f;
        for (const auto& p : own_wheel->pos) {
            min_z = std::min(min_z, p.z);
            max_z = std::max(max_z, p.z);
        }
        float diam = max_z - min_z;
        float target_diam = def.wheel_scale_front.value_or(0.7f);
        float s = (diam > 0.05f) ? (target_diam / diam) : 1.0f;
        for (auto& p : own_wheel->pos) {
            p.x *= s; p.y *= s; p.z *= s;
        }
        Model wm;
        wm.geoms.push_back(*own_wheel);
        wheel_list = gpu.vehicle_model(wm, build_tex_table(wm));
    }

    std::vector<WheelPlacement> wheels;
    for (const auto& f : frames) {
        std::string fn = to_lower(f.first);
        if (fn.rfind("wheel_", 0) == 0 && (fn.find("_dummy") != std::string::npos || fn == "wheel_front" || fn == "wheel_rear")) {
            if (fn.find("_m") == std::string::npos) {
                Vec3 w_pos{f.second[3][0], f.second[3][1], f.second[3][2]};
                bool is_left = (fn.find("_l") != std::string::npos) || (w_pos.x < -0.1f);
                wheels.push_back({w_pos, is_left});
            }
        }
    }

    Vec3 min_pt{1e9f, 1e9f, 1e9f};
    Vec3 max_pt{-1e9f, -1e9f, -1e9f};
    for (const auto& g : body_opaque.geoms) {
        for (const auto& p : g.pos) {
            min_pt.x = std::min(min_pt.x, p.x); max_pt.x = std::max(max_pt.x, p.x);
            min_pt.y = std::min(min_pt.y, p.y); max_pt.y = std::max(max_pt.y, p.y);
            min_pt.z = std::min(min_pt.z, p.z); max_pt.z = std::max(max_pt.z, p.z);
        }
    }

    Vec3 half{
        (max_pt.x - min_pt.x) * 0.5f,
        (max_pt.y - min_pt.y) * 0.5f,
        (max_pt.z - min_pt.z) * 0.5f
    };
    Vec3 center{
        (min_pt.x + max_pt.x) * 0.5f,
        (min_pt.y + max_pt.y) * 0.5f,
        (min_pt.z + max_pt.z) * 0.5f
    };

    Vec3 seat{-half.x * 0.4f, 0.0f, 0.0f};
    for (const auto& f : frames) {
        if (str_iequals(f.first, "ped_frontseat")) {
            seat = Vec3{-std::abs(f.second[3][0]), f.second[3][1], f.second[3][2]};
            break;
        }
    }

    CarModel cm;
    cm.body_list = body_list;
    cm.glass_list = glass_list;
    cm.wheel_list = wheel_list;
    cm.wheels = std::move(wheels);
    cm.half = half;
    cm.center = center;
    cm.seat = seat;
    cm.wheel_radius = wheel_radius;
    cm.wheel_radius_rear = wheel_radius_rear;
    return cm;
}

std::optional<size_t> VehicleManager::spawn(
    World& world,
    GlGpu& gpu,
    std::string_view model_name,
    Vec3 pos,
    float yaw,
    int c1,
    int c2
) {
    size_t def_idx = defs.size();
    for (size_t i = 0; i < defs.size(); ++i) {
        if (str_iequals(defs[i].model, model_name)) {
            def_idx = i;
            break;
        }
    }
    if (def_idx >= defs.size()) return std::nullopt;
    const auto& def = defs[def_idx];

    CarHandling ch;
    auto h_it = handling_table.find(def.handling_id);
    if (h_it != handling_table.end() && h_it->second.car) {
        ch = *h_it->second.car;
    }

    Color3 paint_col1{180, 25, 25};
    Color3 paint_col2{255, 255, 255};

    auto cols_it = carcols.cars.find(to_lower(def.model));
    if (cols_it != carcols.cars.end() && !cols_it->second.empty()) {
        size_t pick = 0;
        uint16_t id1 = (c1 >= 0) ? static_cast<uint16_t>(c1) : cols_it->second[pick][0];
        uint16_t id2 = (c2 >= 0) ? static_cast<uint16_t>(c2) : cols_it->second[pick][1];
        if (id1 < carcols.colours.size() && carcols.colours[id1]) paint_col1 = *carcols.colours[id1];
        if (id2 < carcols.colours.size() && carcols.colours[id2]) paint_col2 = *carcols.colours[id2];
    }

    std::array<Color3, 4> paint{paint_col1, paint_col2, paint_col1, paint_col2};
    auto cm = load_model(world, gpu, def_idx, paint);
    if (!cm) return std::nullopt;

    Car car;
    static uint64_t s_car_counter = 1;
    car.id = s_car_counter++;
    car.name = def.model;
    car.def_index = def_idx;
    car.handling = ch;
    car.model = std::move(*cm);
    car.pos = pos;
    car.yaw = yaw;

    cars.push_back(std::move(car));
    return cars.size() - 1;
}

void VehicleManager::step(const Phys& phys, const World& world, float dt) {
    for (auto& car : cars) {
        car.step(phys, world, 0.0f, 0.0f, false, dt);
    }
}

void VehicleManager::render(float ambient) const {
    setup_vehicle_lighting(ambient);
    for (const auto& car : cars) {
        car.render();
    }
    end_vehicle_lighting();
}

}
