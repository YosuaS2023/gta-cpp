#include "sa/gxt.hpp"
#include "sa/dat.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <cmath>
#include <algorithm>
#include <limits>
#include <cstring>

namespace sa {

std::string plain(std::string_view text) {
    std::string out;
    std::string_view r = text;
    while (true) {
        size_t pos = r.find('~');
        if (pos == std::string_view::npos) break;
        out.append(r.substr(0, pos));
        r = r.substr(pos + 1);
        size_t end = r.find('~');
        if (end == std::string_view::npos) break;
        std::string_view token = r.substr(0, end);
        r = r.substr(end + 1);
        if (token == "n") {
            out.push_back('\n');
        } else if (token == "VEHICLE_ENTER_EXIT") {
            out.push_back('F');
        } else if (token == "GO_FORWARD") {
            out.push_back('W');
        } else if (token == "GO_BACK") {
            out.push_back('S');
        } else if (token == "GO_LEFT") {
            out.push_back('A');
        } else if (token == "GO_RIGHT") {
            out.push_back('D');
        } else if (token == "PED_SPRINT") {
            out.append("SHIFT");
        }
    }
    out.append(r);
    return out;
}

uint32_t key_hash(std::string_view key) {
    uint32_t c = 0xFFFFFFFFu;
    for (char ch : key) {
        uint8_t b = static_cast<uint8_t>(std::toupper(static_cast<unsigned char>(ch)));
        c ^= static_cast<uint32_t>(b);
        for (int i = 0; i < 8; ++i) {
            c = (c & 1) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
        }
    }
    return c;
}

static inline std::optional<uint32_t> u32_at(std::span<const uint8_t> d, size_t o) {
    if (o + 4 > d.size()) return std::nullopt;
    uint32_t val = static_cast<uint32_t>(d[o]) |
                   (static_cast<uint32_t>(d[o + 1]) << 8) |
                   (static_cast<uint32_t>(d[o + 2]) << 16) |
                   (static_cast<uint32_t>(d[o + 3]) << 24);
    return val;
}

static inline std::optional<uint16_t> u16_at(std::span<const uint8_t> d, size_t o) {
    if (o + 2 > d.size()) return std::nullopt;
    uint16_t val = static_cast<uint16_t>(d[o]) | (static_cast<uint16_t>(d[o + 1]) << 8);
    return val;
}

static std::string decode_gxt_bytes(std::span<const uint8_t> bytes) {
    std::string s;
    s.reserve(bytes.size());
    for (uint8_t b : bytes) {
        if (b >= 0x20 && b <= 0x7E) {
            s.push_back(static_cast<char>(b));
        } else if (b >= 0x80) {
            s.push_back(static_cast<char>(b));
        } else {
            s.push_back(' ');
        }
    }
    return s;
}

std::optional<Gxt> Gxt::parse(std::span<const uint8_t> d) {
    if (d.size() < 12) return std::nullopt;
    if (std::memcmp(&d[4], "TABL", 4) != 0) return std::nullopt;

    auto bits = u16_at(d, 2);
    auto tabl = u32_at(d, 8);
    if (!bits || !tabl || *bits != 8) return std::nullopt;

    Gxt gxt;
    size_t num_tables = static_cast<size_t>(*tabl) / 12;

    for (size_t t = 0; t < num_tables; ++t) {
        size_t e = 12 + t * 12;
        auto off = u32_at(d, e + 8);
        if (!off) break;

        bool main = (e + 4 <= d.size() && std::memcmp(&d[e], "MAIN", 4) == 0);
        size_t o = static_cast<size_t>(*off) + (main ? 0 : 8);

        if (o + 8 > d.size() || std::memcmp(&d[o], "TKEY", 4) != 0) continue;
        auto klen = u32_at(d, o + 4);
        if (!klen) continue;

        size_t keys = o + 8;
        o = keys + static_cast<size_t>(*klen);

        if (o + 8 > d.size() || std::memcmp(&d[o], "TDAT", 4) != 0) continue;
        size_t dat = o + 8;

        size_t num_keys = static_cast<size_t>(*klen) / 8;
        for (size_t k = 0; k < num_keys; ++k) {
            auto so = u32_at(d, keys + k * 8);
            auto hash = u32_at(d, keys + k * 8 + 4);
            if (!so || !hash) break;

            size_t start = dat + static_cast<size_t>(*so);
            if (start >= d.size()) continue;

            size_t end = start;
            while (end < d.size() && d[end] != 0) {
                ++end;
            }

            gxt.entries.try_emplace(*hash, decode_gxt_bytes(d.subspan(start, end - start)));
        }
    }

    if (gxt.entries.empty()) return std::nullopt;
    return gxt;
}

std::optional<std::string_view> Gxt::get(std::string_view key) const {
    uint32_t h = key_hash(key);
    auto it = entries.find(h);
    if (it != entries.end()) return it->second;
    return std::nullopt;
}

std::vector<Zone> parse_zones(std::string_view text) {
    std::vector<Zone> out;
    std::istringstream stream{std::string(text)};
    std::string raw;
    std::string sec;

    auto trim_s = [](std::string_view s) -> std::string {
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) ++start;
        size_t end = s.size();
        while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) --end;
        return std::string(s.substr(start, end - start));
    };

    auto to_lower_s = [](std::string_view s) -> std::string {
        std::string res;
        res.reserve(s.size());
        for (char c : s) res.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        return res;
    };

    while (std::getline(stream, raw)) {
        size_t hash_pos = raw.find('#');
        std::string line = trim_s(hash_pos != std::string::npos ? raw.substr(0, hash_pos) : raw);
        if (line.empty()) continue;

        std::string low = to_lower_s(line);
        if (sec.empty()) {
            sec = low;
            continue;
        }
        if (low == "end") {
            sec.clear();
            continue;
        }

        std::vector<std::string> f;
        std::istringstream rss{line};
        std::string item;
        while (std::getline(rss, item, ',')) {
            f.push_back(trim_s(item));
        }

        if (f.size() < 10) continue;

        auto parse_f = [&](size_t idx) -> float {
            try { return std::stof(f[idx]); } catch (...) { return 0.0f; }
        };
        auto parse_i = [&](size_t idx) -> int32_t {
            try { return std::stoi(f[idx]); } catch (...) { return 0; }
        };

        Zone z;
        z.name = f[0];
        z.kind = parse_i(1);
        z.min = Vec3{parse_f(2), parse_f(3), parse_f(4)};
        z.max = Vec3{parse_f(5), parse_f(6), parse_f(7)};
        z.level = parse_i(8);
        z.label = f[9];
        out.push_back(std::move(z));
    }
    return out;
}

