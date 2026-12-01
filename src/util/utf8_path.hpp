#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace manifold {

/// The text of `path` in UTF-8, e.g. for a log message.
///
/// The game keeps all text in UTF-8, but std::filesystem::path::string() gives the text in the system's code page on
/// Windows, which can lose characters or throw, e.g. for a user name in Cyrillic in the path of the saves. Use this
/// instead.
std::string path_to_utf8(const std::filesystem::path& path);

/// The path whose text in UTF-8 is `text`, such as a path from SDL, the command line, a console command or a JSON
/// file.
///
/// A path constructed from a `std::string` reads it in the system's code page on Windows, so a path that is text in
/// UTF-8 must be made with this.
std::filesystem::path utf8_to_path(std::string_view text);

}  // namespace manifold
