#pragma once
#include "sa/math.hpp"
#include "sa/fx.hpp"
#include <span>
#include <vector>
#include <string_view>
#include <cstdint>

namespace sa {
    class Streamer;
    struct DrawCmd;
}

namespace sa::traffic {

constexpr uint8_t GREEN = 0;
constexpr uint8_t AMBER = 1;
constexpr uint8_t RED   = 2;

inline uint64_t masked(uint64_t ms) { return (ms / 2) & 16383; }

inline uint8_t cars1(uint64_t ms) {
    uint64_t t = masked(ms);
    if (t < 5000) return GREEN;
    if (t < 6000) return AMBER;
    return RED;
}

inline uint8_t cars2(uint64_t ms) {
    uint64_t t = masked(ms);
    if (t < 6000) return RED;
    if (t < 11000) return GREEN;
    if (t < 12000) return AMBER;
    return RED;
}

inline uint8_t peds(uint64_t ms) {
    uint64_t t = masked(ms);
    if (t < 12000) return RED;
    if (t < 16383 - 1000) return GREEN;
    return AMBER;
}

inline uint8_t for_group(uint8_t group, uint64_t ms) {
    if (group == 1) return cars1(ms);
    if (group == 2) return cars2(ms);
    return GREEN;
}

inline uint8_t group_from_forward(float fx, float fy) {
    float deg = std::atan2(fy, fx) * (180.0f / 3.14159265f);
    float h = std::fmod(deg, 360.0f);
    if (h < 0.0f) h += 360.0f;
    if ((h <= 60.0f || h >= 150.0f) && (h <= 240.0f || h >= 330.0f)) return 2;
    return 1;
}

inline uint8_t lamp_state(const uint8_t c[4]) {
    if (c[0] > 200) {
        if (c[1] > 100) return AMBER;
        return RED;
    }
    return GREEN;
}

bool is_traffic_light(std::string_view model);

std::vector<Light> lamps(
    const Streamer& s,
    const std::vector<bool>& is_light,
    std::span<const DrawCmd> draws,
    const Vec3& eye,
    const Vec3& cam_fwd,
    uint64_t ms
);

}
