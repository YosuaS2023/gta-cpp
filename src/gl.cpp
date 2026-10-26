#include "sa/gl.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cmath>
#include <algorithm>

namespace sa {

static void bleed_texture(size_t w, size_t h, uint8_t* px) {
    std::vector<bool> known(w * h);
    bool any_known = false;
    bool all_known = true;

    for (size_t i = 0; i < w * h; ++i) {
        bool k = (px[i * 4 + 3] >= 128);
        known[i] = k;
        if (k) any_known = true;
        else all_known = false;
    }

    if (all_known || !any_known) return;

    for (int iter = 0; iter < 16; ++iter) {
        auto next = known;
        bool changed = false;

        for (size_t y = 0; y < h; ++y) {
            for (size_t x = 0; x < w; ++x) {
                size_t i = y * w + x;
                if (known[i]) continue;

                uint32_t s[3] = {0, 0, 0};
                uint32_t n = 0;
                int dxs[4] = {-1, 1, 0, 0};
                int dys[4] = {0, 0, -1, 1};

                for (int d = 0; d < 4; ++d) {
                    int nx = (static_cast<int>(x) + dxs[d]) % static_cast<int>(w);
                    if (nx < 0) nx += static_cast<int>(w);
                    int ny = (static_cast<int>(y) + dys[d]) % static_cast<int>(h);
                    if (ny < 0) ny += static_cast<int>(h);

                    size_t j = static_cast<size_t>(ny) * w + static_cast<size_t>(nx);
                    if (known[j]) {
                        for (int c = 0; c < 3; ++c) {
                            s[c] += px[j * 4 + c];
                        }
                        n += 1;
                    }
                }

                if (n > 0) {
                    for (int c = 0; c < 3; ++c) {
                        px[i * 4 + c] = static_cast<uint8_t>(s[c] / n);
                    }
                    next[i] = true;
                    changed = true;
                }
            }
        }
        known = next;
        if (!changed) break;
    }
}

struct MipLevel {
    size_t w = 0;
    size_t h = 0;
    std::vector<uint8_t> data;
};

static std::vector<MipLevel> generate_mips(size_t w, size_t h, const std::vector<uint8_t>& px) {
    std::vector<uint8_t> base = px;
    bleed_texture(w, h, base.data());

    std::vector<MipLevel> out;
    out.push_back({w, h, std::move(base)});

    while (out.back().w > 1 || out.back().h > 1) {
        const auto& prev = out.back();
        size_t pw = prev.w, ph = prev.h;
        size_t nw = std::max<size_t>(1, pw / 2);
        size_t nh = std::max<size_t>(1, ph / 2);

        std::vector<uint8_t> n(nw * nh * 4, 0);

        for (size_t y = 0; y < nh; ++y) {
            for (size_t x = 0; x < nw; ++x) {
                uint32_t rgb[3] = {0, 0, 0};
                uint32_t plain[3] = {0, 0, 0};
                uint32_t wsum = 0;
                uint32_t a = 0;

                for (size_t dy = 0; dy < 2; ++dy) {
                    for (size_t dx = 0; dx < 2; ++dx) {
                        size_t sx = std::min(x * 2 + dx, pw - 1);
                        size_t sy = std::min(y * 2 + dy, ph - 1);
                        size_t q_idx = (sy * pw + sx) * 4;

                        uint32_t alpha_w = prev.data[q_idx + 3];
                        for (int c = 0; c < 3; ++c) {
                            rgb[c] += prev.data[q_idx + c] * alpha_w;
                            plain[c] += prev.data[q_idx + c];
                        }
                        wsum += alpha_w;
                        a += alpha_w;
                    }
                }

                size_t o = (y * nw + x) * 4;
                for (int c = 0; c < 3; ++c) {
                    n[o + c] = static_cast<uint8_t>(wsum > 0 ? (rgb[c] / wsum) : (plain[c] / 4));
                }
                n[o + 3] = static_cast<uint8_t>(a / 4);
            }
        }

        out.push_back({nw, nh, std::move(n)});
    }
    return out;
}

GlGpu::GlGpu() {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &m_white);
    glBindTexture(GL_TEXTURE_2D, m_white);
    uint8_t px[4] = {255, 255, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

GlGpu::~GlGpu() {
    if (m_white != 0) {
        glDeleteTextures(1, &m_white);
    }
}

uint32_t GlGpu::texture(const Image& img) {
    if (img.rgba.empty() || img.w == 0 || img.h == 0) return 0;
    uint32_t t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);

    auto mips = generate_mips(img.w, img.h, img.rgba);
    for (size_t lvl = 0; lvl < mips.size(); ++lvl) {
        glTexImage2D(
            GL_TEXTURE_2D, static_cast<GLint>(lvl), GL_RGBA,
            static_cast<GLsizei>(mips[lvl].w), static_cast<GLsizei>(mips[lvl].h),
            0, GL_RGBA, GL_UNSIGNED_BYTE, mips[lvl].data.data()
        );
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return t;
}

static uint32_t build_lit(const Model& m, const std::vector<std::vector<uint32_t>>& tex, bool night, bool foliage, uint32_t white_tex) {
    uint32_t list = glGenLists(1);
    if (list == 0) return 0;

    glNewList(list, GL_COMPILE);
    if (foliage) {
        glShadeModel(GL_SMOOTH);
        glAlphaFunc(GL_GREATER, 0.3f);
    }
    Vec3 sun{0.45f, 0.35f, 0.82f};

    for (size_t gi = 0; gi < m.geoms.size(); ++gi) {
        const auto& g = m.geoms[gi];
        const auto& gt = (gi < tex.size()) ? tex[gi] : std::vector<uint32_t>{};

        for (size_t mi = 0; mi < g.parts.size(); ++mi) {
            const auto& part = g.parts[mi];
            if (part.empty()) continue;

            const auto& mat = g.materials[mi];
            uint32_t t = (mi < gt.size() && gt[mi] != 0) ? gt[mi] : white_tex;
            glBindTexture(GL_TEXTURE_2D, t);

            glBegin(GL_TRIANGLES);
            for (uint32_t idx : part) {
                size_t i = static_cast<size_t>(idx);
                if (i >= g.pos.size()) continue;

                Vec4 shade{0.85f, 0.85f, 0.85f, 1.0f};
                if (night && i < g.night.size()) {
                    const auto& c = g.night[i];
                    shade = {std::min(1.1f * c[0] / 255.0f, 1.0f), std::min(1.1f * c[1] / 255.0f, 1.0f), std::min(1.1f * c[2] / 255.0f, 1.0f), c[3] / 255.0f};
                } else if (i < g.color.size()) {
                    const auto& c = g.color[i];
                    shade = {std::min(1.1f * c[0] / 255.0f, 1.0f), std::min(1.1f * c[1] / 255.0f, 1.0f), std::min(1.1f * c[2] / 255.0f, 1.0f), c[3] / 255.0f};
                } else if (i < g.normal.size()) {
                    const auto& n = g.normal[i];
                    float dot = std::max(0.0f, n.x * sun.x + n.y * sun.y + n.z * sun.z);
                    float l = 0.6f + 0.4f * dot;
                    shade = {l, l, l, 1.0f};
                }

                Color4 mc = g.modulate ? mat.color : Color4{255, 255, 255, 255};
                uint8_t cr = static_cast<uint8_t>(std::min(shade.x * mc[0], 255.0f));
                uint8_t cg = static_cast<uint8_t>(std::min(shade.y * mc[1], 255.0f));
                uint8_t cb = static_cast<uint8_t>(std::min(shade.z * mc[2], 255.0f));
                uint8_t ca = static_cast<uint8_t>(std::min(shade.w * mc[3], 255.0f));
                glColor4ub(cr, cg, cb, ca);

                if (i < g.uv.size()) {
                    glTexCoord2f(g.uv[i].x, g.uv[i].y);
                }
                glVertex3f(g.pos[i].x, g.pos[i].y, g.pos[i].z);
            }
            glEnd();
        }
    }

    if (foliage) {
        glShadeModel(GL_FLAT);
        glAlphaFunc(GL_GREATER, 0.4f);
    }
    glEndList();
    return list;
}

uint32_t GlGpu::model(const Model& m, const std::vector<std::vector<uint32_t>>& tex, bool night) {
    return build_lit(m, tex, night, false, m_white);
}

uint32_t GlGpu::foliage_model(const Model& m, const std::vector<std::vector<uint32_t>>& tex, bool night) {
    return build_lit(m, tex, night, true, m_white);
}

static std::pair<std::array<float, 4>, std::array<float, 4>> vehicle_material_terms(Color4 color, const std::array<float, 3>& surface) {
    auto term = [&](float strength) -> std::array<float, 4> {
        float s = std::isfinite(strength) ? std::max(0.0f, strength) : 1.0f;
        return {
            (color[0] / 255.0f) * s,
            (color[1] / 255.0f) * s,
            (color[2] / 255.0f) * s,
            color[3] / 255.0f
        };
    };
    return {term(surface[0]), term(surface[2])};
}

static Vec3 triangle_normal(const Geometry& g, uint32_t i0, uint32_t i1, uint32_t i2) {
    if (i0 >= g.pos.size() || i1 >= g.pos.size() || i2 >= g.pos.size()) return {0.0f, 0.0f, 1.0f};
    const auto& a = g.pos[i0];
    const auto& b = g.pos[i1];
    const auto& c = g.pos[i2];
    Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z};
    Vec3 v{c.x - a.x, c.y - a.y, c.z - a.z};
    Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
    float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (len > 1e-8f) return {n.x / len, n.y / len, n.z / len};
    return {0.0f, 0.0f, 1.0f};
}

uint32_t GlGpu::vehicle_model(const Model& m, const std::vector<std::vector<uint32_t>>& tex) {
    uint32_t list = glGenLists(1);
    if (list == 0) return 0;
    glNewList(list, GL_COMPILE);

    for (size_t gi = 0; gi < m.geoms.size(); ++gi) {
        const auto& g = m.geoms[gi];
        const auto& gt = (gi < tex.size()) ? tex[gi] : std::vector<uint32_t>{};

        for (size_t mi = 0; mi < g.parts.size(); ++mi) {
            const auto& part = g.parts[mi];
            if (part.empty()) continue;

            const auto& mat = g.materials[mi];
            Color4 color = mat.color;
            auto [amb, diff] = vehicle_material_terms(color, mat.surface);
            glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, amb.data());
            glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, diff.data());

            uint32_t t = (mi < gt.size() && gt[mi] != 0) ? gt[mi] : m_white;
            glBindTexture(GL_TEXTURE_2D, t);

            glBegin(GL_TRIANGLES);
            for (size_t tri = 0; tri + 2 < part.size(); tri += 3) {
                uint32_t idx0 = part[tri];
                uint32_t idx1 = part[tri + 1];
                uint32_t idx2 = part[tri + 2];
                Vec3 fallback = triangle_normal(g, idx0, idx1, idx2);

                for (uint32_t idx : {idx0, idx1, idx2}) {
                    size_t i = idx;
                    if (i >= g.pos.size()) continue;

                    Color4 pre = (i < g.color.size()) ? g.color[i] : Color4{255, 255, 255, 255};
                    float pr = std::clamp(static_cast<float>(pre[0]) / 255.0f, 0.65f, 1.0f);
                    float pg = std::clamp(static_cast<float>(pre[1]) / 255.0f, 0.65f, 1.0f);
                    float pb = std::clamp(static_cast<float>(pre[2]) / 255.0f, 0.65f, 1.0f);
                    uint8_t cr = static_cast<uint8_t>(std::clamp(pr * color[0], 0.0f, 255.0f));
                    uint8_t cg = static_cast<uint8_t>(std::clamp(pg * color[1], 0.0f, 255.0f));
                    uint8_t cb = static_cast<uint8_t>(std::clamp(pb * color[2], 0.0f, 255.0f));
                    glColor4ub(cr, cg, cb, color[3]);

                    Vec3 n = (i < g.normal.size()) ? g.normal[i] : fallback;
                    glNormal3f(n.x, n.y, n.z);

                    if (i < g.uv.size()) {
                        glTexCoord2f(g.uv[i].x, g.uv[i].y);
                    }
                    glVertex3f(g.pos[i].x, g.pos[i].y, g.pos[i].z);
                }
            }
            glEnd();
        }
    }

    glEndList();
    return list;
}

