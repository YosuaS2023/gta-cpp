#include "sa/hudfont.hpp"
#include "sa/dat.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace sa {

namespace {

static const char* FONT_NAMES[2] = {"font2", "font1"};

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    f.seekg(0, std::ios::end);
    size_t sz = static_cast<size_t>(f.tellg());
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(sz);
    f.read(reinterpret_cast<char*>(buf.data()), sz);
    return buf;
}

static std::optional<std::array<std::array<float, HudFont::GLYPHS>, 2>> parse_widths(std::span<const uint8_t> data) {
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream stream(text);
    std::string line;

    std::array<std::array<float, HudFont::GLYPHS>, 2> widths{};
    bool seen[2] = {false, false};
    std::optional<size_t> current;
    bool total_seen = false;

    auto next_token = [&](std::istringstream& in) -> std::optional<std::string> {
        std::string tok;
        while (in >> tok) {
            if (!tok.empty() && tok[0] == '#') {
                std::string dummy;
                std::getline(in, dummy);
                continue;
            }
            return tok;
        }
        return std::nullopt;
    };

    while (std::getline(stream, line)) {
        size_t comment_pos = line.find('#');
        if (comment_pos != std::string::npos) {
            line = line.substr(0, comment_pos);
        }
        size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;
        size_t last = line.find_last_not_of(" \t\r\n");
        std::string token = line.substr(first, last - first + 1);

        if (token == "[TOTAL_FONTS]") {
            if (total_seen) return std::nullopt;
            if (!std::getline(stream, line)) return std::nullopt;
            std::istringstream ls(line);
            int tf = 0;
            if (!(ls >> tf) || tf != 2) return std::nullopt;
            total_seen = true;
        } else if (token == "[FONT_ID]") {
            if (!std::getline(stream, line)) return std::nullopt;
            std::istringstream ls(line);
            int id = 0;
            if (!(ls >> id) || id < 0 || id >= 2) return std::nullopt;
            current = static_cast<size_t>(id);
        } else if (token == "[PROP]") {
            if (!current.has_value()) return std::nullopt;
            size_t id = *current;
            if (seen[id]) return std::nullopt;
            for (size_t row = 0; row < 26; ++row) {
                for (size_t col = 0; col < 8; ++col) {
                    auto tok = next_token(stream);
                    if (!tok.has_value()) return std::nullopt;
                    int w = std::stoi(*tok);
                    if (w <= 0 || w > 255) return std::nullopt;
                    widths[id][row * 8 + col] = static_cast<float>(w);
                }
            }
            seen[id] = true;
        } else if (token == "[UNPROP]" || token == "[REPLACEMENT_SPACE_CHAR]") {
            if (!current.has_value()) return std::nullopt;
            auto tok = next_token(stream);
            if (!tok.has_value()) return std::nullopt;
        }
    }

    if (!total_seen || !seen[0] || !seen[1]) return std::nullopt;
    return widths;
}

}

std::optional<HudFont> HudFont::load(const std::filesystem::path& root) {
    auto f_txd_path = resolve_path(root, "models/fonts.txd");
    auto f_dat_path = resolve_path(root, "data/fonts.dat");
    auto h_txd_path = resolve_path(root, "models/hud.txd");

    if (!f_txd_path || !f_dat_path || !h_txd_path) return std::nullopt;

    auto f_txd = read_binary_file(*f_txd_path);
    auto f_dat = read_binary_file(*f_dat_path);
    auto h_txd = read_binary_file(*h_txd_path);

    if (f_txd.empty() || f_dat.empty() || h_txd.empty()) return std::nullopt;

    return from_bytes(f_txd, f_dat, h_txd);
}

std::optional<HudFont> HudFont::from_bytes(
    std::span<const uint8_t> fonts_txd,
    std::span<const uint8_t> fonts_dat,
    std::span<const uint8_t> hud_txd
) {
    auto widths = parse_widths(fonts_dat);
    if (!widths) return std::nullopt;

    auto fonts = parse_txd(fonts_txd);
    if (!fonts) return std::nullopt;

    for (const char* name : FONT_NAMES) {
        bool found = false;
        for (const auto& im : *fonts) {
            if (to_lower(im.name) == to_lower(name)) {
                if (im.w % 16 != 0 || im.h % 16 != 0) return std::nullopt;
                found = true;
                break;
            }
        }
        if (!found) return std::nullopt;
    }

    auto icons = parse_txd(hud_txd);
    if (!icons || icons->empty()) return std::nullopt;

    HudFont hf;
    hf.fonts = std::move(*fonts);
    hf.icons = std::move(*icons);
    hf.widths = *widths;
    return hf;
}

const Image* HudFont::font_image(size_t font) const {
    if (font >= 2) return nullptr;
    std::string target = to_lower(FONT_NAMES[font]);
    for (const auto& im : fonts) {
        if (to_lower(im.name) == target) return &im;
    }
    return nullptr;
}

const Image* HudFont::icon(std::string_view name) const {
    std::string target = to_lower(name);
    for (const auto& im : icons) {
        if (to_lower(im.name) == target) return &im;
    }
    return nullptr;
}

std::vector<FontQuad> HudFont::layout(size_t font, std::string_view text, float x, float y, float scale) const {
    const Image* img = font_image(font);
    if (!img || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scale) || scale <= 0.0f) {
        return {};
    }

    float cell = 32.0f * scale;
    float bottom = y + cell;
    if (!std::isfinite(cell) || !std::isfinite(bottom) || bottom <= y) {
        return {};
    }

    float pen = x;
    std::vector<FontQuad> quads;
    quads.reserve(text.size());

    for (char c : text) {
        if (c < ' ' || c > '~') continue;
        size_t index = static_cast<size_t>(c - ' ');
        if (index >= GLYPHS) continue;

        float advance = widths[font][index] * scale;
        float next = pen + advance;
        float right = pen + cell;
        if (!std::isfinite(next) || !std::isfinite(right) || next <= pen || right <= pen) break;

        if (c != ' ') {
            float u0 = static_cast<float>(index % 16) / 16.0f;
            float v0 = static_cast<float>(index / 16) / 16.0f;
            quads.push_back(FontQuad{
                img->name,
                u0, v0,
                u0 + (1.0f / 16.0f), v0 + (1.0f / 16.0f),
                pen, y, right, bottom
            });
        }
        pen = next;
    }

    return quads;
}

}
