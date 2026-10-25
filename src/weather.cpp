#include "sa/weather.hpp"
#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#include <GL/gl.h>
#endif

namespace sa {

Region get_region(const Vec3& p) {
    float x = p.x;
    float y = p.y;
    if (x > 44.0f && x < 3000.0f && y > -3000.0f && y < -500.0f) return Region::La;
    if (x < -1000.0f && y > -1200.0f && y < 1600.0f) return Region::Sf;
    if (x > 850.0f && y > 600.0f) return Region::Lv;
    if ((x < -400.0f && y > 1600.0f) || (x > -400.0f && x < 850.0f && y > 600.0f)) return Region::Desert;
    return Region::Country;
}

bool is_rainy_weather(size_t weather_id) {
    return weather_id == 8 || weather_id == 16;
}

static const size_t PATTERN_LA[64] = {
    2, 2, 0, 0, 0, 2, 2, 2, 3, 0, 3, 2, 0, 0, 3, 3,
    3, 4, 4, 0, 0, 1, 1, 0, 2, 2, 2, 2, 2, 2, 2, 2,
    2, 2, 3, 3, 3, 3, 3, 3, 2, 2, 3, 3, 0, 0, 16, 0,
    4, 1, 1, 1, 1, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2
};

static const size_t PATTERN_SF[64] = {
    5, 5, 5, 5, 5, 7, 7, 9, 9, 7, 5, 5, 5, 5, 5, 7,
    7, 7, 8, 8, 7, 7, 5, 5, 5, 5, 6, 6, 5, 7, 9, 9,
    7, 5, 5, 7, 5, 5, 6, 6, 5, 5, 5, 7, 7, 8, 8, 7,
    7, 9, 9, 5, 5, 6, 6, 6, 5, 5, 6, 7, 7, 6, 6, 5
};

static const size_t PATTERN_LV[64] = {
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 10, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 11, 11, 10, 10, 12, 12, 10, 12, 10, 10
};

static const size_t PATTERN_COUNTRY[64] = {
    13, 13, 13, 13, 13, 13, 13, 13, 14, 15, 9, 9, 15, 14, 13, 14,
    14, 13, 13, 13, 13, 14, 14, 13, 13, 13, 13, 13, 13, 13, 13, 13,
    13, 13, 14, 14, 14, 14, 14, 14, 15, 9, 9, 15, 16, 16, 16, 16,
    15, 14, 14, 14, 14, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13
};

static const size_t PATTERN_DESERT[64] = {
    17, 17, 17, 19, 19, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 17, 18, 18, 18, 18, 18, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 17, 17, 17, 19, 19, 19, 17, 17, 17, 17, 17, 17, 17, 17,
    17, 17, 18, 18, 18, 17, 17, 17, 17, 17, 17, 17, 19, 19, 19, 17
};

WeatherSystem::WeatherSystem() = default;

size_t WeatherSystem::weather_at(Region r, uint32_t absolute_hour) const {
    if (forced_weather.has_value()) {
        return *forced_weather;
    }

    size_t idx = static_cast<size_t>(absolute_hour % 64);
    switch (r) {
        case Region::La: return PATTERN_LA[idx];
        case Region::Sf: return PATTERN_SF[idx];
        case Region::Lv: return PATTERN_LV[idx];
        case Region::Country: return PATTERN_COUNTRY[idx];
        case Region::Desert: return PATTERN_DESERT[idx];
    }
    return PATTERN_LA[idx];
}

float WeatherSystem::rand_float() {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return static_cast<float>(rng_state % 100000) / 100000.0f;
}

WeatherSky WeatherSystem::update(const TimeCycle& timecyc, const Vec3& camera_pos, float hour, float dt) {
    Region r = get_region(camera_pos);
    float floor_h = std::floor(hour);
    float fract_h = hour - floor_h;
    uint32_t abs_h = day * 24 + static_cast<uint32_t>(floor_h);

    size_t w0 = forced_weather.value_or(weather_at(r, abs_h));
    size_t w1 = forced_weather.value_or(weather_at(r, abs_h + 1));

    TimecycEntry e0 = timecyc.sample(w0, hour);
    TimecycEntry e1 = timecyc.sample(w1, hour);
    TimecycEntry blended = e0.lerp(e1, fract_h);

    float target_rain = (is_rainy_weather(w0) ? (1.0f - fract_h) : 0.0f) +
                        (is_rainy_weather(w1) ? fract_h : 0.0f);
    rain_intensity += (target_rain - rain_intensity) * std::min(1.0f, dt * 0.5f);

    WeatherSky sky;
    sky.sky_top = {blended.sky_top.x / 255.0f, blended.sky_top.y / 255.0f, blended.sky_top.z / 255.0f};
    sky.sky_bottom = {blended.sky_bottom.x / 255.0f, blended.sky_bottom.y / 255.0f, blended.sky_bottom.z / 255.0f};
    sky.ambient = {blended.ambient.x / 255.0f, blended.ambient.y / 255.0f, blended.ambient.z / 255.0f};
    sky.object_ambient = {blended.object_ambient.x / 255.0f, blended.object_ambient.y / 255.0f, blended.object_ambient.z / 255.0f};
    sky.directional = {blended.directional.x / 255.0f, blended.directional.y / 255.0f, blended.directional.z / 255.0f};

    sky.water[0] = static_cast<float>(blended.water[0]);
    sky.water[1] = static_cast<float>(blended.water[1]);
    sky.water[2] = static_cast<float>(blended.water[2]);
    sky.water[3] = static_cast<float>(blended.water[3]);

    sky.far_clip = blended.far_clip;
    sky.fog_start = blended.fog_start;
    sky.rain = rain_intensity;

    float luma = (0.30f * sky.sky_top.x + 0.59f * sky.sky_top.y + 0.11f * sky.sky_top.z) / 0.45f;
    sky.light_mult = std::clamp(luma, 0.25f, 1.0f) * (1.0f - 0.30f * rain_intensity);

    size_t cur_w = (fract_h < 0.5f) ? w0 : w1;
    sky.weather_id = cur_w;
    sky.name = (cur_w < WEATHER_NAMES.size()) ? WEATHER_NAMES[cur_w] : "UNKNOWN";

    float h_day = std::fmod(hour, 24.0f);
    if (h_day < 0.0f) h_day += 24.0f;

    Vec3 dir;
    if (h_day >= 5.5f && h_day <= 19.5f) {
        float p = (h_day - 5.5f) / 14.0f;
        float theta = p * 3.14159265f;
        dir = Vec3{-std::cos(theta), 0.30f * std::sin(theta), std::max(0.05f, std::sin(theta))};
    } else {
        float night_h = (h_day > 19.5f) ? (h_day - 19.5f) : (h_day + 4.5f);
        float p = night_h / 10.0f;
        float theta = p * 3.14159265f;
        dir = Vec3{std::cos(theta), -0.20f * std::sin(theta), std::max(0.05f, std::sin(theta))};
    }
    static auto normalize_vec = [](const Vec3& v) -> Vec3 {
        float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return (len > 1e-6f) ? (v / len) : Vec3{0.0f, 0.0f, 1.0f};
    };
    sky.sun_dir = normalize_vec(dir);

    return sky;
}

void WeatherSystem::render_rain(const Vec3& eye, float dt) {
#ifdef _WIN32
    size_t n = static_cast<size_t>(rain_intensity * 1500.0f);
    if (n == 0) {
        drops.clear();
        return;
    }

    while (drops.size() < n) {
        RainDrop d;
        d.pos.x = eye.x + (rand_float() - 0.5f) * 40.0f;
        d.pos.y = eye.y + (rand_float() - 0.5f) * 40.0f;
        d.pos.z = eye.z + (rand_float() - 0.3f) * 25.0f;
        drops.push_back(d);
    }
    drops.resize(n);

    for (auto& d : drops) {
        d.pos.z -= 22.0f * dt;
        d.pos.x += 1.5f * dt;

        if (d.pos.x - eye.x > 20.0f) d.pos.x -= 40.0f;
        if (d.pos.x - eye.x < -20.0f) d.pos.x += 40.0f;
        if (d.pos.y - eye.y > 20.0f) d.pos.y -= 40.0f;
        if (d.pos.y - eye.y < -20.0f) d.pos.y += 40.0f;
        if (d.pos.z < eye.z - 8.0f) d.pos.z += 25.0f;
    }

    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glBegin(GL_LINES);
    uint8_t alpha = static_cast<uint8_t>(std::clamp(110.0f * rain_intensity, 0.0f, 255.0f));
    for (const auto& d : drops) {
        glColor4ub(200, 205, 220, 0);
        glVertex3f(d.pos.x - 0.05f, d.pos.y, d.pos.z + 0.7f);
        glColor4ub(200, 205, 220, alpha);
        glVertex3f(d.pos.x, d.pos.y, d.pos.z);
    }
    glEnd();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
#else
    (void)eye;
    (void)dt;
#endif
}

}
