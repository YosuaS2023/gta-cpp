#include "sa/timecyc.hpp"
#include <fstream>
#include <sstream>
#include <cmath>
#include <cstdlib>

namespace sa {

TimecycEntry TimecycEntry::from_columns(const float v[52]) {
    TimecycEntry e;
    e.ambient = {v[0], v[1], v[2]};
    e.object_ambient = {v[3], v[4], v[5]};
    e.directional = {v[6], v[7], v[8]};
    e.sky_top = {v[9], v[10], v[11]};
    e.sky_bottom = {v[12], v[13], v[14]};
    e.sun_core = {v[15], v[16], v[17]};
    e.sun_corona = {v[18], v[19], v[20]};
    e.sun_size = v[21];
    e.sprite_size = v[22];
    e.sprite_brightness = v[23];
    e.shadow_strength = v[24];
    e.light_shadow_strength = v[25];
    e.pole_shadow_strength = v[26];
    e.far_clip = v[27];
    e.fog_start = v[28];
    e.light_on_ground = v[29];
    e.low_clouds = {v[30], v[31], v[32]};
    e.bottom_clouds = {v[33], v[34], v[35]};
    e.water[0] = v[36];
    e.water[1] = v[37];
    e.water[2] = v[38];
    e.water[3] = v[39];
    e.alpha1 = v[40];
    e.colour_correction1 = {v[41], v[42], v[43]};
    e.alpha2 = v[44];
    e.colour_correction2 = {v[45], v[46], v[47]};
    e.alpha3 = 0.0f;
    e.cloud_alpha = v[48];
    e.intensity_limit = v[49];
    e.water_fog_alpha = v[50];
    e.directional_multiplier = v[51];
    return e;
}

TimecycEntry TimecycEntry::lerp(const TimecycEntry& b, float t) const {
    auto f = [t](float val_a, float val_b) -> float {
        return static_cast<float>((1.0 - static_cast<double>(t)) * val_a + static_cast<double>(t) * val_b);
    };
    auto rgb = [&f](const Vec3& val_a, const Vec3& val_b) -> Vec3 {
        return {f(val_a.x, val_b.x), f(val_a.y, val_b.y), f(val_a.z, val_b.z)};
    };

    TimecycEntry res;
    res.ambient = rgb(ambient, b.ambient);
    res.object_ambient = rgb(object_ambient, b.object_ambient);
    res.directional = rgb(directional, b.directional);
    res.sky_top = rgb(sky_top, b.sky_top);
    res.sky_bottom = rgb(sky_bottom, b.sky_bottom);
    res.sun_core = rgb(sun_core, b.sun_core);
    res.sun_corona = rgb(sun_corona, b.sun_corona);
    res.sun_size = f(sun_size, b.sun_size);
    res.sprite_size = f(sprite_size, b.sprite_size);
    res.sprite_brightness = f(sprite_brightness, b.sprite_brightness);
    res.shadow_strength = f(shadow_strength, b.shadow_strength);
    res.light_shadow_strength = f(light_shadow_strength, b.light_shadow_strength);
    res.pole_shadow_strength = f(pole_shadow_strength, b.pole_shadow_strength);
    res.far_clip = f(far_clip, b.far_clip);
    res.fog_start = f(fog_start, b.fog_start);
    res.light_on_ground = f(light_on_ground, b.light_on_ground);
    res.low_clouds = rgb(low_clouds, b.low_clouds);
    res.bottom_clouds = rgb(bottom_clouds, b.bottom_clouds);
    res.water[0] = f(water[0], b.water[0]);
    res.water[1] = f(water[1], b.water[1]);
    res.water[2] = f(water[2], b.water[2]);
    res.water[3] = f(water[3], b.water[3]);
    res.alpha1 = f(alpha1, b.alpha1);
    res.colour_correction1 = rgb(colour_correction1, b.colour_correction1);
    res.alpha2 = f(alpha2, b.alpha2);
    res.colour_correction2 = rgb(colour_correction2, b.colour_correction2);
    res.alpha3 = f(alpha3, b.alpha3);
    res.cloud_alpha = f(cloud_alpha, b.cloud_alpha);
    res.intensity_limit = f(intensity_limit, b.intensity_limit);
    res.water_fog_alpha = f(water_fog_alpha, b.water_fog_alpha);
    res.directional_multiplier = f(directional_multiplier, b.directional_multiplier);
    return res;
}

TimecycEntry TimeCycle::sample(size_t weather, float hour) const {
    if (weathers.empty()) return TimecycEntry{};
    const auto& rows = (weather < weathers.size()) ? weathers[weather] : weathers[0];
    if (!std::isfinite(hour)) return rows[0];

    float h = std::fmod(hour, 24.0f);
    if (h < 0.0f) h += 24.0f;

    size_t i = 0;
    for (size_t k = 0; k < 8; ++k) {
        if (TIMECYC_HOURS[k] <= h) {
            i = k;
        }
    }
    size_t j = (i + 1) % 8;
    float end = (j == 0) ? 24.0f : TIMECYC_HOURS[j];
    float t = (h - TIMECYC_HOURS[i]) / (end - TIMECYC_HOURS[i]);
    return rows[i].lerp(rows[j], t);
}

std::optional<TimeCycle> TimeCycle::load_from_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return std::nullopt;

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string text = buffer.str();
    return parse(text);
}

