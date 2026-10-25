#include "sa/game_paths.hpp"
#include "sa/dat.hpp"
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#endif

namespace sa {

namespace fs = std::filesystem;

static bool is_valid_sa_root(const fs::path& p) {
    auto img = resolve_path(p, "models/gta3.img");
    return img.has_value() && fs::is_regular_file(*img);
}

std::optional<fs::path> find_game_root(std::optional<std::string_view> hint) {
    if (hint.has_value() && !hint->empty()) {
        fs::path p(*hint);
        if (is_valid_sa_root(p)) return p;
    }

    const char* env_root = std::getenv("SA_ROOT");
    if (env_root && *env_root) {
        fs::path p(env_root);
        if (is_valid_sa_root(p)) return p;
    }

    std::vector<fs::path> search_starts;
    std::error_code ec;
    search_starts.push_back(fs::current_path(ec));

#ifdef _WIN32
    wchar_t exe_buf[MAX_PATH];
    if (GetModuleFileNameW(nullptr, exe_buf, MAX_PATH) > 0) {
        search_starts.push_back(fs::path(exe_buf).parent_path());
    }
#endif

    for (const auto& start : search_starts) {
        fs::path cur = start;
        while (!cur.empty()) {
            if (is_valid_sa_root(cur)) return cur;
            auto parent = cur.parent_path();
            if (parent == cur) break;
            cur = parent;
        }
    }

    const fs::path candidates[] = {
        "C:\\GTA SA\\Polos - Copy",
        "C:\\Program Files (x86)\\Rockstar Games\\GTA San Andreas",
        "C:\\Program Files\\Rockstar Games\\GTA San Andreas",
        "D:\\GTA San Andreas"
    };
    for (const auto& candidate : candidates) {
        if (is_valid_sa_root(candidate)) return candidate;
    }

    return std::nullopt;
}

}