void setup_vehicle_lighting(const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir) {
    glDisable(GL_FOG);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_NORMALIZE);
    glShadeModel(GL_SMOOTH);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    float a_val_x = std::clamp(ambient.x + 0.15f, 0.20f, 1.0f);
    float a_val_y = std::clamp(ambient.y + 0.15f, 0.20f, 1.0f);
    float a_val_z = std::clamp(ambient.z + 0.15f, 0.20f, 1.0f);
    float amb[4] = {a_val_x, a_val_y, a_val_z, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);

    float sun_pos[4] = {sun_dir.x, sun_dir.y, sun_dir.z, 0.0f};
    float diff[4] = {directional.x, directional.y, directional.z, 1.0f};
    float zero[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, sun_pos);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diff);
    glLightfv(GL_LIGHT0, GL_AMBIENT, zero);
    glEnable(GL_LIGHT0);

    float spec[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
}

void setup_vehicle_lighting(float ambient) {
    setup_vehicle_lighting(
        Vec3{ambient, ambient, ambient},
        Vec3{0.35f, 0.35f, 0.35f},
        Vec3{0.45f, 0.35f, 0.82f}
    );
}

void end_vehicle_lighting() {
    glEnable(GL_FOG);
    glDisable(GL_LIGHT0);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_FALSE);
    glDisable(GL_NORMALIZE);
    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
    glShadeModel(GL_FLAT);

    float one[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float zero[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, one);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, zero);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

