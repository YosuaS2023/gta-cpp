#include "sa/world.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace sa {

namespace fs = std::filesystem;

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool quat_raw() {
    return std::getenv("SA_QUAT_RAW") != nullptr;
}

std::optional<World> World::load(const fs::path& root_path) {
    auto read_text = [&](std::string_view rel) -> std::optional<std::string> {
        auto resolved = resolve_path(root_path, rel);
        if (!resolved) return std::nullopt;
        std::ifstream f(*resolved, std::ios::binary);
        if (!f.is_open()) return std::nullopt;
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };

    auto gta_text = read_text("data/gta.dat");
    if (!gta_text) return std::nullopt;

    GtaDat gta = parse_gta_dat(*gta_text);

    World world;
    world.root = root_path;

    std::vector<std::string> img_paths = {"models/gta3.img", "models/gta_int.img"};
    img_paths.insert(img_paths.end(), gta.img.begin(), gta.img.end());

    for (const auto& rel : img_paths) {
        auto resolved = resolve_path(root_path, rel);
        if (resolved) {
            if (auto archive = ImgArchive::open(*resolved)) {
                world.imgs.push_back(std::move(*archive));
            } else {
                world.warnings.push_back("failed to open " + rel);
            }
        } else {
            world.warnings.push_back("missing " + rel);
        }
    }

    if (world.imgs.empty()) return std::nullopt;

    std::unordered_map<int32_t, size_t> by_id;
    std::vector<std::string> ide_files = {"data/default.ide"};
    ide_files.insert(ide_files.end(), gta.ide.begin(), gta.ide.end());

    for (const auto& rel : ide_files) {
        auto text = read_text(rel);
        if (!text) {
            world.warnings.push_back("missing " + rel);
            continue;
        }
        Ide ide = parse_ide(*text);
        for (auto& o : ide.objs) {
            by_id[o.id] = world.defs.size();
            world.defs.push_back(std::move(o));
        }
        for (const auto& p : ide.txdp) {
            world.txd_parent[p.first] = p.second;
        }
    }

    bool raw_quat = quat_raw();
    std::vector<std::pair<size_t, size_t>> lod_links;

    for (const auto& rel : gta.ipl) {
        auto text = read_text(rel);
        if (!text) {
            world.warnings.push_back("missing " + rel);
            continue;
        }

        size_t base = world.insts.size();
        std::vector<Inst> group = parse_ipl_text(*text);
        size_t text_count = group.size();

        fs::path p(rel);
        std::string stem = to_lower(p.stem().string());

        for (int n = 0;; ++n) {
            std::string stream_name = stem + "_stream" + std::to_string(n) + ".ipl";
            bool found_archive = false;
            for (auto& img : world.imgs) {
                if (img.has(stream_name)) {
                    found_archive = true;
                    if (auto data = img.read(stream_name)) {
                        if (auto bin_insts = parse_ipl_binary(*data)) {
                            group.insert(group.end(), bin_insts->begin(), bin_insts->end());
                        } else {
                            world.warnings.push_back("unreadable binary IPL " + stream_name);
                        }
                    }
                    break;
                }
            }
            if (!found_archive) break;
        }

        for (size_t k = 0; k < group.size(); ++k) {
            const auto& i = group[k];
            auto it = by_id.find(i.id);
            bool def_found = (it != by_id.end());
            size_t def_idx = def_found ? it->second : 0;

            std::optional<size_t> lod;
            if (i.lod >= 0 && static_cast<size_t>(i.lod) < text_count) {
                lod = base + static_cast<size_t>(i.lod);
                lod_links.push_back({base + k, *lod});
            }

            int32_t area = i.interior & 0xFF;
            if (area == 13) area = -1;

            world.insts.push_back(WorldInstance{
                def_idx,
                i.pos,
                model_matrix(i.pos, i.rot, raw_quat),
                lod,
                false,
                !def_found,
                area
            });
        }
    }

    for (const auto& [child_idx, lod_idx] : lod_links) {
        if (lod_idx < world.insts.size()) {
            world.insts[lod_idx].is_lod = true;
            world.children[lod_idx].push_back(child_idx);
        }
    }

    return world;
}

std::optional<std::vector<uint8_t>> World::read_file(std::string_view name) {
    std::string lower_name = to_lower(name);
    for (auto& img : imgs) {
        if (img.has(lower_name)) {
            return img.read(lower_name);
        }
    }
    return std::nullopt;
}

}
