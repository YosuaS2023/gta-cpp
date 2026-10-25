#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <filesystem>
#include <fstream>
#include <cstdint>

namespace sa {

constexpr uint64_t IMG_SECTOR_SIZE = 2048;

struct ImgEntry {
    uint32_t sector_offset = 0;
    uint32_t sector_count = 0;
};

class ImgArchive {
public:
    ImgArchive() = default;
    ImgArchive(ImgArchive&&) noexcept = default;
    ImgArchive& operator=(ImgArchive&&) noexcept = default;
    ImgArchive(const ImgArchive&) = delete;
    ImgArchive& operator=(const ImgArchive&) = delete;

    static std::optional<ImgArchive> open(const std::filesystem::path& path);

    bool has(std::string_view name) const;
    std::optional<std::vector<uint8_t>> read(std::string_view name);
    const std::unordered_map<std::string, ImgEntry>& entries() const { return m_entries; }

private:
    std::filesystem::path m_path;
    mutable std::ifstream m_file;
    std::unordered_map<std::string, ImgEntry> m_entries;
};

std::unordered_map<std::string, ImgEntry> parse_img_dir(const uint8_t* data, size_t count);

}
