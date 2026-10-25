#include "sa/surface.hpp"
#include "sa/dat.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace sa {

namespace {

struct NameId {
    const char* name;
    size_t id;
};

constexpr NameId NAMES[] = {
    {"DEFAULT", 0},
    {"TARMAC", 1},
    {"TARMAC_FUCKED", 2},
    {"TARMAC_REALLYFUCKED", 3},
    {"PAVEMENT", 4},
    {"PAVEMENT_FUCKED", 5},
    {"GRAVEL", 6},
    {"FUCKED_CONCRETE", 7},
    {"PAINTED_GROUND", 8},
    {"GRASS_SHORT_LUSH", 9},
    {"GRASS_MEDIUM_LUSH", 10},
    {"GRASS_LONG_LUSH", 11},
    {"GRASS_SHORT_DRY", 12},
    {"GRASS_MEDIUM_DRY", 13},
    {"GRASS_LONG_DRY", 14},
    {"GOLFGRASS_ROUGH", 15},
    {"GOLFGRASS_SMOOTH", 16},
    {"STEEP_SLIDYGRASS", 17},
    {"STEEP_CLIFF", 18},
    {"FLOWERBED", 19},
    {"MEADOW", 20},
    {"WASTEGROUND", 21},
    {"WOODLANDGROUND", 22},
    {"VEGETATION", 23},
    {"MUD_WET", 24},
    {"MUD_DRY", 25},
    {"DIRT", 26},
    {"DIRTTRACK", 27},
    {"SAND_DEEP", 28},
    {"SAND_MEDIUM", 29},
    {"SAND_COMPACT", 30},
    {"SAND_ARID", 31},
    {"SAND_MORE", 32},
    {"SAND_BEACH", 33},
    {"CONCRETE_BEACH", 34},
    {"ROCK_DRY", 35},
    {"ROCK_WET", 36},
    {"ROCK_CLIFF", 37},
    {"WATER_RIVERBED", 38},
    {"WATER_SHALLOW", 39},
    {"CORNFIELD", 40},
    {"HEDGE", 41},
    {"WOOD_CRATES", 42},
    {"WOOD_SOLID", 43},
    {"WOOD_THIN", 44},
    {"GLASS", 45},
    {"GLASS_WINDOWS_LARGE", 46},
    {"GLASS_WINDOWS_SMALL", 47},
    {"EMPTY1", 48},
    {"EMPTY2", 49},
    {"GARAGE_DOOR", 50},
    {"THICK_METAL_PLATE", 51},
    {"SCAFFOLD_POLE", 52},
    {"LAMP_POST", 53},
    {"METAL_GATE", 54},
    {"METAL_CHAIN_FENCE", 55},
    {"GIRDER", 56},
    {"FIRE_HYDRANT", 57},
    {"CONTAINER", 58},
    {"NEWS_VENDOR", 59},
    {"WHEELBASE", 60},
    {"CARDBOARDBOX", 61},
    {"PED", 62},
    {"CAR", 63},
    {"CAR_PANEL", 64},
    {"CAR_MOVINGCOMPONENT", 65},
    {"TRANSPARENT_CLOTH", 66},
    {"RUBBER", 67},
    {"PLASTIC", 68},
    {"TRANSPARENT_STONE", 69},
    {"WOOD_BENCH", 70},
    {"CARPET", 71},
    {"FLOORBOARD", 72},
    {"STAIRSWOOD", 73},
    {"P_SAND", 74},
    {"P_SAND_DENSE", 75},
    {"P_SAND_ARID", 76},
    {"P_SAND_COMPACT", 77},
    {"P_SAND_ROCKY", 78},
    {"P_SANDBEACH", 79},
    {"P_GRASS_SHORT", 80},
    {"P_GRASS_MEADOW", 81},
    {"P_GRASS_DRY", 82},
    {"P_WOODLAND", 83},
    {"P_WOODDENSE", 84},
    {"P_ROADSIDE", 85},
    {"P_ROADSIDEDES", 86},
    {"P_FLOWERBED", 87},
    {"P_WASTEGROUND", 88},
    {"P_CONCRETE", 89},
    {"P_OFFICEDESK", 90},
    {"P_711SHELF1", 91},
    {"P_711SHELF2", 92},
    {"P_711SHELF3", 93},
    {"P_RESTUARANTTABLE", 94},
    {"P_BARTABLE", 95},
    {"P_UNDERWATERLUSH", 96},
    {"P_UNDERWATERBARREN", 97},
    {"P_UNDERWATERCORAL", 98},
    {"P_UNDERWATERDEEP", 99},
    {"P_RIVERBED", 100},
    {"P_RUBBLE", 101},
    {"P_BEDROOMFLOOR", 102},
    {"P_KIRCHENFLOOR", 103},
    {"P_LIVINGRMFLOOR", 104},
    {"P_CORRIDORFLOOR", 105},
    {"P_711FLOOR", 106},
    {"P_FASTFOODFLOOR", 107},
    {"P_SKANKYFLOOR", 108},
    {"P_MOUNTAIN", 109},
    {"P_MARSH", 110},
    {"P_BUSHY", 111},
    {"P_BUSHYMIX", 112},
    {"P_BUSHYDRY", 113},
    {"P_BUSHYMID", 114},
    {"P_GRASSWEEFLOWERS", 115},
    {"P_GRASSDRYTALL", 116},
    {"P_GRASSLUSHTALL", 117},
    {"P_GRASSGRNMIX", 118},
    {"P_GRASSBRNMIX", 119},
    {"P_GRASSLOW", 120},
    {"P_GRASSROCKY", 121},
    {"P_GRASSSMALLTREES", 122},
    {"P_DIRTROCKY", 123},
    {"P_DIRTWEEDS", 124},
    {"P_GRASSWEEDS", 125},
    {"P_RIVEREDGE", 126},
    {"P_POOLSIDE", 127},
    {"P_FORESTSTUMPS", 128},
    {"P_FORESTSTICKS", 129},
    {"P_FORRESTLEAVES", 130},
    {"P_DESERTROCKS", 131},
    {"P_FORRESTDRY", 132},
    {"P_SPARSEFLOWERS", 133},
    {"P_BUILDINGSITE", 134},
    {"P_DOCKLANDS", 135},
    {"P_INDUSTRIAL", 136},
    {"P_INDUSTJETTY", 137},
    {"P_CONCRETELITTER", 138},
    {"P_ALLEYRUBISH", 139},
    {"P_JUNKYARDPILES", 140},
    {"P_JUNKYARDGRND", 141},
    {"P_DUMP", 142},
    {"P_CACTUSDENSE", 143},
    {"P_AIRPORTGRND", 144},
    {"P_CORNFIELD", 145},
    {"P_GRASSLIGHT", 146},
    {"P_GRASSLIGHTER", 147},
    {"P_GRASSLIGHTER2", 148},
    {"P_GRASSMID1", 149},
    {"P_GRASSMID2", 150},
    {"P_GRASSDARK", 151},
    {"P_GRASSDARK2", 152},
    {"P_GRASSDIRTMIX", 153},
    {"P_RIVERBEDSTONE", 154},
    {"P_RIVERBEDSHALLOW", 155},
    {"P_RIVERBEDWEEDS", 156},
    {"P_SEAWEED", 157},
    {"DOOR", 158},
    {"PLASTICBARRIER", 159},
    {"PARKGRASS", 160},
    {"STAIRSSTONE", 161},
    {"STAIRSMETAL", 162},
    {"STAIRSCARPET", 163},
    {"FLOORMETAL", 164},
    {"FLOORCONCRETE", 165},
    {"BIN_BAG", 166},
    {"THIN_METAL_SHEET", 167},
    {"METAL_BARREL", 168},
    {"PLASTIC_CONE", 169},
    {"PLASTIC_DUMPSTER", 170},
    {"METAL_DUMPSTER", 171},
    {"WOOD_PICKET_FENCE", 172},
    {"WOOD_SLATTED_FENCE", 173},
    {"WOOD_RANCH_FENCE", 174},
    {"UNBREAKABLE_GLASS", 175},
    {"HAY_BALE", 176},
    {"GORE", 177},
    {"RAILTRACK", 178}
};

static bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}

