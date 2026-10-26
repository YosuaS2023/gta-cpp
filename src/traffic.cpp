#include "sa/traffic.hpp"
#include "sa/stream.hpp"
#include <cctype>
#include <algorithm>

namespace sa::traffic {

bool is_traffic_light(std::string_view model) {
    auto starts_with_ci = [](std::string_view str, std::string_view prefix) {
        if (str.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(str[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) return false;
        }
        return true;
    };
    auto eq_ci = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
        }
        return true;
    };
    return starts_with_ci(model, "trafficlight") ||
           starts_with_ci(model, "mtraffic") ||
           eq_ci(model, "vgsstriptlights1");
}

std::vector<Light> lamps(
    const Streamer& s,
    const std::vector<bool>& is_light,
    std::span<const DrawCmd> draws,
    const Vec3& eye,
    const Vec3& cam_fwd,
    uint64_t ms
) {
    std::vector<Light> out;
    for (const auto& d : draws) {
        if (d.def >= is_light.size() || !is_light[d.def]) continue;
        const auto& m = d.mat;
        if (m.m[10] < 0.96f) continue; // knocked over
        float fx = m.m[4], fy = m.m[5];
        uint8_t state = for_group(group_from_forward(fx, fy), ms);
        bool same_dir = (cam_fwd.x * fx + cam_fwd.y * fy + cam_fwd.z * m.m[6]) > 0.0f;
        if (d.def >= s.lights.size()) continue;
        for (const auto& lfx : s.lights[d.def]) {
            if (same_dir == (lfx.pos.y > 0.0f) || lamp_state(lfx.color.data()) != state) continue;
            Vec3 w{
                m.m[0] * lfx.pos.x + m.m[4] * lfx.pos.y + m.m[8] * lfx.pos.z + m.m[12],
                m.m[1] * lfx.pos.x + m.m[5] * lfx.pos.y + m.m[9] * lfx.pos.z + m.m[13],
                m.m[2] * lfx.pos.x + m.m[6] * lfx.pos.y + m.m[10] * lfx.pos.z + m.m[14]
            };
            float dx = w.x - eye.x;
            float dy = w.y - eye.y;
            if (dx * dx + dy * dy > 400.0f * 400.0f) continue;
            Light l;
            l.pos = w;
            l.size = 0.45f;
            if (state == GREEN) {
                l.color = {0, 255, 128, 255};
            } else if (state == AMBER) {
                l.color = {255, 128, 0, 255};
            } else {
                l.color = {255, 0, 0, 255};
            }
            out.push_back(l);
        }
    }
    return out;
}

}
