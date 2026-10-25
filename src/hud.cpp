#include "sa/hud.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <tuple>

namespace sa {

namespace {

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static void apply_damage(float& health, float& armour, float amount, bool use_armour) {
    if (!std::isfinite(amount) || amount <= 0.0f) return;
    float absorbed = use_armour ? std::min(amount, std::max(0.0f, armour)) : 0.0f;
    armour = std::max(0.0f, armour - absorbed);
    health = std::max(0.0f, health - (amount - absorbed));
}

static void hud_quad(std::array<float, 4> rect, std::array<float, 4> uv, uint32_t tex, std::array<uint8_t, 4> color) {
    if (tex != 0) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex);
    } else {
        glDisable(GL_TEXTURE_2D);
    }
    glColor4ub(color[0], color[1], color[2], color[3]);
    glBegin(GL_QUADS);
    glTexCoord2f(uv[0], uv[1]); glVertex2f(rect[0], rect[1]);
    glTexCoord2f(uv[2], uv[1]); glVertex2f(rect[2], rect[1]);
    glTexCoord2f(uv[2], uv[3]); glVertex2f(rect[2], rect[3]);
    glTexCoord2f(uv[0], uv[3]); glVertex2f(rect[0], rect[3]);
    glEnd();
}

}

Hud::Hud() {
    radar.assign(144, 0);
}

std::optional<Hud> Hud::load(World& world, GlGpu& gpu) {
    Hud hud;
    if (auto font_opt = HudFont::load(world.root)) {
        hud.font = std::move(*font_opt);
        for (size_t i = 0; i < 2; ++i) {
            if (const auto* im = hud.font.font_image(i)) {
                hud.textures[im->name] = gpu.texture(*im);
            }
        }
        for (const auto& im : hud.font.icons) {
            hud.textures[im.name] = gpu.texture(im);
        }
    }

    hud.radar.assign(144, 0);
    for (size_t i = 0; i < 144; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "radar%02zu.txd", i);
        if (auto bytes = world.read_file(name)) {
            if (auto imgs = parse_txd(*bytes)) {
                char tex_name[32];
                std::snprintf(tex_name, sizeof(tex_name), "radar%02zu", i);
                std::string target = to_lower(tex_name);
                for (const auto& im : *imgs) {
                    if (to_lower(im.name) == target) {
                        hud.radar[i] = gpu.texture(im);
                        break;
                    }
                }
            }
        }
    }

    return hud;
}

void Hud::message(std::string_view text) {
    hint = text;
    hint_time = 4.0f;
}

void Hud::damage(float amount, bool use_armour) {
    apply_damage(health, armour, amount, use_armour);
}

void Hud::update(float dt) {
    if (hint_time > 0.0f) {
        hint_time = std::max(0.0f, hint_time - dt);
    }
}

std::optional<std::pair<std::array<float, 4>, std::array<float, 4>>> Hud::tile(
    size_t i,
    Vec2 center,
    float span,
    std::array<float, 4> rect
) {
    if (i >= 144 || !std::isfinite(span) || span <= 0.0f) return std::nullopt;
    float left = -3000.0f + static_cast<float>(i % 12) * 500.0f;
    float top  =  3000.0f - static_cast<float>(i / 12) * 500.0f;

    auto project = [&](float x, float y) -> std::array<float, 2> {
        return {
            rect[0] + ((x - center.x) / span + 0.5f) * (rect[2] - rect[0]),
            rect[1] + ((center.y - y) / span + 0.5f) * (rect[3] - rect[1])
        };
    };

    auto a = project(left, top);
    auto b = project(left + 500.0f, top - 500.0f);
    std::array<float, 4> cut = {
        std::max(a[0], rect[0]),
        std::max(a[1], rect[1]),
        std::min(b[0], rect[2]),
        std::min(b[1], rect[3])
    };
    if (cut[0] >= cut[2] || cut[1] >= cut[3]) return std::nullopt;

    return std::make_pair(
        cut,
        std::array<float, 4>{
            (cut[0] - a[0]) / (b[0] - a[0]),
            (cut[1] - a[1]) / (b[1] - a[1]),
            (cut[2] - a[0]) / (b[0] - a[0]),
            (cut[3] - a[1]) / (b[1] - a[1])
        }
    );
}

