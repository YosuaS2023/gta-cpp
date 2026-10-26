#pragma once
#include "math.hpp"
#include "rw.hpp"
#include "ifp.hpp"
#include <vector>
#include <string>
#include <unordered_map>
#include <optional>
#include <array>
#include <span>

namespace sa {

constexpr uint32_t RW_SKIN  = 0x116;
constexpr uint32_t RW_HANIM = 0x11E;

struct SkeletonBone {
    uint32_t bone_id = 0;
    std::string name;
    size_t frame_index = 0;
    std::optional<size_t> parent;
    uint32_t flags = 0;
};

struct PedFrame {
    std::string name;
    std::optional<uint32_t> bone_id;
    std::optional<size_t> parent;
    Mat4 bind_local;
};

struct Skin {
    std::vector<uint8_t> used_bones;
    std::vector<std::array<uint8_t, 4>> indices;
    std::vector<std::array<float, 4>> weights;
    std::vector<Mat4> inverse_bind;
    std::vector<Mat4> bind_local;
};

struct AimRotation {
    uint32_t bone{3};
    float yaw{0.0f};
    float pitch{0.0f};
};

class Ped {
public:
    std::vector<Geometry> geometries;
    std::vector<Skin> skins;
    std::vector<SkeletonBone> bones;
    std::vector<PedFrame> frames;
    std::unordered_map<std::string, uint32_t> frame_bone_ids;
    std::vector<size_t> order;

    static std::optional<Ped> load(std::span<const uint8_t> dff_data);

    std::vector<Vec3> bind_pose() const;
    std::vector<Vec3> pose(const Animation& anim, float t) const;
    std::vector<Vec3> pose_aim(
        std::optional<std::pair<const Animation*, float>> anim = std::nullopt,
        std::optional<std::pair<const Animation*, float>> over = std::nullopt,
        std::optional<AimRotation> aim = std::nullopt
    ) const;
    std::vector<Vec3> pose_layered(
        const Animation& base, float tb,
        const Animation& over, float to
    ) const;
    std::optional<Mat4> bone_matrix(
        uint32_t id,
        std::optional<std::pair<const Animation*, float>> anim = std::nullopt,
        std::optional<std::pair<const Animation*, float>> over = std::nullopt,
        std::optional<AimRotation> aim = std::nullopt
    ) const;
};

}
