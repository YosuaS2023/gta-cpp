#include "sa/dat.hpp"
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstring>

namespace sa {

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string to_upper(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) ++start;
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) --end;
    return std::string(sv.substr(start, end - start));
}

std::optional<std::filesystem::path> resolve_path(const std::filesystem::path& root, std::string_view rel) {
    namespace fs = std::filesystem;
    fs::path cur = root;

    size_t start = 0;
    while (start < rel.size()) {
        while (start < rel.size() && (rel[start] == '/' || rel[start] == '\\')) ++start;
        if (start >= rel.size()) break;
        size_t end = start;
        while (end < rel.size() && rel[end] != '/' && rel[end] != '\\') ++end;

        std::string part(rel.substr(start, end - start));
        start = end;

        fs::path direct = cur / part;
        if (fs::exists(direct)) {
            cur = direct;
            continue;
        }

        std::string want = to_lower(part);
        bool found = false;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(cur, ec)) {
            if (to_lower(entry.path().filename().string()) == want) {
                cur = entry.path();
                found = true;
                break;
            }
        }
        if (!found) return std::nullopt;
    }

    return cur;
}

GtaDat parse_gta_dat(std::string_view text) {
    GtaDat d;
    std::istringstream stream{std::string(text)};
    std::string line;

    while (std::getline(stream, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') continue;

        std::istringstream line_stream{trimmed};
        std::string key, val;
        line_stream >> key;
        std::getline(line_stream, val);
        val = trim(val);

        std::string k_upper = to_upper(key);
        if (k_upper == "IDE") d.ide.push_back(val);
        else if (k_upper == "IPL") d.ipl.push_back(val);
        else if (k_upper == "IMG") d.img.push_back(val);
        else if (k_upper == "COLFILE") d.col.push_back(val);
    }
    return d;
}

static std::vector<std::string> split_fields(std::string_view line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start < line.size()) {
        while (start < line.size() && (line[start] == ',' || std::isspace(static_cast<unsigned char>(line[start])))) {
            ++start;
        }
        if (start >= line.size()) break;
        size_t end = start;
        while (end < line.size() && line[end] != ',' && !std::isspace(static_cast<unsigned char>(line[end]))) {
            ++end;
        }
        out.emplace_back(line.substr(start, end - start));
        start = end;
    }
    return out;
}

Ide parse_ide(std::string_view text) {
    Ide out;
    std::istringstream stream{std::string(text)};
    std::string raw_line;
    std::string section;

    while (std::getline(stream, raw_line)) {
        size_t comment = raw_line.find('#');
        std::string line = trim(comment != std::string::npos ? raw_line.substr(0, comment) : raw_line);
        if (line.empty()) continue;

        std::string lower = to_lower(line);
        if (section.empty()) {
            section = lower;
            continue;
        }
        if (lower == "end") {
            section.clear();
            continue;
        }

        auto f = split_fields(line);
        if (section == "objs" || section == "tobj" || section == "anim") {
            if (f.size() < 5) continue;
            try {
                int32_t id = std::stoi(f[0]);
                bool timed = (section == "tobj");
                size_t core = timed ? (f.size() - 2) : f.size();
                size_t dist_i = (section == "anim") ? 4 : (core == 5 ? 3 : 4);

                float draw_dist = 100.0f;
                if (dist_i < f.size()) {
                    try { draw_dist = std::stof(f[dist_i]); } catch (...) {}
                }

                uint32_t flags = 0;
                if (core > 0 && core - 1 < f.size()) {
                    try { flags = static_cast<uint32_t>(std::stoul(f[core - 1])); } catch (...) {}
                }

                std::optional<std::pair<uint8_t, uint8_t>> time;
                if (timed && f.size() >= 2) {
                    try {
                        uint8_t on = static_cast<uint8_t>(std::stof(f[f.size() - 2]));
                        uint8_t off = static_cast<uint8_t>(std::stof(f[f.size() - 1]));
                        time = {on, off};
                    } catch (...) {}
                }

                out.objs.push_back(ObjDef{
                    id,
                    to_lower(f[1]),
                    to_lower(f[2]),
                    draw_dist,
                    flags,
                    time
                });
            } catch (...) {}
        } else if (section == "txdp") {
            if (f.size() >= 2) {
                out.txdp.push_back({to_lower(f[0]), to_lower(f[1])});
            }
        }
    }
    return out;
}

std::vector<Inst> parse_ipl_text(std::string_view text) {
    std::vector<Inst> out;
    std::istringstream stream{std::string(text)};
    std::string raw_line;
    std::string section;

    while (std::getline(stream, raw_line)) {
        size_t comment = raw_line.find('#');
        std::string line = trim(comment != std::string::npos ? raw_line.substr(0, comment) : raw_line);
        if (line.empty()) continue;

        std::string lower = to_lower(line);
        if (section.empty()) {
            section = lower;
            continue;
        }
        if (lower == "end") {
            section.clear();
            continue;
        }
        if (section != "inst") continue;

        auto f = split_fields(line);
        if (f.size() < 10) continue;

        try {
            int32_t id = std::stoi(f[0]);
            size_t b = (f.size() >= 11) ? 3 : 2;
            int32_t interior = (f.size() >= 11) ? std::stoi(f[2]) : 0;

            float px = std::stof(f[b + 0]);
            float py = std::stof(f[b + 1]);
            float pz = std::stof(f[b + 2]);

            float rx = std::stof(f[b + 3]);
            float ry = std::stof(f[b + 4]);
            float rz = std::stof(f[b + 5]);
            float rw = std::stof(f[b + 6]);

            int32_t lod = -1;
            if (b + 7 < f.size()) {
                try { lod = std::stoi(f[b + 7]); } catch (...) {}
            }

            out.push_back(Inst{id, interior, Vec3{px, py, pz}, Vec4{rx, ry, rz, rw}, lod});
        } catch (...) {}
    }
    return out;
}

std::optional<std::vector<Inst>> parse_ipl_binary(std::span<const uint8_t> d) {
    if (d.size() < 76 || std::memcmp(d.data(), "bnry", 4) != 0) return std::nullopt;

    auto u = [&](size_t o) -> size_t {
        uint32_t val;
        std::memcpy(&val, &d[o], 4);
        return val;
    };
    auto f = [&](size_t o) -> float {
        float val;
        std::memcpy(&val, &d[o], 4);
        return val;
    };

    size_t n = u(4);
    size_t off = u(28);
    if (off + n * 40 > d.size()) return std::nullopt;

    std::vector<Inst> out;
    out.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        size_t o = off + i * 40;
        int32_t id = static_cast<int32_t>(u(o + 28));
        int32_t interior = static_cast<int32_t>(u(o + 32));
        int32_t lod = static_cast<int32_t>(u(o + 36));

        out.push_back(Inst{
            id,
            interior,
            Vec3{f(o), f(o + 4), f(o + 8)},
            Vec4{f(o + 12), f(o + 16), f(o + 20), f(o + 24)},
            lod
        });
    }

    return out;
}

}
