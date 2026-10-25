#pragma once
#include "math.hpp"
#include "rw.hpp"
#include "water.hpp"
#include "gl.hpp"
#include <span>
#include <vector>
#include <filesystem>

namespace sa {

struct Light {
    Vec3 pos;
    Color4 color;
    float size = 0.0f;
};

class Fx {
public:
    Fx() = default;
    Fx(std::vector<WaterPoly> water, uint32_t water_tex, uint32_t corona_tex);

    static Fx load(const std::filesystem::path& root, GlGpu& gpu, std::vector<WaterPoly> water);

    void draw_water(const Vec3& eye, float time, const float color[4], float light) const;
    void draw_lights(std::span<const Light> lights, const Vec3& eye, const Vec3& right, const Vec3& up) const;

    const std::vector<WaterPoly>& water_polys() const { return m_water; }
    uint32_t water_texture() const { return m_water_tex; }
    uint32_t corona_texture() const { return m_corona_tex; }

private:
    std::vector<WaterPoly> m_water;
    uint32_t m_water_tex = 0;
    uint32_t m_corona_tex = 0;
};

} // namespace sa
