#pragma once
#include "rw.hpp"
#include <string>
#include <vector>
#include <optional>
#include <span>

namespace sa {

struct Image {
    std::string name;
    size_t w = 0;
    size_t h = 0;
    std::vector<uint8_t> rgba;
    bool alpha = false;
};

std::optional<std::vector<uint8_t>> decode_dxt(std::span<const uint8_t> data, size_t w, size_t h, uint8_t kind);
std::optional<Image> parse_raster(std::span<const uint8_t> d);
std::optional<std::vector<Image>> parse_txd(std::span<const uint8_t> d);

}