void Hud::render(
    int screen_w, int screen_h,
    const Vec3& at, float heading,
    uint32_t hour,
    std::optional<float> speed,
    const std::vector<Car>& cars
) const {
    if (screen_w <= 0 || screen_h <= 0) return;

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    float wf = static_cast<float>(screen_w);
    float hf = static_cast<float>(screen_h);
    glOrtho(0.0, static_cast<double>(wf), static_cast<double>(hf), 0.0, -1.0, 1.0);

    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    float s = std::clamp(hf / 720.0f, 0.55f, 2.0f);

    auto text = [&](size_t font_id, std::string_view val, float x, float y, float size, std::array<uint8_t, 4> color) {
        for (const auto& q : font.layout(font_id, val, x, y, size * s)) {
            auto it = textures.find(q.texture);
            uint32_t t = (it != textures.end()) ? it->second : 0;
            float v = q.v0 * 1.25f;
            std::array<float, 4> uv = {q.u0, v, q.u1, v + 40.0f / 512.0f};
            float bottom = q.y1;
            hud_quad({q.x0 + 2.0f * s, q.y0 + 2.0f * s, q.x1 + 2.0f * s, bottom + 2.0f * s}, uv, t, {0, 0, 0, color[3]});
            hud_quad({q.x0, q.y0, q.x1, bottom}, uv, t, color);
        }
    };

    std::array<uint8_t, 4> white = {255, 255, 255, 255};

    char time_buf[16];
    std::snprintf(time_buf, sizeof(time_buf), "%02u:%02u", hour, std::min(minute, 59u));
    text(1, time_buf, wf - 210.0f * s, 20.0f * s, 0.9f, white);

    char money_buf[16];
    std::snprintf(money_buf, sizeof(money_buf), "$%08u", money);
    text(1, money_buf, wf - 290.0f * s, 104.0f * s, 0.8f, {90, 190, 105, 255});

    uint32_t icon = weapon_icon;
    if (icon == 0) {
        auto it = textures.find("fist");
        if (it != textures.end()) icon = it->second;
    }
    hud_quad({wf - 105.0f * s, 25.0f * s, wf - 25.0f * s, 105.0f * s}, {0.0f, 0.0f, 1.0f, 1.0f}, icon, white);

    if (!ammo.empty()) {
        text(1, ammo, wf - 150.0f * s, 118.0f * s, 0.55f, white);
    }

    glDisable(GL_TEXTURE_2D);
    for (size_t i = 0; i < 6; ++i) {
        float sx = wf - (220.0f - static_cast<float>(i) * 32.0f) * s;
        float sy = 165.0f * s;
        std::array<uint8_t, 4> star_col = (i < stars) ? std::array<uint8_t, 4>{240, 190, 55, 255} : std::array<uint8_t, 4>{45, 45, 45, 180};
        glColor4ub(star_col[0], star_col[1], star_col[2], star_col[3]);
        glBegin(GL_TRIANGLES);
        for (int k = 0; k < 10; ++k) {
            float a1 = static_cast<float>(k) * 3.14159265f / 5.0f - 1.5707963f;
            float a2 = static_cast<float>((k + 1) % 10) * 3.14159265f / 5.0f - 1.5707963f;
            float r1 = (k % 2 == 0) ? 12.0f * s : 5.0f * s;
            float r2 = ((k + 1) % 2 == 0) ? 12.0f * s : 5.0f * s;
            glVertex2f(sx, sy);
            glVertex2f(sx + std::cos(a1) * r1, sy + std::sin(a1) * r1);
            glVertex2f(sx + std::cos(a2) * r2, sy + std::sin(a2) * r2);
        }
        glEnd();
    }

    if (aiming && !paused && !map) {
        const std::array<float, 4> rects[] = {
            {wf * 0.5f - 9.0f * s, hf * 0.5f - 1.0f * s, wf * 0.5f - 3.0f * s, hf * 0.5f + 1.0f * s},
            {wf * 0.5f + 3.0f * s, hf * 0.5f - 1.0f * s, wf * 0.5f + 9.0f * s, hf * 0.5f + 1.0f * s},
            {wf * 0.5f - 1.0f * s, hf * 0.5f - 9.0f * s, wf * 0.5f + 1.0f * s, hf * 0.5f - 3.0f * s},
            {wf * 0.5f - 1.0f * s, hf * 0.5f + 3.0f * s, wf * 0.5f + 1.0f * s, hf * 0.5f + 9.0f * s}
        };
        for (const auto& r : rects) {
            hud_quad(r, {0.0f, 0.0f, 0.0f, 0.0f}, 0, white);
        }
    }

    const std::tuple<float, float, std::array<uint8_t, 4>> bars[] = {
        {65.0f, armour, {235, 235, 235, 255}},
        {87.0f, health, {190, 45, 45, 255}}
    };
    for (const auto& [offset, val, col] : bars) {
        float bx = wf - 280.0f * s;
        float by = offset * s;
        hud_quad({bx - 3.0f * s, by - 3.0f * s, bx + 150.0f * s, by + 15.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {0, 0, 0, 255});
        float fill_w = 147.0f * s * std::clamp(val, 0.0f, 100.0f) / 100.0f;
        hud_quad({bx, by, bx + fill_w, by + 12.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, col);
    }

    if (stamina < 0.99f || swimming) {
        float val = swimming ? breath : stamina;
        const char* lbl = swimming ? "BREATH" : "STAMINA";
        std::array<uint8_t, 4> col = swimming ? std::array<uint8_t, 4>{65, 155, 230, 255} : std::array<uint8_t, 4>{230, 190, 70, 255};
        float bx = wf - 280.0f * s;
        float by = 194.0f * s;
        hud_quad({bx - 3.0f * s, by - 3.0f * s, bx + 150.0f * s, by + 13.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {0, 0, 0, 255});
        hud_quad({bx, by, bx + 147.0f * s * std::clamp(val, 0.0f, 1.0f), by + 10.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, col);
        text(1, lbl, bx, by + 18.0f * s, 0.4f, white);
    }

    auto map_fn = [&](std::array<float, 4> rect, Vec2 center, float span) {
        hud_quad(rect, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {65, 100, 115, 255});
        for (size_t i = 0; i < radar.size(); ++i) {
            if (radar[i] != 0) {
                if (auto t = tile(i, center, span, rect)) {
                    hud_quad(t->first, t->second, radar[i], white);
                }
            }
        }
        auto point = [&](const Vec3& p) -> std::array<float, 2> {
            return {
                rect[0] + ((p.x - center.x) / span + 0.5f) * (rect[2] - rect[0]),
                rect[1] + ((center.y - p.y) / span + 0.5f) * (rect[3] - rect[1])
            };
        };
        for (const auto& c : cars) {
            auto p = point(c.pos);
            if (p[0] > rect[0] + 3.0f && p[0] < rect[2] - 3.0f && p[1] > rect[1] + 3.0f && p[1] < rect[3] - 3.0f) {
                hud_quad({p[0] - 2.0f * s, p[1] - 2.0f * s, p[0] + 2.0f * s, p[1] + 2.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {240, 200, 70, 255});
            }
        }
        for (const auto& b : blips) {
            auto q = point(b.pos);
            if (q[0] < rect[0] + 4.0f || q[0] > rect[2] - 4.0f || q[1] < rect[1] + 4.0f || q[1] > rect[3] - 4.0f) continue;
            if (b.icon != 0) {
                hud_quad({q[0] - 7.0f * s, q[1] - 7.0f * s, q[0] + 7.0f * s, q[1] + 7.0f * s}, {0.0f, 0.0f, 1.0f, 1.0f}, b.icon, white);
            } else {
                hud_quad({q[0] - 3.5f * s, q[1] - 3.5f * s, q[0] + 3.5f * s, q[1] + 3.5f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {0, 0, 0, 255});
                hud_quad({q[0] - 2.5f * s, q[1] - 2.5f * s, q[0] + 2.5f * s, q[1] + 2.5f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, b.color);
            }
        }
        auto p = point(at);
        if (p[0] >= rect[0] && p[0] <= rect[2] && p[1] >= rect[1] && p[1] <= rect[3]) {
            glDisable(GL_TEXTURE_2D);
            glColor4ub(255, 255, 255, 255);
            glBegin(GL_TRIANGLES);
            const std::pair<float, float> pts[3] = {{9.0f, 0.0f}, {-5.0f, 5.0f}, {-5.0f, -5.0f}};
            float cos_h = std::cos(heading);
            float sin_h = std::sin(heading);
            for (const auto& [along, side] : pts) {
                glVertex2f(
                    p[0] + s * (cos_h * along - sin_h * side),
                    p[1] - s * (sin_h * along + cos_h * side)
                );
            }
            glEnd();
        }
    };

    std::array<float, 4> radar_rect = {25.0f * s, hf - 190.0f * s, 190.0f * s, hf - 25.0f * s};
    hud_quad({radar_rect[0] - 4.0f * s, radar_rect[1] - 4.0f * s, radar_rect[2] + 4.0f * s, radar_rect[3] + 4.0f * s}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {0, 0, 0, 255});
    map_fn(radar_rect, {at.x, at.y}, speed.has_value() ? 450.0f : 300.0f);
    text(1, "N", radar_rect[0] + 75.0f * s, radar_rect[1] + 4.0f * s, 0.45f, white);

    if (!fps_text.empty()) {
        text(1, fps_text, 12.0f * s, 10.0f * s, 0.5f, {120, 255, 120, 255});
    }

    if (speed.has_value()) {
        char spd_buf[32];
        std::snprintf(spd_buf, sizeof(spd_buf), "%03u KM/H", static_cast<uint32_t>(std::abs(*speed) * 3.6f));
        text(1, spd_buf, 25.0f * s, hf - 225.0f * s, 0.65f, white);
    }

    if (hint_time > 0.0f) {
        text(1, hint, 220.0f * s, hf - 60.0f * s, 0.5f, white);
    }

    if (map) {
        hud_quad({0.0f, 0.0f, wf, hf}, {0.0f, 0.0f, 0.0f, 0.0f}, 0, {7, 12, 20, 150});
        float size = std::min(hf - 110.0f * s, wf - 60.0f * s);
        map_fn({(wf - size) * 0.5f, 40.0f * s, (wf + size) * 0.5f, 40.0f * s + size}, {0.0f, 0.0f}, 6000.0f);
        text(1, "SAN ANDREAS   M / ESC TO RETURN", 30.0f * s, hf - 45.0f * s, 0.65f, white);
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
}

}