std::optional<TimeCycle> TimeCycle::parse(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }

    TimeCycle cycle;
    std::vector<TimecycEntry> entries;
    size_t missing_mult = 0;
    size_t line_num = 0;

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();

        std::string_view line = text.substr(start, end - start);
        start = end + 1;
        ++line_num;

        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        size_t comment_pos = line.find("//");
        if (comment_pos != std::string_view::npos) {
            line = line.substr(0, comment_pos);
        }
        comment_pos = line.find('#');
        if (comment_pos != std::string_view::npos) {
            line = line.substr(0, comment_pos);
        }

        std::vector<std::string> tokens;
        size_t token_start = 0;
        while (token_start < line.size()) {
            while (token_start < line.size() && (line[token_start] == ' ' || line[token_start] == '\t')) {
                ++token_start;
            }
            if (token_start >= line.size()) break;
            size_t token_end = token_start;
            while (token_end < line.size() && line[token_end] != ' ' && line[token_end] != '\t') {
                ++token_end;
            }
            tokens.emplace_back(line.substr(token_start, token_end - token_start));
            token_start = token_end;
        }

        if (tokens.empty()) continue;

        if (tokens.size() == 49 && entries.size() == 16 * 8 + 6 && tokens[0] == "255" &&
            tokens.size() > 3 && tokens[1] == "167" && tokens[2] == "198" && tokens[3] == "223") {
            tokens.erase(tokens.begin());
            tokens.insert(tokens.begin(), 3, "22");
            cycle.warnings.push_back("line " + std::to_string(line_num) + ": repaired stock PC RAINY_COUNTRYSIDE 20:00 ambient to 22 22 22");
        }

        if (tokens.size() != 51 && tokens.size() != 52) {
            return std::nullopt;
        }

        float v[52] = {0.0f};
        for (size_t i = 0; i < tokens.size(); ++i) {
            char* end_ptr = nullptr;
            float val = std::strtof(tokens[i].c_str(), &end_ptr);
            if (end_ptr == tokens[i].c_str() || !std::isfinite(val)) {
                return std::nullopt;
            }
            v[i] = val;
        }

        if (tokens.size() == 51) {
            ++missing_mult;
            v[51] = 0.0f;
        }

        entries.push_back(TimecycEntry::from_columns(v));
    }

    if (entries.empty() || entries.size() % 8 != 0) {
        return std::nullopt;
    }

    if (missing_mult > 0) {
        cycle.warnings.push_back(std::to_string(missing_mult) + " rows omit directional multiplier; defaulted to 0");
    }
    cycle.warnings.push_back("Alpha3 is absent from the SA column layout; defaulted to 0");

    size_t num_weathers = entries.size() / 8;
    cycle.weathers.reserve(num_weathers);
    for (size_t w = 0; w < num_weathers; ++w) {
        std::array<TimecycEntry, 8> w_entries;
        for (size_t h = 0; h < 8; ++h) {
            w_entries[h] = entries[w * 8 + h];
        }
        cycle.weathers.push_back(w_entries);
    }

    return cycle;
}

TimeCycle TimeCycle::create_fallback() {
    TimeCycle cycle;
    std::array<TimecycEntry, 8> la_sunny;

    // 0:00
    float v0[52] = {18,22,35, 18,22,35, 12,18,30, 4,6,15, 10,14,24, 0,0,0, 0,0,0, 0,0,0, 0,0,0, 800,100,0, 15,15,20, 10,10,15, 20,30,50,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 5:00
    float v1[52] = {25,30,45, 25,30,45, 30,35,50, 15,20,40, 30,35,55, 120,60,30, 80,40,20, 2,2,100, 30,30,30, 900,150,0, 30,25,35, 20,20,30, 25,35,55,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 6:00
    float v2[52] = {50,55,65, 55,55,60, 110,80,50, 60,65,110, 180,120,70, 255,180,90, 200,120,60, 4,4,150, 60,60,60, 950,200,1, 100,70,60, 80,60,50, 30,45,65,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 7:00
    float v3[52] = {85,90,95, 90,90,95, 180,160,130, 90,130,200, 170,190,215, 255,240,200, 230,200,160, 5,5,180, 80,80,80, 1000,250,1, 140,140,150, 120,120,130, 35,55,75,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 12:00
    float v4[52] = {110,115,120, 115,115,120, 240,230,210, 68,117,210, 160,195,230, 255,255,240, 250,240,220, 6,6,200, 100,100,100, 1000,300,1, 180,180,190, 150,150,160, 40,65,90,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 19:00
    float v5[52] = {90,70,65, 90,75,70, 190,110,60, 110,80,130, 220,120,70, 255,160,70, 220,110,50, 5,5,180, 75,75,75, 950,200,1, 130,90,70, 110,80,60, 35,50,70,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 20:00
    float v6[52] = {45,40,55, 45,40,55, 60,50,60, 35,35,60, 80,60,80, 100,50,30, 70,35,20, 3,3,120, 40,40,40, 900,150,0, 50,45,55, 40,35,45, 25,35,55,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};
    // 22:00
    float v7[52] = {25,28,40, 25,28,40, 20,25,35, 8,10,22, 20,24,35, 0,0,0, 0,0,0, 0,0,0, 20,20,20, 850,120,0, 25,25,30, 20,20,25, 20,30,50,220, 0,0,0,0, 0,0,0,0, 0,0,0, 0};

    la_sunny[0] = TimecycEntry::from_columns(v0);
    la_sunny[1] = TimecycEntry::from_columns(v1);
    la_sunny[2] = TimecycEntry::from_columns(v2);
    la_sunny[3] = TimecycEntry::from_columns(v3);
    la_sunny[4] = TimecycEntry::from_columns(v4);
    la_sunny[5] = TimecycEntry::from_columns(v5);
    la_sunny[6] = TimecycEntry::from_columns(v6);
    la_sunny[7] = TimecycEntry::from_columns(v7);

    cycle.weathers.push_back(la_sunny);
    return cycle;
}

}