Surfaces::Surfaces() {
    adhesion.fill(1.0f);
    wet.fill(0.0f);
    groups.fill(2);
}

Surfaces Surfaces::load(const std::filesystem::path& root) {
    auto read_text = [&](std::string_view rel) -> std::string {
        if (auto p = resolve_path(root, rel)) {
            std::ifstream f(*p);
            if (f.is_open()) {
                return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            }
        }
        return {};
    };

    return parse(read_text("data/surface.dat"), read_text("data/surfinfo.dat"));
}

Surfaces Surfaces::parse(std::string_view matrix, std::string_view info) {
    const char* group_names[6] = {"RUBBER", "HARD", "ROAD", "LOOSE", "SAND", "WET"};
    float limits[6][6];
    for (int i = 0; i < 6; ++i) {
        for (int j = 0; j < 6; ++j) {
            limits[i][j] = 4.5f;
        }
    }

    std::istringstream m_stream{std::string(matrix)};
    std::string line;
    while (std::getline(m_stream, line)) {
        std::istringstream ls{line};
        std::string name;
        if (!(ls >> name)) continue;

        int row = -1;
        for (int g = 0; g < 6; ++g) {
            if (iequals(name, group_names[g])) {
                row = g;
                break;
            }
        }
        if (row < 0) continue;

        for (int col = 0; col <= row; ++col) {
            float val;
            if (ls >> val && std::isfinite(val) && val >= 0.0f) {
                limits[row][col] = val;
                limits[col][row] = val;
            }
        }
    }

    Surfaces out;
    size_t materials[256];
    std::fill_n(materials, 256, 2);
    materials[60] = 0;

    std::istringstream i_stream{std::string(info)};
    while (std::getline(i_stream, line)) {
        std::istringstream ls{line};
        std::string mat_name, grp_name;
        int dummy = 0;
        float wet_val = 0.0f;
        if (!(ls >> mat_name >> grp_name >> dummy >> wet_val)) continue;

        int id = -1;
        for (const auto& entry : NAMES) {
            if (iequals(entry.name, mat_name)) {
                id = static_cast<int>(entry.id);
                break;
            }
        }
        if (id < 0 || id >= 256) continue;

        for (size_t g = 0; g < 6; ++g) {
            if (iequals(grp_name, group_names[g])) {
                materials[id] = g;
                break;
            }
        }
        if (std::isfinite(wet_val)) {
            out.wet[id] = wet_val;
        }
    }

    float reference = std::max(limits[2][materials[60]], 0.01f);
    for (size_t id = 0; id < 256; ++id) {
        out.adhesion[id] = limits[materials[id]][materials[60]] / reference;
        out.groups[id] = static_cast<uint8_t>(materials[id]);
    }

    return out;
}

