#pragma once
#include "math.hpp"
#include "dat.hpp"
#include "img.hpp"
#include <vector>
#include <string>
#include <unordered_map>
#include <optional>
#include <filesystem>

namespace sa {

struct WorldInstance {
    size_t def = 0;
    Vec3 pos;
    Mat4 mat;
    std::optional<size_t> lod;
    bool is_lod = false;
    bool skip = false;
    int32_t area = 0;
};

class World {
public:
    World() = default;
    World(World&&) noexcept = default;
    World& operator=(World&&) noexcept = default;
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    std::filesystem::path root;
    std::vector<ImgArchive> imgs;
    std::vector<ObjDef> defs;
    std::unordered_map<std::string, std::string> txd_parent;
    std::vector<WorldInstance> insts;
    std::unordered_map<size_t, std::vector<size_t>> children;
    std::vector<std::string> warnings;

    static std::optional<World> load(const std::filesystem::path& root_path);
    std::optional<std::vector<uint8_t>> read_file(std::string_view name);
};

}
