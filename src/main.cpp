#include "sa/math.hpp"
#include "sa/rw.hpp"
#include "sa/txd.hpp"
#include "sa/img.hpp"
#include "sa/dat.hpp"
#include "sa/world.hpp"
#include "sa/viewer.hpp"
#include "sa/game_paths.hpp"
#include <iostream>
#include <fstream>
#include <chrono>

int main(int argc, char* argv[]) {
    std::cout << "===========================================\n";
    std::cout << "   sa-cpp: GTA San Andreas C++ Engine Core \n";
    std::cout << "===========================================\n\n";

    std::optional<std::string_view> hint_path;
    bool headless_check = false;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: sa-cpp [options] [path_to_gta_sa]\n";
            std::cout << "Options:\n";
            std::cout << "  --check       Run asset smoke check in headless console mode\n";
            std::cout << "  --help, -h    Show this help message\n\n";
            std::cout << "Default behavior starts the interactive 3D map viewer.\n";
            return 0;
        } else if (arg == "--check") {
            headless_check = true;
        } else if (!arg.starts_with("-")) {
            hint_path = arg;
        }
    }

    std::cout << "[1/2] Locating GTA: San Andreas installation...\n";
    auto root = sa::find_game_root(hint_path);
    if (!root) {
        std::cout << "[-] GTA San Andreas installation not found.\n";
        std::cout << "    Set the SA_ROOT environment variable or pass the path directly:\n";
        std::cout << "    example: sa-cpp \"C:\\Games\\GTA San Andreas\"\n\n";
        return 1;
    }

    std::cout << "[+] Found GTA SA root: " << root->string() << "\n\n";

    if (headless_check) {
        std::cout << "[CHECK] Running headless asset verification...\n";
        auto img_path = sa::resolve_path(*root, "models/gta3.img");
        if (!img_path) {
            std::cout << "[-] models/gta3.img not found.\n";
            return 1;
        }
        auto archive = sa::ImgArchive::open(*img_path);
        if (!archive) {
            std::cout << "[-] Failed to open models/gta3.img\n";
            return 1;
        }
        std::cout << "    Items in gta3.img: " << archive->entries().size() << "\n";
        std::cout << "[CHECK] Headless verification completed.\n";
        return 0;
    }

    std::cout << "[2/2] Loading map, definitions, and placements...\n";
    auto t0 = std::chrono::steady_clock::now();
    auto world = sa::World::load(*root);
    if (!world) {
        std::cerr << "[-] Failed to load world from " << root->string() << "\n";
        return 1;
    }

    auto elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "[+] World loaded in " << elapsed << "s:\n";
    std::cout << "    - Object definitions: " << world->defs.size() << "\n";
    std::cout << "    - Map placements:     " << world->insts.size() << "\n";
    std::cout << "    - IMG archives:       " << world->imgs.size() << "\n\n";

    std::cout << "[START] Launching 3D Interactive Map Viewer...\n";
    return sa::run_viewer(*world);
}
