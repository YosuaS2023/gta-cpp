#pragma once
#include "math.hpp"
#include <string>
#include <vector>
#include <optional>
#include <filesystem>
#include <span>

namespace sa {

std::optional<std::filesystem::path> resolve_path(const std::filesystem::path& root, std::string_view rel);

struct GtaDat {
    std::vector<std::string> ide;
    std::vector<std::string> ipl;
    std::vector<std::string> img;
    std::vector<std::string> col;
};

GtaDat parse_gta_dat(std::string_view text);

struct ObjDef {
    int32_t id = 0;
    std::string model;
    std::string txd;
    float draw_dist = 100.0f;
    uint32_t flags = 0;
    std::optional<std::pair<uint8_t, uint8_t>> time;

    bool visible_at(uint32_t hour) const {
        if (!time.has_value()) return true;
        uint32_t on = time->first, off = time->second;
        if (on == off) return true;
        if (on < off) return hour >= on && hour < off;
        return hour >= on || hour < off;
    }

    bool is_lod() const {
        return model.rfind("lod", 0) == 0;
    }
};

struct Ide {
    std::vector<ObjDef> objs;
    std::vector<std::pair<std::string, std::string>> txdp;
};

Ide parse_ide(std::string_view text);

struct Inst {
    int32_t id = 0;
    int32_t interior = 0;
    Vec3 pos;
    Vec4 rot;
    int32_t lod = -1;
};

std::vector<Inst> parse_ipl_text(std::string_view text);
std::optional<std::vector<Inst>> parse_ipl_binary(std::span<const uint8_t> d);

}
