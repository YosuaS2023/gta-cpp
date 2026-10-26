#include "sa/vehdata.hpp"
#include <sstream>
#include <charconv>
#include <algorithm>
#include <cctype>

namespace sa {

static std::string_view clean_line(std::string_view s) {
    if (s.size() >= 3 && static_cast<uint8_t>(s[0]) == 0xEF &&
        static_cast<uint8_t>(s[1]) == 0xBB && static_cast<uint8_t>(s[2]) == 0xBF) {
        s.remove_prefix(3);
    }
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '#' || s[i] == ';') {
            s = s.substr(0, i);
            break;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            s = s.substr(0, i);
            break;
        }
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

static std::vector<std::string_view> split_tokens(std::string_view s) {
    std::vector<std::string_view> res;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ',' || std::isspace(static_cast<unsigned char>(s[i])))) {
            ++i;
        }
        if (i >= s.size()) break;
        size_t start = i;
        while (i < s.size() && s[i] != ',' && !std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
        }
        res.push_back(s.substr(start, i - start));
    }
    return res;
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

static std::string to_upper(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return out;
}

static std::optional<float> parse_float(std::string_view s) {
    float val = 0.0f;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec == std::errc{} && std::isfinite(val)) return val;
    return std::nullopt;
}

static std::optional<uint32_t> parse_uint(std::string_view s) {
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
        s.remove_prefix(2);
        uint32_t val = 0;
        auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val, 16);
        if (ec == std::errc{}) return val;
        return std::nullopt;
    }
    uint32_t val = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec == std::errc{}) return val;
    return std::nullopt;
}

static std::optional<int32_t> parse_int(std::string_view s) {
    int32_t val = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec == std::errc{}) return val;
    return std::nullopt;
}

static std::optional<uint64_t> parse_hex64(std::string_view s) {
    if (s.rfind("0x", 0) == 0 || s.rfind("0X", 0) == 0) {
        s.remove_prefix(2);
    }
    uint64_t val = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val, 16);
    if (ec == std::errc{}) return val;
    return std::nullopt;
}

std::vector<VehicleDef> parse_vehicles_ide(std::string_view text) {
    std::vector<VehicleDef> out;
    bool in_cars = false;

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = clean_line(text.substr(start, end - start));
        start = end + 1;

        if (line.empty()) continue;
        auto t = split_tokens(line);
        if (t.size() == 1) {
            if (str_iequals(t[0], "cars")) in_cars = true;
            else if (str_iequals(t[0], "end")) in_cars = false;
            continue;
        }

        if (in_cars && (t.size() == 11 || t.size() == 15)) {
            auto id = parse_uint(t[0]);
            auto freq = parse_uint(t[8]);
            auto flags = parse_uint(t[9]);
            auto comp = parse_uint(t[10]);
            if (!id || !freq || !flags || !comp) continue;

            VehicleDef def;
            def.id = *id;
            def.model = to_lower(t[1]);
            def.txd = to_lower(t[2]);
            def.vehicle_type = to_lower(t[3]);
            def.handling_id = to_upper(t[4]);
            def.game_name = std::string(t[5]);
            def.anims = to_lower(t[6]);
            def.vehicle_class = to_lower(t[7]);
            def.frequency = *freq;
            def.flags = *flags;
            def.compression = *comp;

            if (t.size() == 15) {
                def.wheel_model_id = parse_int(t[11]);
                def.wheel_scale_front = parse_float(t[12]);
                def.wheel_scale_rear = parse_float(t[13]);
                def.upgrade_class = parse_int(t[14]);
                if (!def.wheel_model_id || !def.wheel_scale_front || !def.wheel_scale_rear || !def.upgrade_class) {
                    continue;
                }
            }
            out.push_back(std::move(def));
        }
    }
    return out;
}

