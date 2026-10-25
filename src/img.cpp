#include "sa/img.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace sa {

static std::string to_lower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static std::string name24(const uint8_t* b) {
    size_t end = 0;
    while (end < 24 && b[end] != 0) {
        ++end;
    }
    std::string s(reinterpret_cast<const char*>(b), end);
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::unordered_map<std::string, ImgEntry> parse_img_dir(const uint8_t* d, size_t count) {
    std::unordered_map<std::string, ImgEntry> out;
    out.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        const uint8_t* e = d + i * 32;
        uint32_t off;
        std::memcpy(&off, e, 4);

        uint16_t stream = static_cast<uint16_t>(e[4]) | (static_cast<uint16_t>(e[5]) << 8);
        uint16_t arch = static_cast<uint16_t>(e[6]) | (static_cast<uint16_t>(e[7]) << 8);

        uint32_t size = 0;
        if (stream != 0) size = stream;
        else if (arch != 0) size = arch;
        else std::memcpy(&size, e + 4, 4);

        out[name24(e + 8)] = ImgEntry{off, size};
    }
    return out;
}

std::optional<ImgArchive> ImgArchive::open(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return std::nullopt;

    uint8_t head[8] = {0};
    file.read(reinterpret_cast<char*>(head), 8);
    if (!file) return std::nullopt;

    std::unordered_map<std::string, ImgEntry> entries;

    if (std::memcmp(head, "VER2", 4) == 0) {
        uint32_t count = 0;
        std::memcpy(&count, head + 4, 4);

        std::vector<uint8_t> dir_bytes(count * 32);
        file.read(reinterpret_cast<char*>(dir_bytes.data()), dir_bytes.size());
        if (!file) return std::nullopt;

        entries = parse_img_dir(dir_bytes.data(), count);
    } else {
        auto dir_path = path;
        dir_path.replace_extension(".dir");

        std::ifstream dir_file(dir_path, std::ios::binary | std::ios::ate);
        if (!dir_file.is_open()) return std::nullopt;

        size_t dir_size = static_cast<size_t>(dir_file.tellg());
        dir_file.seekg(0);

        std::vector<uint8_t> dir_bytes(dir_size);
        dir_file.read(reinterpret_cast<char*>(dir_bytes.data()), dir_bytes.size());
        if (!dir_file) return std::nullopt;

        entries = parse_img_dir(dir_bytes.data(), dir_size / 32);
    }

    ImgArchive archive;
    archive.m_path = path;
    archive.m_file = std::move(file);
    archive.m_entries = std::move(entries);
    return archive;
}

bool ImgArchive::has(std::string_view name) const {
    return m_entries.find(to_lower(name)) != m_entries.end();
}

std::optional<std::vector<uint8_t>> ImgArchive::read(std::string_view name) {
    auto it = m_entries.find(to_lower(name));
    if (it == m_entries.end()) return std::nullopt;

    const auto& entry = it->second;
    size_t total_bytes = static_cast<size_t>(entry.sector_count) * IMG_SECTOR_SIZE;
    std::vector<uint8_t> buf(total_bytes);

    m_file.clear();
    m_file.seekg(static_cast<std::streamoff>(entry.sector_offset) * IMG_SECTOR_SIZE);
    if (!m_file) return std::nullopt;

    m_file.read(reinterpret_cast<char*>(buf.data()), total_bytes);
    size_t bytes_read = static_cast<size_t>(m_file.gcount());
    buf.resize(bytes_read);

    return buf;
}

}
