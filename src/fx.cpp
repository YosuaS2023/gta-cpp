#include "sa/fx.hpp"
#include "sa/dat.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cmath>

namespace sa {

static bool iequals_str(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::optional<std::vector<uint8_t>> read_bin(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f.is_open()) return std::nullopt;
    auto size = f.tellg();
    if (size <= 0) return std::vector<uint8_t>{};
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(buf.data()), size);
    return buf;
}

Fx::Fx(std::vector<WaterPoly> water, uint32_t water_tex, uint32_t corona_tex)
    : m_water(std::move(water)), m_water_tex(water_tex), m_corona_tex(corona_tex) {}

Fx Fx::load(const std::filesystem::path& root, GlGpu& gpu, std::vector<WaterPoly> water) {
    uint32_t water_tex = 0;
    uint32_t corona_tex = 0;

    auto part_path = resolve_path(root, "models/particle.txd");
    if (part_path) {
        if (auto bytes = read_bin(*part_path)) {
            if (auto images = parse_txd(*bytes)) {
                const char* water_wants[] = {"waterclear256", "water_clear256", "seabd32"};
                for (const char* want : water_wants) {
                    auto it = std::find_if(images->begin(), images->end(), [&](const Image& img) {
                        return iequals_str(img.name, want);
                    });
                    if (it != images->end()) {
                        water_tex = gpu.texture(*it);
                        break;
                    }
                }

                const char* corona_wants[] = {"coronastar", "corona", "coronamoon"};
                for (const char* want : corona_wants) {
                    auto it = std::find_if(images->begin(), images->end(), [&](const Image& img) {
                        return iequals_str(img.name, want);
                    });
                    if (it != images->end()) {
                        corona_tex = gpu.texture(*it);
                        break;
                    }
                }
            }
        }
    }

    std::cout << "fx: " << water.size() << " water polygons, water texture "
              << (water_tex != 0 ? "loaded" : "missing")
              << ", corona texture " << (corona_tex != 0 ? "loaded" : "missing") << "\n";

    return Fx(std::move(water), water_tex, corona_tex);
}

void Fx::draw_water(const Vec3& eye, float time, const float color[4], float light) const {
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (m_water_tex != 0) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, m_water_tex);
    } else {
        glDisable(GL_TEXTURE_2D);
    }

    float l = std::clamp(light, 0.25f, 1.0f);
    auto c = [&](size_t k) -> uint8_t {
        float val = (color[k] / 255.0f * l + 0.15f);
        return static_cast<uint8_t>(std::min(val, 1.0f) * 255.0f);
    };
    uint8_t a = static_cast<uint8_t>(std::clamp(color[3], 110.0f, 230.0f));
    glColor4ub(c(0), c(1), c(2), a);

    float s = time * 0.02f;

    for (const auto& p : m_water) {
        if ((p.flags & 1) == 0) continue;
        const auto& v = p.vertices;
        if (v.empty()) continue;

        bool near_water = false;
        for (const auto& q : v) {
            if (std::abs(q.position.x - eye.x) < 2500.0f && std::abs(q.position.y - eye.y) < 2500.0f) {
                near_water = true;
                break;
            }
        }
        if (!near_water && v.size() == 4) {
            if ((v[0].position.x - eye.x) * (v[3].position.x - eye.x) < 0.0f) {
                near_water = true;
            }
        }
        if (!near_water) continue;

        const size_t quad_order[6] = {0, 1, 2, 1, 3, 2};
        const size_t tri_order[3] = {0, 1, 2};
        const size_t* order = (v.size() >= 4) ? quad_order : tri_order;
        size_t count = (v.size() >= 4) ? 6 : 3;

        glBegin(GL_TRIANGLES);
        for (size_t i = 0; i < count; ++i) {
            size_t idx = order[i];
            const auto& q = v[idx].position;
            glTexCoord2f(q.x / 12.0f + s, q.y / 12.0f + s * 0.6f);
            glVertex3f(q.x, q.y, q.z);
        }
        glEnd();
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
}

void Fx::draw_lights(std::span<const Light> lights, const Vec3& eye, const Vec3& right, const Vec3& up) const {
    if (lights.empty()) return;

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_FOG);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    if (m_corona_tex != 0) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, m_corona_tex);
    } else {
        glDisable(GL_TEXTURE_2D);
    }

    glBegin(GL_QUADS);
    for (const auto& l : lights) {
        float dx = l.pos.x - eye.x;
        float dy = l.pos.y - eye.y;
        float dz = l.pos.z - eye.z;
        float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        float s = std::clamp(l.size, 0.3f, 4.0f) * (1.0f + d / 120.0f);
        float fade = std::clamp(1.0f - d / 600.0f, 0.0f, 1.0f);
        glColor4ub(l.color[0], l.color[1], l.color[2], static_cast<uint8_t>(fade * 220.0f));

        struct QuadVertex {
            float u, v, a, b;
        };
        const QuadVertex qv[4] = {
            {0.0f, 0.0f, -1.0f, -1.0f},
            {1.0f, 0.0f,  1.0f, -1.0f},
            {1.0f, 1.0f,  1.0f,  1.0f},
            {0.0f, 1.0f, -1.0f,  1.0f}
        };

        for (const auto& q : qv) {
            glTexCoord2f(q.u, q.v);
            glVertex3f(
                l.pos.x + (right.x * q.a + up.x * q.b) * s,
                l.pos.y + (right.y * q.a + up.y * q.b) * s,
                l.pos.z + (right.z * q.a + up.z * q.b) * s
            );
        }
    }
    glEnd();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_FOG);
}

} // namespace sa
