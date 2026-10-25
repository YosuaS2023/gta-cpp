#pragma once
#include "math.hpp"
#include <string>
#include <vector>
#include <optional>
#include <span>
#include <cstdint>
#include <algorithm>

namespace sa {

struct Keyframe {
    float time = 0.0f;
    Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    std::optional<Vec3> translation;

    bool operator==(const Keyframe& o) const {
        return std::abs(time - o.time) < 1e-4f &&
               std::abs(rotation.x - o.rotation.x) < 1e-4f &&
               std::abs(rotation.y - o.rotation.y) < 1e-4f &&
               std::abs(rotation.z - o.rotation.z) < 1e-4f &&
               std::abs(rotation.w - o.rotation.w) < 1e-4f &&
               translation.has_value() == o.translation.has_value() &&
               (!translation.has_value() ||
                (std::abs(translation->x - o.translation->x) < 1e-4f &&
                 std::abs(translation->y - o.translation->y) < 1e-4f &&
                 std::abs(translation->z - o.translation->z) < 1e-4f));
    }
};

struct BoneTrack {
    std::string name;
    uint32_t bone_id = 0;
    std::vector<Keyframe> keyframes;
};

struct Animation {
    std::string name;
    std::vector<BoneTrack> bones;

    float duration() const {
        float max_t = 0.0f;
        for (const auto& b : bones) {
            if (!b.keyframes.empty()) {
                max_t = std::max(max_t, b.keyframes.back().time);
            }
        }
        return std::max(0.1f, max_t);
    }
};

struct IfpPackage {
    std::string name;
    std::vector<Animation> animations;
};

std::optional<Vec4> slerp(Vec4 a, Vec4 b, float t);
std::optional<Keyframe> sample_bone(const BoneTrack& bone, float t);
std::optional<IfpPackage> parse_ifp(std::span<const uint8_t> data);

}