float Surfaces::grip(uint8_t material, float wetness) const {
    float clamped_wet = std::clamp(wetness, 0.0f, 1.0f);
    return std::max(0.0f, adhesion[material] * (1.0f + wet[material] * clamped_wet));
}

float Surfaces::vehicle_grip(uint8_t material, float wetness, uint64_t flags, bool player) const {
    float bonus = 1.0f;
    if (player && groups[material] > 2) {
        if (flags & 0x200000) bonus = 1.4f;
        else if (flags & 0x100000) bonus = 1.15f;
    }
    return grip(material, wetness) * bonus;
}

uint8_t audio_footstep_bank(uint8_t material) {
    const char* name = nullptr;
    for (const auto& entry : NAMES) {
        if (entry.id == material) {
            name = entry.name;
            break;
        }
    }
    if (!name) return 0;

    std::string s(name);
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    if (s.find("GRASS") != std::string::npos) return 1;
    if (s.find("GRAVEL") != std::string::npos) return 2;
    if (s.find("METAL") != std::string::npos || s.find("STEEL") != std::string::npos) return 3;
    if (s.find("SAND") != std::string::npos) return 4;
    if (s.find("TILE") != std::string::npos || s.find("CERAMIC") != std::string::npos) return 5;
    if (s.find("WOOD") != std::string::npos) return 6;
    return 0;
}

const char* surface_name(uint8_t material) {
    for (const auto& entry : NAMES) {
        if (entry.id == material) return entry.name;
    }
    return "UNKNOWN";
}

}
