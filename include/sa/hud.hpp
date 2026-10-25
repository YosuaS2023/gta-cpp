#pragma once
#include "math.hpp"
#include "gl.hpp"
#include "world.hpp"
#include "car.hpp"
#include "hudfont.hpp"
#include <string>
#include <vector>
#include <array>
#include <unordered_map>
#include <optional>

namespace sa {

struct HudBlip {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    std::array<uint8_t, 4> color{240, 200, 70, 255};
    uint32_t icon = 0;
};

class Hud {
public:
    HudFont font;
    std::unordered_map<std::string, uint32_t> textures;
    std::vector<uint32_t> radar;
    float health = 100.0f;
    float armour = 0.0f;
    uint32_t money = 350;
    bool paused = false;
    bool map = false;
    uint32_t stars = 0;
    uint32_t minute = 0;
    uint32_t weapon_icon = 0;
    std::string ammo;
    bool aiming = false;
    std::string hint = "WASD move   SHIFT sprint   SPACE jump   C crouch   F vehicle   M map";
    float hint_time = 12.0f;
    std::string fps_text;
    float stamina = 1.0f;
    float breath = 1.0f;
    bool swimming = false;
    std::vector<HudBlip> blips;

    Hud();

    static std::optional<Hud> load(World& world, GlGpu& gpu);

    void message(std::string_view text);
    void damage(float amount, bool use_armour);
    void update(float dt);

    void render(
        int screen_w, int screen_h,
        const Vec3& at, float heading,
        uint32_t hour,
        std::optional<float> speed,
        const std::vector<Car>& cars
    ) const;

    static std::optional<std::pair<std::array<float, 4>, std::array<float, 4>>> tile(
        size_t i,
        Vec2 center,
        float span,
        std::array<float, 4> rect
    );
};

}
