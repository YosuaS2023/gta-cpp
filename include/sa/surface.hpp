#pragma once
#include <cstdint>
#include <string_view>
#include <filesystem>
#include <array>

namespace sa {

class Surfaces {
public:
    std::array<float, 256> adhesion;
    std::array<float, 256> wet;
    std::array<uint8_t, 256> groups;

    Surfaces();

    static Surfaces load(const std::filesystem::path& root);
    static Surfaces parse(std::string_view matrix, std::string_view info);

    float grip(uint8_t material, float wetness) const;
    float vehicle_grip(uint8_t material, float wetness, uint64_t flags, bool player) const;
};

uint8_t audio_footstep_bank(uint8_t material);
const char* surface_name(uint8_t material);

}
