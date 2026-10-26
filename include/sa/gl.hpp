#pragma once
#include "math.hpp"
#include "rw.hpp"
#include "txd.hpp"
#include <vector>
#include <cstdint>

namespace sa {

struct DrawCmd {
    uint32_t handle = 0;
    Mat4 mat;
    size_t def = 0;
};

class GlGpu {
public:
    GlGpu();
    ~GlGpu();

    uint32_t texture(const Image& img);
    uint32_t model(const Model& m, const std::vector<std::vector<uint32_t>>& tex, bool night = false);
    uint32_t foliage_model(const Model& m, const std::vector<std::vector<uint32_t>>& tex, bool night = false);
    uint32_t vehicle_model(const Model& m, const std::vector<std::vector<uint32_t>>& tex);
    void free_model(uint32_t h);
    void free_texture(uint32_t h);

    uint32_t white_texture() const { return m_white; }

private:
    uint32_t m_white = 0;
};

Mat4 projection_matrix(float fov_y, float aspect, float near_z, float far_z);
void view_matrix(const Vec3& eye, float yaw, float pitch, Mat4& out_view, Vec3& out_fwd, Vec3& out_right, Vec3& out_up);
void setup_vehicle_lighting(float ambient);
void setup_vehicle_lighting(const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir);
void end_vehicle_lighting();

void render_frame(
    int width, int height,
    const Mat4& proj, const Mat4& view,
    const Vec3& sky_top, const Vec3& sky_horizon,
    float ambient, float fog_far, float fog_start,
    const std::vector<DrawCmd>& draws
);

void render_frame(
    int width, int height,
    const Mat4& proj, const Mat4& view,
    const Vec3& sky_top, const Vec3& sky_horizon,
    const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir,
    float fog_far, float fog_start,
    const std::vector<DrawCmd>& draws
);

}
