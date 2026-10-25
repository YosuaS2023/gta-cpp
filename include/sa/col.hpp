#pragma once
#include "math.hpp"
#include <string>
#include <vector>
#include <cstdint>
#include <span>
#include <optional>

namespace sa {

struct Surface {
    uint8_t material = 0;
    uint8_t flag = 0;
    uint8_t brightness = 0;
    uint8_t light = 0;
};

struct ColSphere {
    Vec3 center;
    float radius = 0.0f;
    Surface surface;
};

struct ColBox {
    Vec3 min;
    Vec3 max;
    Surface surface;
};

struct ColFace {
    uint32_t indices[3] = {0, 0, 0};
    Surface surface;
};

struct ColBounds {
    Vec3 min;
    Vec3 max;
    Vec3 center;
    float radius = 0.0f;
};

struct ColModel {
    std::string name;
    uint16_t model_id = 0;
    ColBounds bounds;
    std::vector<ColSphere> spheres;
    std::vector<ColBox> boxes;
    std::vector<Vec3> vertices;
    std::vector<ColFace> faces;
};

std::vector<ColModel> parse_col(std::span<const uint8_t> data);

}
