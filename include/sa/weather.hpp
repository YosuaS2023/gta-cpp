#pragma once
#include "timecyc.hpp"
#include <string_view>
#include <vector>
#include <array>
#include <optional>

namespace sa {

constexpr std::array<std::string_view, 21> WEATHER_NAMES = {
    "EXTRASUNNY_LA", "SUNNY_LA", "EXTRASUNNY_SMOG_LA", "SUNNY_SMOG_LA", "CLOUDY_LA",
    "SUNNY_SF", "EXTRASUNNY_SF", "CLOUDY_SF", "RAINY_SF", "FOGGY_SF",
    "SUNNY_VEGAS", "EXTRASUNNY_VEGAS", "CLOUDY_VEGAS", "EXTRASUNNY_COUNTRYSIDE",
    "SUNNY_COUNTRYSIDE", "CLOUDY_COUNTRYSIDE", "RAINY_COUNTRYSIDE", "EXTRASUNNY_DESERT",
    "SUNNY_DESERT", "SANDSTORM_DESERT", "UNDERWATER"
};

enum class Region {
    La,
    Sf,
    Lv,
    Country,
    Desert
};

Region get_region(const Vec3& pos);
bool is_rainy_weather(size_t weather_id);

struct WeatherSky {
    Vec3 sky_top{0.0f, 0.0f, 0.0f};
    Vec3 sky_bottom{0.0f, 0.0f, 0.0f};
    Vec3 ambient{0.0f, 0.0f, 0.0f};
    Vec3 object_ambient{0.0f, 0.0f, 0.0f};
    Vec3 directional{0.0f, 0.0f, 0.0f};
    Vec3 sun_dir{0.0f, 0.0f, 1.0f};
    float water[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float far_clip = 1000.0f;
    float fog_start = 200.0f;
    float rain = 0.0f;
    float light_mult = 1.0f;
    std::string_view name = "SUNNY_LA";
    size_t weather_id = 1;
};

class WeatherSystem {
public:
    uint32_t day = 0;
    std::optional<size_t> forced_weather;
    float rain_intensity = 0.0f;

    WeatherSystem();

    size_t weather_at(Region r, uint32_t absolute_hour) const;
    WeatherSky update(const TimeCycle& timecyc, const Vec3& camera_pos, float hour, float dt);
    void render_rain(const Vec3& eye_pos, float dt);

private:
    struct RainDrop {
        Vec3 pos;
    };
    std::vector<RainDrop> drops;
    uint32_t rng_state = 0x12345678;
    float rand_float();
};

}
