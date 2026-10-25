#pragma once
#include "math.hpp"
#include "world.hpp"
#include "gl.hpp"
#include "fx.hpp"
#include <span>
#include <vector>
#include <unordered_map>
#include <string>
#include <optional>
#include <chrono>

namespace sa {

struct ViewFrustum {
    Vec3 eye;
    Vec3 fwd;
    Vec3 right;
    Vec3 up;
    float tan_x = 1.0f;
    float tan_y = 1.0f;

    bool sees(const Vec3& c, float r) const;
};

enum class SlotState {
    Unloaded,
    Loaded,
    Failed
};

struct ModelSlot {
    SlotState state = SlotState::Unloaded;
    uint32_t handle = 0;
    uint32_t night = 0;
    Vec3 center;
    float radius = 0.0f;
};

class Streamer {
public:
    explicit Streamer(const World& world);

    void load_def(World& world, GlGpu& gpu, size_t def);
    std::vector<DrawCmd> frame(World& world, GlGpu& gpu, const ViewFrustum& view, float budget_ms = 15.0f);

    const std::unordered_map<std::string, uint32_t>* get_txd(World& world, GlGpu& gpu, const std::string& name);
    uint32_t find_texture(World& world, GlGpu& gpu, const std::string& txd_name, const std::string& tex_name);

    std::vector<ModelSlot> slots;
    std::vector<std::vector<LightFx>> lights;
    std::unordered_map<std::string, std::optional<std::unordered_map<std::string, uint32_t>>> txds;
    std::vector<std::string> failures;
    size_t loaded = 0;
    size_t textures = 0;
    float dist_scale = 1.0f;
    float lod_far = 2900.0f;
    uint32_t hour = 12;
    int32_t area = 0;
    float night = 0.0f;
};

bool is_traffic_light(std::string_view model);

std::vector<Light> frame_lights(
    const Streamer& s,
    std::span<const DrawCmd> draws,
    const Vec3& eye,
    size_t max_count = 300,
    const std::vector<bool>& skip = {}
);

}
