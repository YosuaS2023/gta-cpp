#pragma once
#include "txd.hpp"
#include <string>
#include <vector>
#include <array>
#include <optional>
#include <span>
#include <filesystem>

namespace sa {

struct FontQuad {
    std::string texture;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
};

class HudFont {
public:
    static constexpr size_t GLYPHS = 208;

    std::vector<Image> fonts;
    std::vector<Image> icons;
    std::array<std::array<float, GLYPHS>, 2> widths{};

    static std::optional<HudFont> load(const std::filesystem::path& root);
    static std::optional<HudFont> from_bytes(
        std::span<const uint8_t> fonts_txd,
        std::span<const uint8_t> fonts_dat,
        std::span<const uint8_t> hud_txd
    );

    const Image* font_image(size_t font) const;
    const Image* icon(std::string_view name) const;
    std::vector<FontQuad> layout(size_t font, std::string_view text, float x, float y, float scale) const;
};

}