void GlGpu::free_model(uint32_t h) {
    if (h != 0) glDeleteLists(h, 1);
}

void GlGpu::free_texture(uint32_t h) {
    if (h != 0 && h != m_white) glDeleteTextures(1, &h);
}

Mat4 projection_matrix(float fov_y, float aspect, float near_z, float far_z) {
    float f = 1.0f / std::tan(fov_y * 0.5f);
    Mat4 p;
    p.m = {
        f / aspect, 0.0f, 0.0f,                                   0.0f,
        0.0f,       f,    0.0f,                                   0.0f,
        0.0f,       0.0f, (far_z + near_z) / (near_z - far_z),    -1.0f,
        0.0f,       0.0f, 2.0f * far_z * near_z / (near_z - far_z), 0.0f
    };
    return p;
}

void view_matrix(const Vec3& eye, float yaw, float pitch, Mat4& out_view, Vec3& out_fwd, Vec3& out_right, Vec3& out_up) {
    float cy = std::cos(yaw), sy = std::sin(yaw);
    float cp = std::cos(pitch), sp = std::sin(pitch);

    out_fwd = Vec3{cp * cy, cp * sy, sp};
    out_right = Vec3{sy, -cy, 0.0f};
    out_up = Vec3{
        out_right.y * out_fwd.z - out_right.z * out_fwd.y,
        out_right.z * out_fwd.x - out_right.x * out_fwd.z,
        out_right.x * out_fwd.y - out_right.y * out_fwd.x
    };

    auto dot = [&](const Vec3& a) -> float {
        return a.x * eye.x + a.y * eye.y + a.z * eye.z;
    };

    out_view.m = {
        out_right.x, out_up.x, -out_fwd.x, 0.0f,
        out_right.y, out_up.y, -out_fwd.y, 0.0f,
        out_right.z, out_up.z, -out_fwd.z, 0.0f,
        -dot(out_right), -dot(out_up), dot(out_fwd), 1.0f
    };
}

