#pragma once
#include <filesystem>
#include <optional>
#include <string_view>

namespace sa {

std::optional<std::filesystem::path> find_game_root(std::optional<std::string_view> hint = std::nullopt);

}
