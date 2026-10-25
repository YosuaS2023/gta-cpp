#include "sa/water.hpp"
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <string>

namespace sa {

static std::string_view trim_sv(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

static bool iequals_sv(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::optional<uint32_t> parse_u32(std::string_view s) {
    if (s.empty()) return std::nullopt;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
    }
    uint32_t val = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), val);
    if (ec != std::errc{} || ptr != s.data() + s.size()) {
        return std::nullopt;
    }
    return val;
}

static std::optional<float> parse_f32(std::string_view s) {
    if (s.empty()) return std::nullopt;
    std::string str(s);
    char* end = nullptr;
    float val = std::strtof(str.c_str(), &end);
    if (end != str.c_str() + str.size()) {
        return std::nullopt;
    }
    if (!std::isfinite(val)) {
        return std::nullopt;
    }
    return val;
}

static std::optional<WaterPoly> parse_poly(const std::vector<std::string_view>& tokens) {
    size_t n = 0;
    if (tokens.size() == 22) {
        n = 3;
    } else if (tokens.size() == 29) {
        n = 4;
    } else {
        return std::nullopt;
    }

    auto flags_opt = parse_u32(tokens.back());
    if (!flags_opt) return std::nullopt;

    std::vector<WaterVertex> vertices;
    vertices.reserve(n);

    for (size_t vi = 0; vi < n; ++vi) {
        float f[7];
        for (size_t i = 0; i < 7; ++i) {
            auto val = parse_f32(tokens[vi * 7 + i]);
            if (!val) return std::nullopt;
            f[i] = *val;
        }
        vertices.push_back(WaterVertex{
            Vec3{f[0], f[1], f[2]},
            Vec2{f[3], f[4]},
            f[5],
            f[6]
        });
    }

    return WaterPoly{std::move(vertices), *flags_opt};
}

std::vector<WaterPoly> parse_water(std::string_view text) {
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }

    std::vector<WaterPoly> polys;
    size_t pos = 0;

    while (pos < text.size()) {
        size_t next_line = text.find('\n', pos);
        std::string_view line = (next_line != std::string_view::npos)
            ? text.substr(pos, next_line - pos)
            : text.substr(pos);

        pos = (next_line != std::string_view::npos) ? (next_line + 1) : text.size();

        size_t comment_pos = line.find('#');
        if (comment_pos != std::string_view::npos) {
            line = line.substr(0, comment_pos);
        }
        size_t slash_pos = line.find("//");
        if (slash_pos != std::string_view::npos) {
            line = line.substr(0, slash_pos);
        }

        line = trim_sv(line);
        if (line.empty() || iequals_sv(line, "processed")) {
            continue;
        }

        std::vector<std::string_view> tokens;
        size_t tpos = 0;
        while (tpos < line.size()) {
            while (tpos < line.size() && std::isspace(static_cast<unsigned char>(line[tpos]))) {
                ++tpos;
            }
            if (tpos >= line.size()) break;
            size_t tend = tpos;
            while (tend < line.size() && !std::isspace(static_cast<unsigned char>(line[tend]))) {
                ++tend;
            }
            tokens.push_back(line.substr(tpos, tend - tpos));
            tpos = tend;
        }

        if (auto p = parse_poly(tokens)) {
            polys.push_back(std::move(*p));
        }
    }

    return polys;
}

std::optional<float> surface(std::span<const WaterPoly> polys, float x, float y) {
    for (const auto& p : polys) {
        if ((p.flags & 1) == 0) continue;
        const size_t tri_indices[2][3] = {
            {0, 1, 2},
            {1, 3, 2}
        };
        for (const auto& idx : tri_indices) {
            if (idx[0] >= p.vertices.size() || idx[1] >= p.vertices.size() || idx[2] >= p.vertices.size()) {
                continue;
            }
            const auto& a = p.vertices[idx[0]].position;
            const auto& b = p.vertices[idx[1]].position;
            const auto& c = p.vertices[idx[2]].position;

            float det = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
            if (std::abs(det) < 1e-6f) continue;

            float u = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / det;
            float v = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / det;

            if (u >= 0.0f && v >= 0.0f && (u + v) <= 1.0f) {
                return u * a.z + v * b.z + (1.0f - u - v) * c.z;
            }
        }
    }
    return std::nullopt;
}

} // namespace sa