void render_frame(
    int width, int height,
    const Mat4& proj, const Mat4& view,
    const Vec3& sky_top, const Vec3& sky_horizon,
    const Vec3& ambient, const Vec3& directional, const Vec3& sun_dir,
    float fog_far, float fog_start,
    const std::vector<DrawCmd>& draws
) {
    (void)directional;
    (void)sun_dir;

    glViewport(0, 0, width, height);
    glClearColor(sky_horizon.x, sky_horizon.y, sky_horizon.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glBegin(GL_QUADS);
    glColor3f(sky_horizon.x, sky_horizon.y, sky_horizon.z);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(1.0f, -1.0f);
    glColor3f(sky_top.x, sky_top.y, sky_top.z);
    glVertex2f(1.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();

    glEnable(GL_LIGHTING);
    float a[4] = {ambient.x, ambient.y, ambient.z, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, a);

    float one[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float zero[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, one);
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, zero);
    glColorMaterial(GL_FRONT_AND_BACK, GL_EMISSION);
    glEnable(GL_COLOR_MATERIAL);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);

    glEnable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.4f);

    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, std::clamp(fog_start, 0.0f, fog_far - 1.0f));
    glFogf(GL_FOG_END, fog_far);
    float fog_col[4] = {sky_horizon.x, sky_horizon.y, sky_horizon.z, 1.0f};
    glFogfv(GL_FOG_COLOR, fog_col);

    glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);

    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj.m.data());

    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view.m.data());

    for (const auto& d : draws) {
        if (d.handle == 0) continue;
        glPushMatrix();
        glMultMatrixf(d.mat.m.data());
        glCallList(d.handle);
        glPopMatrix();
    }

    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
}

void render_frame(
    int width, int height,
    const Mat4& proj, const Mat4& view,
    const Vec3& sky_top, const Vec3& sky_horizon,
    float ambient, float fog_far, float fog_start,
    const std::vector<DrawCmd>& draws
) {
    render_frame(
        width, height, proj, view,
        sky_top, sky_horizon,
        Vec3{ambient, ambient, ambient},
        Vec3{0.35f, 0.35f, 0.35f},
        Vec3{0.45f, 0.35f, 0.82f},
        fog_far, fog_start,
        draws
    );
}

}
