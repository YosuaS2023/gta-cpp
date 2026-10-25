#pragma once
#include "math.hpp"
#include "gl.hpp"
#include "world.hpp"
#include <string>
#include <vector>
#include <cstdint>

namespace sa {

struct Color4f {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct HudBlip {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    Color4f color{1.0f, 0.9f, 0.2f, 1.0f};
    float size = 5.0f;
    int shape = 0;
};

struct HudState {
    Vec3 player_pos{0.0f, 0.0f, 0.0f};
    float player_yaw = 0.0f;
    float cam_yaw = 0.0f;

    bool in_vehicle = false;
    float vehicle_speed = 0.0f;
    uint32_t vehicle_gear = 1;
    float vehicle_health = 1000.0f;
    float vehicle_max_health = 1000.0f;
    bool handbrake = false;
    bool headlights = false;

    float player_health = 100.0f;
    float player_armor = 100.0f;

    float time_hours = 12.0f;
    float fps = 60.0f;

    std::vector<HudBlip> blips;
};

class Hud {
public:
    bool visible = true;
    bool show_radar = true;
    bool show_speedo = true;
    bool show_status = true;
    bool show_clock = true;
    bool show_coords = true;

    Hud();

    void init(World& world, GlGpu& gpu);
    void render(int screen_w, int screen_h, const HudState& state) const;

    static void draw_rect(float x, float y, float w, float h, const Color4f& col);
    static void draw_rect_outline(float x, float y, float w, float h, float thickness, const Color4f& col);
    static void draw_circle(float cx, float cy, float r, int segments, const Color4f& col);
    static void draw_circle_outline(float cx, float cy, float r, float thickness, int segments, const Color4f& col);
    static void draw_arc(float cx, float cy, float r_in, float r_out, float start_deg, float end_deg, int segments, const Color4f& col);
    static void draw_triangle(float x1, float y1, float x2, float y2, float x3, float y3, const Color4f& col);
    static void draw_text(float x, float y, const std::string& text, float scale, const Color4f& col);
    static float text_width(const std::string& text, float scale);

private:
    uint32_t m_radar_disc_tex = 0;

    void render_radar(int screen_w, int screen_h, const HudState& state) const;
    void render_speedometer(int screen_w, int screen_h, const HudState& state) const;
    void render_status_bars(int screen_w, int screen_h, const HudState& state) const;
    void render_clock_and_stats(int screen_w, int screen_h, const HudState& state) const;
};

}
