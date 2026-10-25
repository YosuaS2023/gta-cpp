#pragma once
#include "math.hpp"
#include <vector>
#include <string>
#include <array>
#include <optional>
#include <filesystem>
#include <string_view>

namespace sa {

constexpr std::array<float, 8> TIMECYC_HOURS = {
    0.0f, 5.0f, 6.0f, 7.0f, 12.0f, 19.0f, 20.0f, 22.0f
};

struct TimecycEntry {
    Vec3 ambient{0.0f, 0.0f, 0.0f};
    Vec3 object_ambient{0.0f, 0.0f, 0.0f};
    Vec3 directional{0.0f, 0.0f, 0.0f};
    Vec3 sky_top{0.0f, 0.0f, 0.0f};
    Vec3 sky_bottom{0.0f, 0.0f, 0.0f};
    Vec3 sun_core{0.0f, 0.0f, 0.0f};
    Vec3 sun_corona{0.0f, 0.0f, 0.0f};
    float sun_size = 0.0f;
    float sprite_size = 0.0f;
    float sprite_brightness = 0.0f;
    float shadow_strength = 0.0f;
    float light_shadow_strength = 0.0f;
    float pole_shadow_strength = 0.0f;
    float far_clip = 1000.0f;
    float fog_start = 200.0f;
    float light_on_ground = 0.0f;
    Vec3 low_clouds{0.0f, 0.0f, 0.0f};
    Vec3 bottom_clouds{0.0f, 0.0f, 0.0f};
    float water[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float alpha1 = 0.0f;
    Vec3 colour_correction1{0.0f, 0.0f, 0.0f};
    float alpha2 = 0.0f;
    Vec3 colour_correction2{0.0f, 0.0f, 0.0f};
    float alpha3 = 0.0f;
    float cloud_alpha = 0.0f;
    float intensity_limit = 0.0f;
    float water_fog_alpha = 0.0f;
    float directional_multiplier = 0.0f;

    static TimecycEntry from_columns(const float v[52]);
    TimecycEntry lerp(const TimecycEntry& b, float t) const;
};

class TimeCycle {
public:
    std::vector<std::array<TimecycEntry, 8>> weathers;
    std::vector<std::string> warnings;

    static std::optional<TimeCycle> load_from_file(const std::filesystem::path& path);
    static std::optional<TimeCycle> parse(std::string_view text);
    static TimeCycle create_fallback();

    TimecycEntry sample(size_t weather, float hour) const;
};

}
