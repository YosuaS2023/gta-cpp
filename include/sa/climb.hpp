#pragma once
#include "math.hpp"
#include "world.hpp"
#include "phys.hpp"
#include "cj.hpp"
#include <vector>
#include <string>
#include <optional>
#include <utility>
#include <string_view>

namespace sa {

struct NativeStand {
    Vec3 anchor;
    Vec3 last;
    float lift = 0.0f;
    float time = 0.0f;
    float duration = 0.0f;
    bool aligned = false;
    float align_time = 0.0f;
    std::string key = "ledge_stand";
    bool done = false;
    std::vector<std::pair<float, std::array<Vec3, 2>>> body;

    Vec3 finish(float heading) const;
    bool step(const Phys& phys, const World& world, Walker& w, float dt, float heading);
};

class Climb {
public:
    Vec3 start;
    Vec3 raised;
    Vec3 end;
    float heading = 0.0f;
    float time = 0.0f;
    float rise = 0.0f;
    float over = 0.0f;
    std::optional<NativeStand> native;

    static std::optional<Climb> detect(const Phys& phys, const World& world, Vec3 start, float heading, float rise, float over);
    static std::optional<Climb> detect_native(const Phys& phys, const World& world, Vec3 start, float heading, const Cj& cj);

    Vec3 position() const;
    std::pair<std::string_view, float> pose() const;
    bool step(const Phys& phys, const World& world, Walker& w, float dt);
};

}
