#pragma once
#include "sa/math.hpp"
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <optional>
#include <span>
#include <filesystem>
#include <cstdint>

namespace sa {

std::string plain(std::string_view text);
uint32_t key_hash(std::string_view key);

class Gxt {
public:
    std::unordered_map<uint32_t, std::string> entries;

    static std::optional<Gxt> parse(std::span<const uint8_t> d);
    std::optional<std::string_view> get(std::string_view key) const;
    size_t size() const { return entries.size(); }
    bool empty() const { return entries.empty(); }
};

struct Zone {
    std::string name;
    int32_t kind = 0;
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};
    int32_t level = 0;
    std::string label;
};

std::vector<Zone> parse_zones(std::string_view text);
const Zone* zone_at(std::span<const Zone> zones, const Vec3& p);

class Names {
public:
    std::optional<Gxt> gxt;
    std::vector<Zone> zones;
    std::string last;

    static Names load(const std::filesystem::path& root);
    std::string text(std::string_view key) const;
    std::optional<std::string> zone_name(const Vec3& p) const;
    std::optional<std::string> entered(const Vec3& p);
};

} // namespace sa