static std::optional<CarHandling> parse_car_handling_row(const std::vector<std::string_view>& t) {
    if (t.size() != 36) return std::nullopt;

    auto f = [&](size_t i) -> std::optional<float> { return parse_float(t[i]); };
    auto u = [&](size_t i) -> std::optional<uint32_t> { return parse_uint(t[i]); };

    char drive_type = t[15].empty() ? '\0' : t[15][0];
    if (drive_type != 'F' && drive_type != 'R' && drive_type != '4') return std::nullopt;

    char engine_type = t[16].empty() ? '\0' : t[16][0];
    if (engine_type != 'P' && engine_type != 'D' && engine_type != 'E') return std::nullopt;

    bool abs_val = false;
    if (t[19] == "1" || t[19] == "1.0") abs_val = true;
    else if (t[19] == "0" || t[19] == "0.0") abs_val = false;
    else return std::nullopt;

    auto mass = f(1);
    auto turn_mass = f(2);
    auto drag = f(3);
    auto com_x = f(4), com_y = f(5), com_z = f(6);
    auto buoyancy = u(7);
    auto traction_mult = f(8);
    auto traction_loss = f(9);
    auto traction_bias = f(10);
    auto gears = u(11);
    auto max_vel = f(12);
    auto engine_accel = f(13);
    auto engine_inertia = f(14);
    auto brake_decel = f(17);
    auto brake_bias = f(18);
    auto steer_lock = f(20);
    auto susp_force = f(21);
    auto susp_damping = f(22);
    auto susp_high_speed_damping = f(23);
    auto susp_upper_limit = f(24);
    auto susp_lower_limit = f(25);
    auto susp_bias = f(26);
    auto susp_anti_dive = f(27);
    auto seat_off = f(28);
    auto dmg_mult = f(29);
    auto val = u(30);
    auto mod_flags = parse_hex64(t[31]);
    auto hand_flags = parse_hex64(t[32]);
    auto front_l = u(33);
    auto rear_l = u(34);
    auto anim_grp = u(35);

    if (!mass || !turn_mass || !drag || !com_x || !com_y || !com_z || !buoyancy ||
        !traction_mult || !traction_loss || !traction_bias || !gears || !max_vel ||
        !engine_accel || !engine_inertia || !brake_decel || !brake_bias || !steer_lock ||
        !susp_force || !susp_damping || !susp_high_speed_damping || !susp_upper_limit ||
        !susp_lower_limit || !susp_bias || !susp_anti_dive || !seat_off || !dmg_mult ||
        !val || !mod_flags || !hand_flags || !front_l || !rear_l || !anim_grp) {
        return std::nullopt;
    }

    CarHandling c;
    c.mass = *mass;
    c.turn_mass = *turn_mass;
    c.drag = *drag;
    c.centre_of_mass = {*com_x, *com_y, *com_z};
    c.buoyancy_percentage = *buoyancy;
    c.traction_multiplier = *traction_mult;
    c.traction_loss = *traction_loss;
    c.traction_bias = *traction_bias;
    c.gears = *gears;
    c.max_velocity = *max_vel;
    c.engine_acceleration = *engine_accel;
    c.engine_inertia = *engine_inertia;
    c.drive_type = drive_type;
    c.engine_type = engine_type;
    c.brake_deceleration = *brake_decel;
    c.brake_bias = *brake_bias;
    c.abs = abs_val;
    c.steering_lock = *steer_lock;
    c.suspension_force = *susp_force;
    c.suspension_damping = *susp_damping;
    c.suspension_high_speed_damping = *susp_high_speed_damping;
    c.suspension_upper_limit = *susp_upper_limit;
    c.suspension_lower_limit = *susp_lower_limit;
    c.suspension_bias = *susp_bias;
    c.suspension_anti_dive = *susp_anti_dive;
    c.seat_offset = *seat_off;
    c.damage_multiplier = *dmg_mult;
    c.value = *val;
    c.model_flags = *mod_flags;
    c.handling_flags = *hand_flags;
    c.front_lights = *front_l;
    c.rear_lights = *rear_l;
    c.animation_group = *anim_grp;
    return c;
}

