#pragma once
#include "math.hpp"
#include <vector>
#include <string_view>
#include <optional>
#include <span>

namespace sa {

struct WaterVertex {
    Vec3 position;
    Vec2 speed;
    float wave_factor = 0.0f;
    float wave_height = 0.0f;

    bool operator==(const WaterVertex&) const = default;
};

struct WaterPoly {
    std::vector<WaterVertex> vertices;
    uint32_t flags = 0;

    bool operator==(const WaterPoly&) const = default;
};

std::vector<WaterPoly> parse_water(std::string_view text);

std::optional<float> surface(std::span<const WaterPoly> polys, float x, float y);

} // namespace sa
