#include "sa/hud.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cmath>
#include <algorithm>
#include <cstdio>

namespace sa {

namespace {

constexpr float PI = 3.1415926535f;
constexpr float DEG_TO_RAD = PI / 180.0f;

const uint8_t FONT_5X7[128][7] = {
    {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
    {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' '
    {0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x04}, // '!'
    {0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00}, // '"'
    {0x0A, 0x1F, 0x0A, 0x0A, 0x1F, 0x0A, 0x00}, // '#'
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // '$'
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // '%'
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, // '&'
    {0x0C, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, // '\''
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // '('
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // ')'
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, // '*'
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // '+'
    {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}, // ','
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, // '.'
    {0x01, 0x02, 0x04, 0x08, 0x10, 0x00, 0x00}, // '/'
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // '0'
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // '1'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, // '2'
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, // '3'
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // '4'
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // '5'
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // '6'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // '7'
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // '8'
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // '9'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, // ':'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08}, // ';'
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // '<'
    {0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00}, // '='
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // '>'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, // '?'
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0F}, // '@'
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'A'
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // 'B'
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // 'C'
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // 'D'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // 'E'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // 'F'
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // 'G'
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'H'
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'I'
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, // 'J'
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // 'K'
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // 'L'
    {0x11, 0x1B, 0x15, 0x11, 0x11, 0x11, 0x11}, // 'M'
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, // 'N'
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'O'
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // 'P'
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // 'Q'
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // 'R'
    {0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E}, // 'S'
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 'T'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'U'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'V'
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, // 'W'
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // 'X'
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // 'Y'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // 'Z'
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // '['
    {0x10, 0x08, 0x04, 0x02, 0x01, 0x00, 0x00}, // '\'
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // ']'
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // '_'
    {0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, // '`'
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // 'a'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E}, // 'b'
    {0x00, 0x00, 0x0E, 0x11, 0x10, 0x11, 0x0E}, // 'c'
    {0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F}, // 'd'
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // 'e'
    {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}, // 'f'
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'g'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'h'
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // 'i'
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // 'j'
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // 'k'
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'l'
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11}, // 'm'
    {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'n'
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 'o'
    {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10}, // 'p'
    {0x00, 0x00, 0x0D, 0x13, 0x0F, 0x01, 0x01}, // 'q'
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // 'r'
    {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, // 's'
    {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}, // 't'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // 'u'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'v'
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // 'w'
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // 'x'
    {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'y'
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // 'z'
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // '{'
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // '|'
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // '}'
    {0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00}, // '~'
    {}
};

}

Hud::Hud() = default;

void Hud::init(World& world, GlGpu& gpu) {
    (void)world;
    (void)gpu;
}

void Hud::draw_rect(float x, float y, float w, float h, const Color4f& col) {
    glColor4f(col.r, col.g, col.b, col.a);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

void Hud::draw_rect_outline(float x, float y, float w, float h, float thickness, const Color4f& col) {
    draw_rect(x, y, w, thickness, col);
    draw_rect(x, y + h - thickness, w, thickness, col);
    draw_rect(x, y + thickness, thickness, h - 2.0f * thickness, col);
    draw_rect(x + w - thickness, y + thickness, thickness, h - 2.0f * thickness, col);
}

void Hud::draw_circle(float cx, float cy, float r, int segments, const Color4f& col) {
    glColor4f(col.r, col.g, col.b, col.a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    float step = 2.0f * PI / static_cast<float>(segments);
    for (int i = 0; i <= segments; ++i) {
        float a = static_cast<float>(i) * step;
        glVertex2f(cx + std::cos(a) * r, cy + std::sin(a) * r);
    }
    glEnd();
}

void Hud::draw_circle_outline(float cx, float cy, float r, float thickness, int segments, const Color4f& col) {
    float r_in = std::max(0.0f, r - thickness * 0.5f);
    float r_out = r + thickness * 0.5f;
    glColor4f(col.r, col.g, col.b, col.a);
    glBegin(GL_TRIANGLE_STRIP);
    float step = 2.0f * PI / static_cast<float>(segments);
    for (int i = 0; i <= segments; ++i) {
        float a = static_cast<float>(i) * step;
        float ca = std::cos(a);
        float sa = std::sin(a);
        glVertex2f(cx + ca * r_out, cy + sa * r_out);
        glVertex2f(cx + ca * r_in, cy + sa * r_in);
    }
    glEnd();
}

void Hud::draw_arc(float cx, float cy, float r_in, float r_out, float start_deg, float end_deg, int segments, const Color4f& col) {
    if (segments < 2 || end_deg <= start_deg) return;
    glColor4f(col.r, col.g, col.b, col.a);
    glBegin(GL_TRIANGLE_STRIP);
    float step = (end_deg - start_deg) * DEG_TO_RAD / static_cast<float>(segments);
    float base = start_deg * DEG_TO_RAD;
    for (int i = 0; i <= segments; ++i) {
        float a = base + static_cast<float>(i) * step;
        float ca = std::cos(a);
        float sa = std::sin(a);
        glVertex2f(cx + ca * r_out, cy + sa * r_out);
        glVertex2f(cx + ca * r_in, cy + sa * r_in);
    }
    glEnd();
}

void Hud::draw_triangle(float x1, float y1, float x2, float y2, float x3, float y3, const Color4f& col) {
    glColor4f(col.r, col.g, col.b, col.a);
    glBegin(GL_TRIANGLES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glVertex2f(x3, y3);
    glEnd();
}

void Hud::draw_text(float x, float y, const std::string& text, float scale, const Color4f& col) {
    glColor4f(col.r, col.g, col.b, col.a);
    float cur_x = x;
    glBegin(GL_QUADS);
    for (char ch : text) {
        uint8_t u = static_cast<uint8_t>(ch);
        if (u < 128) {
            const auto& rows = FONT_5X7[u];
            for (int r = 0; r < 7; ++r) {
                uint8_t row_bits = rows[r];
                for (int c = 0; c < 5; ++c) {
                    if ((row_bits & (0x10 >> c)) != 0) {
                        float px = cur_x + static_cast<float>(c) * scale;
                        float py = y + static_cast<float>(r) * scale;
                        glVertex2f(px, py);
                        glVertex2f(px + scale, py);
                        glVertex2f(px + scale, py + scale);
                        glVertex2f(px, py + scale);
                    }
                }
            }
        }
        cur_x += 6.0f * scale;
    }
    glEnd();
}

float Hud::text_width(const std::string& text, float scale) {
    return static_cast<float>(text.size()) * (6.0f * scale);
}

void Hud::render_radar(int screen_w, int screen_h, const HudState& state) const {
    (void)screen_w;
    float cx = 120.0f;
    float cy = static_cast<float>(screen_h) - 115.0f;
    float R = 75.0f;

    draw_circle(cx, cy, R + 7.0f, 48, {0.04f, 0.05f, 0.07f, 0.95f});
    draw_circle_outline(cx, cy, R + 0.5f, 2.5f, 48, {0.26f, 0.30f, 0.38f, 0.90f});
    draw_circle(cx, cy, R, 48, {0.07f, 0.09f, 0.13f, 0.88f});

    draw_circle_outline(cx, cy, R * 0.35f, 1.0f, 32, {0.20f, 0.25f, 0.35f, 0.35f});
    draw_circle_outline(cx, cy, R * 0.70f, 1.0f, 36, {0.20f, 0.25f, 0.35f, 0.35f});

    float rot = -state.cam_yaw;
    float cos_r = std::cos(rot);
    float sin_r = std::sin(rot);

    glColor4f(0.18f, 0.24f, 0.32f, 0.40f);
    glBegin(GL_LINES);
    constexpr float GRID_SPACING = 30.0f;
    for (int g = -2; g <= 2; ++g) {
        float offset = static_cast<float>(g) * GRID_SPACING;
        float x1 = -R * 0.9f;
        float x2 = R * 0.9f;
        float rx1 = x1 * cos_r - offset * sin_r;
        float ry1 = x1 * sin_r + offset * cos_r;
        float rx2 = x2 * cos_r - offset * sin_r;
        float ry2 = x2 * sin_r + offset * cos_r;
        glVertex2f(cx + rx1, cy + ry1);
        glVertex2f(cx + rx2, cy + ry2);

        float gx1 = offset * cos_r - x1 * sin_r;
        float gy1 = offset * sin_r + x1 * cos_r;
        float gx2 = offset * cos_r - x2 * sin_r;
        float gy2 = offset * sin_r + x2 * cos_r;
        glVertex2f(cx + gx1, cy + gy1);
        glVertex2f(cx + gx2, cy + gy2);
    }
    glEnd();

    float north_ang = rot - (PI * 0.5f);
    float nx = cx + std::cos(north_ang) * (R - 5.0f);
    float ny = cy + std::sin(north_ang) * (R - 5.0f);
    draw_triangle(
        nx, ny,
        nx - std::sin(north_ang) * 4.0f - std::cos(north_ang) * 6.0f,
        ny + std::cos(north_ang) * 4.0f - std::sin(north_ang) * 6.0f,
        nx + std::sin(north_ang) * 4.0f - std::cos(north_ang) * 6.0f,
        ny - std::cos(north_ang) * 4.0f - std::sin(north_ang) * 6.0f,
        {0.95f, 0.20f, 0.20f, 0.95f}
    );
    draw_text(nx - 3.0f, ny - 15.0f, "N", 1.2f, {0.95f, 0.25f, 0.25f, 0.95f});

    constexpr float WORLD_TO_RADAR = 0.28f;
    for (const auto& blip : state.blips) {
        float dx = blip.pos.x - state.player_pos.x;
        float dy = blip.pos.y - state.player_pos.y;
        float rx = (dx * cos_r - dy * sin_r) * WORLD_TO_RADAR;
        float ry = -(dx * sin_r + dy * cos_r) * WORLD_TO_RADAR;
        float dist = std::sqrt(rx * rx + ry * ry);
        if (dist > R - 6.0f) {
            rx = (rx / dist) * (R - 6.0f);
            ry = (ry / dist) * (R - 6.0f);
        }
        draw_rect(cx + rx - 2.5f, cy + ry - 2.5f, 5.0f, 5.0f, blip.color);
    }

    float head_ang = -(state.player_yaw - state.cam_yaw) - (PI * 0.5f);
    float h_cos = std::cos(head_ang);
    float h_sin = std::sin(head_ang);

    auto xform = [&](float px, float py) -> std::pair<float, float> {
        return {cx + px * h_cos - py * h_sin, cy + px * h_sin + py * h_cos};
    };

    auto tip = xform(9.0f, 0.0f);
    auto left_p = xform(-7.0f, -6.0f);
    auto right_p = xform(-7.0f, 6.0f);
    auto notch = xform(-3.0f, 0.0f);

    draw_triangle(tip.first, tip.second, left_p.first, left_p.second, notch.first, notch.second, {0.98f, 0.98f, 0.98f, 1.0f});
    draw_triangle(tip.first, tip.second, notch.first, notch.second, right_p.first, right_p.second, {0.98f, 0.98f, 0.98f, 1.0f});

    if (show_coords) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "X:%.1f Y:%.1f Z:%.1f", state.player_pos.x, state.player_pos.y, state.player_pos.z);
        draw_text(cx - 70.0f, cy + R + 12.0f, buf, 1.1f, {0.85f, 0.88f, 0.92f, 0.90f});
    }
}

void Hud::render_speedometer(int screen_w, int screen_h, const HudState& state) const {
    if (!state.in_vehicle) return;

    float cx = static_cast<float>(screen_w) - 120.0f;
    float cy = static_cast<float>(screen_h) - 105.0f;
    float R = 68.0f;

    draw_circle(cx, cy, R + 6.0f, 40, {0.05f, 0.06f, 0.08f, 0.92f});
    draw_circle_outline(cx, cy, R + 0.5f, 2.0f, 40, {0.24f, 0.28f, 0.35f, 0.85f});

    draw_arc(cx, cy, R - 13.0f, R - 3.0f, 135.0f, 405.0f, 36, {0.12f, 0.14f, 0.18f, 0.75f});

    float speed_kmh = std::abs(state.vehicle_speed) * 3.6f;
    float speed_norm = std::clamp(speed_kmh / 220.0f, 0.0f, 1.0f);

    Color4f arc_col;
    if (speed_norm < 0.45f) {
        float t = speed_norm / 0.45f;
        arc_col = {0.20f + 0.50f * t, 0.85f + 0.10f * t, 0.35f - 0.25f * t, 0.95f};
    } else if (speed_norm < 0.80f) {
        float t = (speed_norm - 0.45f) / 0.35f;
        arc_col = {0.70f + 0.30f * t, 0.95f - 0.35f * t, 0.10f, 0.95f};
    } else {
        arc_col = {1.0f, 0.22f, 0.15f, 0.98f};
    }

    if (speed_norm > 0.005f) {
        draw_arc(cx, cy, R - 13.0f, R - 3.0f, 135.0f, 135.0f + 270.0f * speed_norm, 36, arc_col);
    }

    char spd_str[16];
    std::snprintf(spd_str, sizeof(spd_str), "%d", static_cast<int>(std::round(speed_kmh)));
    float sw = text_width(spd_str, 2.2f);
    draw_text(cx - sw * 0.5f, cy - 14.0f, spd_str, 2.2f, {0.98f, 0.98f, 1.0f, 1.0f});
    draw_text(cx - 15.0f, cy + 6.0f, "KM/H", 1.0f, {0.65f, 0.70f, 0.78f, 0.85f});

    char gear_str[16];
    if (state.vehicle_gear == 0) {
        std::snprintf(gear_str, sizeof(gear_str), "GEAR: R");
    } else {
        std::snprintf(gear_str, sizeof(gear_str), "GEAR: %u", state.vehicle_gear);
    }
    float gw = text_width(gear_str, 1.1f);
    draw_text(cx - gw * 0.5f, cy + 20.0f, gear_str, 1.1f, {0.92f, 0.90f, 0.40f, 0.95f});

    if (state.handbrake) {
        draw_rect(cx - 36.0f, cy + 34.0f, 72.0f, 13.0f, {0.85f, 0.15f, 0.12f, 0.88f});
        draw_text(cx - 30.0f, cy + 36.0f, "BRAKE", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    } else if (state.headlights) {
        draw_rect(cx - 36.0f, cy + 34.0f, 72.0f, 13.0f, {0.18f, 0.55f, 0.85f, 0.88f});
        draw_text(cx - 32.0f, cy + 36.0f, "LIGHTS", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    }
}

void Hud::render_status_bars(int screen_w, int screen_h, const HudState& state) const {
    (void)screen_h;
    float rx = static_cast<float>(screen_w) - 150.0f;
    float ry = 42.0f;
    float bar_w = 120.0f;
    float bar_h = 10.0f;

    draw_rect(rx - 2.0f, ry - 2.0f, bar_w + 4.0f, bar_h + 4.0f, {0.05f, 0.05f, 0.06f, 0.85f});
    draw_rect(rx, ry, bar_w, bar_h, {0.35f, 0.08f, 0.08f, 0.80f});
    float hp_ratio = std::clamp(state.player_health / 100.0f, 0.0f, 1.0f);
    if (hp_ratio > 0.0f) {
        draw_rect(rx, ry, bar_w * hp_ratio, bar_h, {0.88f, 0.15f, 0.12f, 0.95f});
    }
    draw_rect_outline(rx - 1.0f, ry - 1.0f, bar_w + 2.0f, bar_h + 2.0f, 1.0f, {0.85f, 0.88f, 0.92f, 0.90f});

    if (state.player_armor > 0.0f) {
        ry += 14.0f;
        draw_rect(rx - 2.0f, ry - 2.0f, bar_w + 4.0f, bar_h + 4.0f, {0.05f, 0.05f, 0.06f, 0.85f});
        draw_rect(rx, ry, bar_w, bar_h, {0.20f, 0.22f, 0.25f, 0.80f});
        float arm_ratio = std::clamp(state.player_armor / 100.0f, 0.0f, 1.0f);
        draw_rect(rx, ry, bar_w * arm_ratio, bar_h, {0.90f, 0.92f, 0.96f, 0.95f});
        draw_rect_outline(rx - 1.0f, ry - 1.0f, bar_w + 2.0f, bar_h + 2.0f, 1.0f, {0.85f, 0.88f, 0.92f, 0.90f});
    }

    if (state.in_vehicle) {
        ry += 14.0f;
        draw_rect(rx - 2.0f, ry - 2.0f, bar_w + 4.0f, bar_h + 4.0f, {0.05f, 0.05f, 0.06f, 0.85f});
        draw_rect(rx, ry, bar_w, bar_h, {0.08f, 0.25f, 0.12f, 0.80f});
        float veh_ratio = std::clamp(state.vehicle_health / std::max(1.0f, state.vehicle_max_health), 0.0f, 1.0f);
        draw_rect(rx, ry, bar_w * veh_ratio, bar_h, {0.20f, 0.85f, 0.35f, 0.95f});
        draw_rect_outline(rx - 1.0f, ry - 1.0f, bar_w + 2.0f, bar_h + 2.0f, 1.0f, {0.85f, 0.88f, 0.92f, 0.90f});
    }
}

void Hud::render_clock_and_stats(int screen_w, int screen_h, const HudState& state) const {
    (void)screen_h;
    if (show_clock) {
        int h = static_cast<int>(state.time_hours) % 24;
        if (h < 0) h += 24;
        int m = static_cast<int>((state.time_hours - std::floor(state.time_hours)) * 60.0f);
        m = std::clamp(m, 0, 59);

        char clk[16];
        std::snprintf(clk, sizeof(clk), "%02d:%02d", h, m);
        float cw = text_width(clk, 2.2f);
        draw_text(static_cast<float>(screen_w) - 150.0f + (120.0f - cw) * 0.5f, 16.0f, clk, 2.2f, {0.95f, 0.95f, 0.98f, 0.98f});
    }

    char fps_str[24];
    std::snprintf(fps_str, sizeof(fps_str), "FPS: %d", static_cast<int>(std::round(state.fps)));
    draw_text(16.0f, 16.0f, fps_str, 1.2f, {0.85f, 0.90f, 0.95f, 0.85f});
}

void Hud::render(int screen_w, int screen_h, const HudState& state) const {
    if (!visible || screen_w <= 0 || screen_h <= 0) return;

    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, static_cast<double>(screen_w), static_cast<double>(screen_h), 0.0, -1.0, 1.0);

    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (show_radar) {
        render_radar(screen_w, screen_h, state);
    }
    if (show_speedo) {
        render_speedometer(screen_w, screen_h, state);
    }
    if (show_status) {
        render_status_bars(screen_w, screen_h, state);
    }
    render_clock_and_stats(screen_w, screen_h, state);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glShadeModel(GL_FLAT);

    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();

    glMatrixMode(GL_PROJECTION);
    glPopMatrix();

    glMatrixMode(GL_MODELVIEW);
}

}
