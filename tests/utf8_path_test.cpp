#include "util/utf8_path.hpp"

#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "util/text_file.hpp"

namespace manifold {
namespace {

// Names with letters outside every single-byte code page of Windows, e.g. a user name in Cyrillic with a Greek letter.
constexpr const char* kDirName = "Игорь_Ψ";
constexpr const char* kFileName = "äänet_Ψ.txt";

TEST(Utf8PathTest, TextOfPathIsTheUtf8ItWasMadeFrom) {
    const std::string text = std::string(kDirName) + "/" + kFileName;
    EXPECT_EQ(path_to_utf8(utf8_to_path(text)), text);
    EXPECT_EQ(path_to_utf8(utf8_to_path(text).filename()), kFileName);
    EXPECT_EQ(path_to_utf8(utf8_to_path("")), "");
}

TEST(Utf8PathTest, FilesWithNonAsciiNamesCanBeWrittenAndRead) {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "manifold_Utf8PathTest" / utf8_to_path(kDirName);
    std::filesystem::remove_all(dir.parent_path());
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / utf8_to_path(kFileName);
    std::ofstream(file, std::ios::binary) << "text";

    EXPECT_EQ(read_text_file(file), "text");
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(dir)) {
        names.push_back(path_to_utf8(entry.path().filename()));
    }
    EXPECT_EQ(names, std::vector<std::string>{kFileName});
    std::filesystem::remove_all(dir.parent_path());
}

}  // namespace
}  // namespace manifold
