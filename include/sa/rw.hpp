#pragma once
#include "math.hpp"
#include <cstdint>
#include <span>
#include <vector>
#include <string>
#include <optional>
#include <cstring>

namespace sa {

constexpr uint32_t RW_STRUCT       = 0x01;
constexpr uint32_t RW_STRING       = 0x02;
constexpr uint32_t RW_EXTENSION    = 0x03;
constexpr uint32_t RW_TEXTURE      = 0x06;
constexpr uint32_t RW_MATERIAL     = 0x07;
constexpr uint32_t RW_MATLIST      = 0x08;
constexpr uint32_t RW_FRAMELIST    = 0x0E;
constexpr uint32_t RW_GEOMETRY     = 0x0F;
constexpr uint32_t RW_CLUMP        = 0x10;
constexpr uint32_t RW_ATOMIC       = 0x14;
constexpr uint32_t RW_RASTER       = 0x15;
constexpr uint32_t RW_TEXDICT      = 0x16;
constexpr uint32_t RW_GEOMLIST     = 0x1A;
constexpr uint32_t RW_BINMESH      = 0x50E;
constexpr uint32_t RW_TWODFX       = 0x253F2F8;
constexpr uint32_t RW_NIGHT_COLORS = 0x253F2F9;
constexpr uint32_t RW_NODE_NAME    = 0x253F2FE;

inline uint32_t rw_lib_version(uint32_t stamp) {
    if ((stamp & 0xFFFF0000u) != 0) {
        return (((stamp >> 14) & 0x3FF00u) + 0x30000u) | ((stamp >> 16) & 0x3Fu);
    } else {
        return stamp << 8;
    }
}

struct RwChunk {
    uint32_t ty = 0;
    uint32_t ver = 0;
    std::span<const uint8_t> data;

    std::vector<RwChunk> children() const;
    std::optional<RwChunk> child(uint32_t target_ty) const;
    std::string string() const;
};

std::optional<std::pair<RwChunk, size_t>> chunk_at(std::span<const uint8_t> d, size_t off);

struct ByteReader {
    std::span<const uint8_t> d;
    size_t o = 0;

    explicit ByteReader(std::span<const uint8_t> data) : d(data), o(0) {}

    std::optional<uint8_t> u8() {
        if (o + 1 > d.size()) return std::nullopt;
        return d[o++];
    }

    std::optional<uint16_t> u16() {
        if (o + 2 > d.size()) return std::nullopt;
        uint16_t v = static_cast<uint16_t>(d[o]) | (static_cast<uint16_t>(d[o + 1]) << 8);
        o += 2;
        return v;
    }

    std::optional<uint32_t> u32() {
        if (o + 4 > d.size()) return std::nullopt;
        uint32_t v;
        std::memcpy(&v, &d[o], 4);
        o += 4;
        return v;
    }

    std::optional<float> f32() {
        auto val = u32();
        if (!val) return std::nullopt;
        float f;
        std::memcpy(&f, &*val, 4);
        return f;
    }

    std::optional<std::span<const uint8_t>> bytes(size_t n) {
        if (o + n > d.size()) return std::nullopt;
        auto slice = d.subspan(o, n);
        o += n;
        return slice;
    }

    bool skip(size_t n) {
        if (o + n > d.size()) return false;
        o += n;
        return true;
    }
};

struct Material {
    Color4 color = {255, 255, 255, 255};
    std::optional<std::string> texture;
    std::array<float, 3> surface = {1.0f, 0.0f, 1.0f};
};

struct LightFx {
    Vec3 pos;
    Color4 color;
    float corona = 0.0f;
};

using FrameMatrix = std::array<std::array<float, 3>, 4>;

struct Geometry {
    std::vector<Vec3> pos;
    std::vector<Vec2> uv;
    std::vector<Color4> color;
    std::vector<Vec3> normal;
    std::vector<Material> materials;
    std::vector<std::vector<uint32_t>> parts;
    bool modulate = false;
    std::vector<LightFx> lights;
    std::vector<Color4> night;
};

struct Model {
    std::vector<Geometry> geoms;

    size_t triangle_count() const {
        size_t count = 0;
        for (const auto& g : geoms) {
            for (const auto& p : g.parts) {
                count += p.size() / 3;
            }
        }
        return count;
    }

    std::pair<Vec3, float> bounds() const;
};

std::optional<Geometry> parse_geometry(const RwChunk& c);
std::optional<Model> parse_dff(std::span<const uint8_t> d);

struct AtomicPart {
    std::string name;
    FrameMatrix matrix;
    Geometry geom;
};

struct FrameInfo {
    std::string name;
    FrameMatrix matrix;
};

std::optional<std::pair<std::vector<AtomicPart>, std::vector<FrameInfo>>> dff_atomics(std::span<const uint8_t> d);
void transform(Geometry& g, const FrameMatrix& m);

}