const Zone* zone_at(std::span<const Zone> zones, const Vec3& p) {
    const Zone* best = nullptr;
    float best_area = std::numeric_limits<float>::infinity();

    for (const auto& z : zones) {
        float x_min = std::min(z.min.x, z.max.x);
        float x_max = std::max(z.min.x, z.max.x);
        float y_min = std::min(z.min.y, z.max.y);
        float y_max = std::max(z.min.y, z.max.y);
        float z_min = std::min(z.min.z, z.max.z);
        float z_max = std::max(z.min.z, z.max.z);

        if (p.x >= x_min && p.x <= x_max &&
            p.y >= y_min && p.y <= y_max &&
            p.z >= z_min && p.z <= z_max) {
            float area = std::abs(z.max.x - z.min.x) * std::abs(z.max.y - z.min.y);
            if (area < best_area) {
                best_area = area;
                best = &z;
            }
        }
    }
    return best;
}

Names Names::load(const std::filesystem::path& root) {
    Names names;

    auto read_file = [&](std::string_view rel) -> std::optional<std::vector<uint8_t>> {
        if (auto p = resolve_path(root, rel)) {
            std::ifstream f(*p, std::ios::binary);
            if (f.is_open()) {
                return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            }
        }
        return std::nullopt;
    };

    if (auto gxt_data = read_file("text/american.gxt")) {
        names.gxt = Gxt::parse(*gxt_data);
    }

    if (auto info_data = read_file("data/info.zon")) {
        std::string_view text(reinterpret_cast<const char*>(info_data->data()), info_data->size());
        auto z = parse_zones(text);
        names.zones.insert(names.zones.end(), std::make_move_iterator(z.begin()), std::make_move_iterator(z.end()));
    }

    if (auto map_data = read_file("data/map.zon")) {
        std::string_view text(reinterpret_cast<const char*>(map_data->data()), map_data->size());
        auto z = parse_zones(text);
        names.zones.insert(names.zones.end(), std::make_move_iterator(z.begin()), std::make_move_iterator(z.end()));
    }

    std::cout << "[TEXT] " << (names.gxt ? names.gxt->size() : 0) << " GXT strings, "
              << names.zones.size() << " navigation zones\n";

    return names;
}

std::string Names::text(std::string_view key) const {
    if (gxt) {
        if (auto val = gxt->get(key)) {
            return std::string(*val);
        }
    }
    return std::string(key);
}

std::optional<std::string> Names::zone_name(const Vec3& p) const {
    if (const auto* z = zone_at(zones, p)) {
        return text(z->label);
    }
    return std::nullopt;
}

std::optional<std::string> Names::entered(const Vec3& p) {
    auto n = zone_name(p);
    if (!n) return std::nullopt;
    if (*n == last) return std::nullopt;
    last = *n;
    return n;
}

} // namespace sa