std::unordered_map<std::string, Handling> parse_handling(std::string_view text) {
    std::unordered_map<std::string, Handling> out;

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = clean_line(text.substr(start, end - start));
        start = end + 1;

        if (line.empty()) continue;
        char first = line.front();

        if (first == '!' || first == '$' || first == '%') {
            auto t = split_tokens(line.substr(1));
            if (t.size() < 2) continue;

            bool repair = (first == '$' && str_iequals(t[0], "RCRAIDER") && t.size() > 14 && t[14] == "0.1s");
            std::vector<float> values;
            values.reserve(t.size() - 1);
            bool ok = true;
            for (size_t i = 1; i < t.size(); ++i) {
                if (repair && i == 14) {
                    values.push_back(0.1f);
                    continue;
                }
                auto v = parse_float(t[i]);
                if (!v) { ok = false; break; }
                values.push_back(*v);
            }
            if (!ok) continue;

            std::string id = to_upper(t[0]);
            auto& h = out[id];
            if (repair) {
                h.warnings.push_back("repaired stock RCRAIDER flying float 14: 0.1s -> 0.1");
            }
            if (first == '!') h.bike = std::move(values);
            else if (first == '$') h.flying = std::move(values);
            else h.boat = std::move(values);
        } else if (first != '^') {
            auto t = split_tokens(line);
            if (auto car_h = parse_car_handling_row(t)) {
                std::string id = to_upper(t[0]);
                out[id].car = *car_h;
            }
        }
    }
    return out;
}

CarCols parse_carcols(std::string_view text) {
    CarCols out;
    std::string section;

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = clean_line(text.substr(start, end - start));
        start = end + 1;

        if (line.empty()) continue;
        auto t = split_tokens(line);
        if (t.size() == 1) {
            std::string s_low = to_lower(t[0]);
            if (s_low == "col" || s_low == "car" || s_low == "car4" || s_low == "end") {
                section = (s_low == "end") ? "" : s_low;
                continue;
            }
        }

        if (section == "col") {
            if (out.colours.size() == 98 && t.size() == 2 && t[0] == "77.93" && t[1] == "96") {
                out.warnings.push_back("repaired stock colour 98 separator typo");
                out.colours.push_back(Color3{77, 93, 96});
            } else if (t.size() == 3) {
                auto r = parse_uint(t[0]);
                auto g = parse_uint(t[1]);
                auto b = parse_uint(t[2]);
                if (r && g && b && *r <= 255 && *g <= 255 && *b <= 255) {
                    out.colours.push_back(Color3{static_cast<uint8_t>(*r), static_cast<uint8_t>(*g), static_cast<uint8_t>(*b)});
                } else {
                    out.colours.push_back(std::nullopt);
                }
            } else {
                out.colours.push_back(std::nullopt);
            }
        } else if (section == "car" || section == "car4") {
            size_t width = (section == "car") ? 2 : 4;
            if (t.size() < 1 + width || (t.size() - 1) % width != 0) {
                out.warnings.push_back("incomplete colour variant row skipped");
                continue;
            }

            std::vector<uint16_t> vals;
            vals.reserve(t.size() - 1);
            bool ok = true;
            for (size_t i = 1; i < t.size(); ++i) {
                auto v = parse_uint(t[i]);
                if (!v) { ok = false; break; }
                vals.push_back(static_cast<uint16_t>(*v));
            }
            if (!ok) {
                out.warnings.push_back("invalid colour IDs skipped");
                continue;
            }

            std::string name = to_lower(t[0]);
            if (width == 2) {
                std::vector<std::array<uint16_t, 2>> pairs;
                for (size_t i = 0; i < vals.size(); i += 2) {
                    pairs.push_back({vals[i], vals[i + 1]});
                }
                out.cars[name] = std::move(pairs);
            } else {
                std::vector<std::array<uint16_t, 4>> quads;
                for (size_t i = 0; i < vals.size(); i += 4) {
                    quads.push_back({vals[i], vals[i + 1], vals[i + 2], vals[i + 3]});
                }
                out.car4[name] = std::move(quads);
            }
        }
    }
    return out;
}

Color4 paint_color(Color4 c, const std::array<Color3, 4>& paint) {
    if (c[0] == 60 && c[1] == 255 && c[2] == 0) {
        return {paint[0][0], paint[0][1], paint[0][2], c[3]};
    }
    if (c[0] == 255 && c[1] == 0 && c[2] == 175) {
        return {paint[1][0], paint[1][1], paint[1][2], c[3]};
    }
    if (c[0] == 0 && c[1] == 255 && c[2] == 255) {
        return {paint[2][0], paint[2][1], paint[2][2], c[3]};
    }
    if (c[0] == 255 && c[1] == 0 && c[2] == 255) {
        return {paint[3][0], paint[3][1], paint[3][2], c[3]};
    }
    return c;
}

}
