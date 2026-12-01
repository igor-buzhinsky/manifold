#include "util/utf8_path.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace manifold {

std::string path_to_utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::filesystem::path utf8_to_path(std::string_view text) { return {std::u8string(text.begin(), text.end())}; }

}  // namespace manifold
