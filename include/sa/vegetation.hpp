#pragma once
#include "sa/math.hpp"
#include "sa/world.hpp"
#include "sa/phys.hpp"
#include "sa/paths.hpp"
#include <vector>
#include <string>
#include <string_view>
#include <utility>
#include <span>

namespace sa {

struct Enex {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    Vec2 size{0.8f, 0.8f};
    Vec3 spawn{0.0f, 0.0f, 0.0f};
    float spawn_angle = 0.0f;
    int32_t area = 0;
    std::string name;
};

std::vector<Enex> parse_enex(std::string_view text);
std::vector<Enex> load_enex(const World& world);

bool is_foliage(std::string_view name);
std::pair<std::string_view, float> source_model(std::string_view name);
uint32_t hash_coords(int32_t x, int32_t y);
bool is_grass_surface(uint8_t material);
float segment_distance_2d(const Vec3& p, const Vec3& a, const Vec3& b);
bool path_clear(const Paths& paths, const Vec3& p, float radius);

struct PlantDef {
    size_t def = 0;
    float bottom = 0.0f;
    float radius = 0.0f;
    float height = 0.0f;
};

size_t populate_vegetation(World& world, const Phys& phys, const Paths& paths, std::span<const Enex> entrances = {});

} // namespace sa
