#include "render/texture_image.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>
#include <gtest/gtest.h>
#include <stb_image_write.h>

#include "util/utf8_path.hpp"
#include "world/door.hpp"

namespace manifold {
namespace {

/// Creates an empty directory for one test and removes it afterwards.
class TextureImageTest : public testing::Test {
protected:
    void SetUp() override {
        const testing::TestInfo* info = testing::UnitTest::GetInstance()->current_test_info();
        dir_ = std::filesystem::temp_directory_path() /
               ("manifold_" + std::string(info->test_suite_name()) + "_" + info->name());
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
    }

    void TearDown() override { std::filesystem::remove_all(dir_); }

    /// Writes a PNG of one color at `relative` inside the test directory, creating directories as needed.
    std::filesystem::path write_png(const std::string& relative, int width, int height) const {
        const std::filesystem::path path = dir_ / relative;
        std::filesystem::create_directories(path.parent_path());
        const std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4,
                                               200);
        // stb's fopen() takes the path in the code page on Windows, which is fine for the ASCII names of the tests.
        EXPECT_NE(stbi_write_png(path.string().c_str(), width, height, 4, pixels.data(), width * 4), 0);
        return path;
    }

    /// Writes a file that is not a valid PNG.
    std::filesystem::path write_broken(const std::string& relative) const {
        const std::filesystem::path path = dir_ / relative;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << "not a png";
        return path;
    }

    const std::filesystem::path& dir() const { return dir_; }

private:
    std::filesystem::path dir_;
};

TEST_F(TextureImageTest, LoadsFileWithNonAsciiPath) {
    // E.g. a copy of the game in a folder named in Cyrillic, which Windows can't open by a path in its code page.
    const std::filesystem::path copy = dir() / utf8_to_path("Ψ_Ж") / utf8_to_path("kuva_ä.png");
    std::filesystem::create_directories(copy.parent_path());
    std::filesystem::copy_file(write_png("a.png", 3, 2), copy);
    const std::optional<Image> image = load_image(copy);
    ASSERT_TRUE(image.has_value());
    EXPECT_EQ(image->width, 3);
    EXPECT_EQ(image->height, 2);
    EXPECT_TRUE(load_level_texture(copy).has_value());
}

TEST_F(TextureImageTest, LoadsSizeAndRgbaPixels) {
    const std::optional<Image> image = load_image(write_png("a.png", 3, 2));
    ASSERT_TRUE(image.has_value());
    EXPECT_EQ(image->width, 3);
    EXPECT_EQ(image->height, 2);
    ASSERT_EQ(image->pixels.size(), 3U * 2U * 4U);
    EXPECT_EQ(image->pixels[0], 200);
}

TEST_F(TextureImageTest, BrokenOrMissingFileGivesNothing) {
    testing::internal::CaptureStderr();
    EXPECT_FALSE(load_image(write_broken("broken.png")).has_value());
    EXPECT_FALSE(load_image(dir() / "missing.png").has_value());
    EXPECT_NE(testing::internal::GetCapturedStderr().find("[warning]"), std::string::npos);
}

TEST_F(TextureImageTest, LevelTextureMustNotBeTooLarge) {
    const std::filesystem::path wide = write_png("wide.png", kMaxTextureSize + 1, 4);
    const std::filesystem::path tall = write_png("tall.png", 4, kMaxTextureSize + 1);
    testing::internal::CaptureStderr();
    EXPECT_FALSE(load_level_texture(wide).has_value());
    EXPECT_FALSE(load_level_texture(tall).has_value());
    EXPECT_FALSE(load_level_texture(write_broken("broken.png")).has_value());
    EXPECT_FALSE(load_level_texture(dir() / "missing.png").has_value());
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] Texture " + path_to_utf8(wide) + " is 129x4, larger than 128x128"), std::string::npos)
        << log;
    EXPECT_NE(log.find("[warning] Can't load " + path_to_utf8(dir() / "broken.png")), std::string::npos) << log;

    const std::optional<Image> largest = load_level_texture(write_png("ok.png", kMaxTextureSize, kMaxTextureSize));
    ASSERT_TRUE(largest.has_value());
    EXPECT_EQ(largest->width, kMaxTextureSize);
    EXPECT_EQ(largest->height, kMaxTextureSize);
}

TEST(FallbackTextureTest, IsOneOpaquePixel) {
    const Image image = fallback_texture();
    EXPECT_EQ(image.width, 1);
    EXPECT_EQ(image.height, 1);
    ASSERT_EQ(image.pixels.size(), 4U);
    EXPECT_EQ(image.pixels[3], 255);
}

TEST(MeanLinearColorTest, AveragesInLinearRgb) {
    // Black and white average to 0.5 in linear RGB, not to sRGB 128 (0.216 linear). Opacity is ignored.
    const Image image{.width = 2, .height = 1, .pixels = {0, 0, 255, 0, 255, 255, 255, 255}};
    const glm::vec3 mean = mean_linear_color(image);
    EXPECT_FLOAT_EQ(mean.r, 0.5f);
    EXPECT_FLOAT_EQ(mean.g, 0.5f);
    EXPECT_FLOAT_EQ(mean.b, 1.0f);
}

TEST(MeanLinearColorTest, ConvertsSrgbToLinear) {
    const glm::vec3 mean = mean_linear_color({.width = 1, .height = 1, .pixels = {128, 10, 188, 255}});
    EXPECT_NEAR(mean.r, 0.2158f, 1e-4f);
    EXPECT_NEAR(mean.g, 10.0f / 255.0f / 12.92f, 1e-6f);
    EXPECT_NEAR(mean.b, 0.5029f, 1e-4f);
}

TEST(MeanLinearColorTest, EmptyImageIsBlack) { EXPECT_EQ(mean_linear_color(Image{}), glm::vec3(0.0f)); }

/// A grey image of `size` x `size` pixels whose pixel (x, y) has the sRGB value `value(x, y)`.
template <typename Value>
Image grey_image(int size, Value value) {
    Image image{.width = size, .height = size, .pixels = {}};
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto byte = static_cast<std::uint8_t>(value(x, y));
            image.pixels.insert(image.pixels.end(), {byte, byte, byte, 255});
        }
    }
    return image;
}

TEST(TextureContrastTest, IsNoneForOneColorAndForAnEmptyImage) {
    EXPECT_NEAR(texture_contrast(grey_image(128, [](int, int) { return 90; })), 0.0f, 1e-4f);
    EXPECT_NEAR(texture_contrast(grey_image(1, [](int, int) { return 200; })), 0.0f, 1e-4f);
    EXPECT_FLOAT_EQ(texture_contrast(Image{}), 0.0f);
}

TEST(TextureContrastTest, IsHalfTheLightnessApartOfTwoHalves) {
    // Lightness 0 and 100, half of the pixels each.
    const Image halves = grey_image(128, [](int x, int) { return x < 64 ? 0 : 255; });
    EXPECT_NEAR(texture_contrast(halves), 50.0f, 1e-3f);
    // sRGB 119 is about lightness 50.
    const Image grey = grey_image(128, [](int x, int) { return x < 64 ? 119 : 255; });
    EXPECT_NEAR(texture_contrast(grey), 25.0f, 0.2f);
}

TEST(TextureContrastTest, AveragesOutFineNoiseButKeepsLargerPatterns) {
    // A checkerboard of single pixels averages to one grey, but one of 8 x 8 pixels, like bricks, stays.
    const Image fine = grey_image(128, [](int x, int y) { return (x + y) % 2 == 0 ? 0 : 255; });
    EXPECT_NEAR(texture_contrast(fine), 0.0f, 1e-3f);
    const Image coarse = grey_image(128, [](int x, int y) { return ((x / 8) + (y / 8)) % 2 == 0 ? 0 : 255; });
    EXPECT_NEAR(texture_contrast(coarse), 50.0f, 1e-3f);
    // The same pattern in a smaller texture, which covers as much of a surface, has the same contrast.
    const Image small = grey_image(64, [](int x, int y) { return ((x / 4) + (y / 4)) % 2 == 0 ? 0 : 255; });
    EXPECT_NEAR(texture_contrast(small), 50.0f, 1e-3f);
}

TEST(TextureContrastTest, IsNoneForAnImageWithTooFewPixels) {
    const Image broken{.width = 2, .height = 2, .pixels = {0, 0, 0, 255}};
    EXPECT_FLOAT_EQ(texture_contrast(broken), 0.0f);
}

TEST(TextureHorizontalLinesTest, IsNoneForOneColorAndForAnEmptyImage) {
    EXPECT_FLOAT_EQ(texture_horizontal_lines(grey_image(16, [](int, int) { return 90; })), 0.0f);
    EXPECT_FLOAT_EQ(texture_horizontal_lines(Image{}), 0.0f);
}

TEST(TextureHorizontalLinesTest, IsStrongForHorizontalLinesAndWeakForVerticalOnes) {
    // A dark line every 8 rows, as between courses of bricks: the edges are in 2 of every 8 rows, above and below the
    // line, so the mean is 1/4 of the edge in those rows and the standard deviation sqrt(3)/4 of it.
    const Image horizontal = grey_image(32, [](int, int y) { return y % 8 == 0 ? 0 : 200; });
    EXPECT_NEAR(texture_horizontal_lines(horizontal), std::sqrt(3.0f), 1e-4f);
    // The same lines run vertically, like the grain of wood: every row has the same edges, which is none here.
    const Image vertical = grey_image(32, [](int x, int) { return x % 8 == 0 ? 0 : 200; });
    EXPECT_FLOAT_EQ(texture_horizontal_lines(vertical), 0.0f);
    // A fine checkerboard has edges in every row alike.
    const Image checkerboard = grey_image(32, [](int x, int y) { return (x + y) % 2 == 0 ? 0 : 200; });
    EXPECT_NEAR(texture_horizontal_lines(checkerboard), 0.0f, 1e-6f);
}

TEST(TextureHorizontalLinesTest, WorksForImagesThatArentSquare) {
    // As in IsStrongForHorizontalLinesAndWeakForVerticalOnes, in a narrow image and in a wide one.
    const auto lines = [](int, int y) { return y % 8 == 0 ? 0 : 200; };
    Image narrow{.width = 8, .height = 32, .pixels = {}};
    Image wide{.width = 32, .height = 8, .pixels = {}};
    for (Image* image : {&narrow, &wide}) {
        for (int y = 0; y < image->height; ++y) {
            for (int x = 0; x < image->width; ++x) {
                const auto byte = static_cast<std::uint8_t>(lines(x, y));
                image->pixels.insert(image->pixels.end(), {byte, byte, byte, 255});
            }
        }
        EXPECT_NEAR(texture_horizontal_lines(*image), std::sqrt(3.0f), 1e-4f) << image->width << "x" << image->height;
    }
    // A single row is compared with itself, so it has no edges.
    const Image row{.width = 2, .height = 1, .pixels = {0, 0, 0, 255, 255, 255, 255, 255}};
    EXPECT_FLOAT_EQ(texture_horizontal_lines(row), 0.0f);
    // An image with fewer pixels than its size needs has none.
    const Image broken{.width = 2, .height = 2, .pixels = {0, 0, 0, 255}};
    EXPECT_FLOAT_EQ(texture_horizontal_lines(broken), 0.0f);
}

TEST(TextureHorizontalLinesTest, CountsTheEdgeBetweenTheLastRowAndTheFirst) {
    // The texture repeats, so the last row, which is dark, meets the first, which isn't: a line at the edge of the
    // texture counts as one inside it.
    const Image at_edge = grey_image(32, [](int, int y) { return y == 31 ? 0 : 200; });
    const Image inside = grey_image(32, [](int, int y) { return y == 15 ? 0 : 200; });
    EXPECT_GT(texture_horizontal_lines(at_edge), 1.0f);
    EXPECT_NEAR(texture_horizontal_lines(at_edge), texture_horizontal_lines(inside), 1e-5f);
}

/// The sRGB color of pixel (x, y) of an RGBA image.
std::array<int, 3> pixel_at(const Image& image, int x, int y) {
    const auto index = static_cast<std::size_t>((y * image.width) + x) * 4;
    return {image.pixels.at(index), image.pixels.at(index + 1), image.pixels.at(index + 2)};
}

TEST(DoorTextureTest, IsOpaqueSquareAndTheSameEveryTime) {
    for (const DoorLook look : {DoorLook::kWood, DoorLook::kMetal}) {
        const Image door = make_door_texture(look);
        EXPECT_EQ(door.width, kDoorTextureSize);
        EXPECT_EQ(door.height, kDoorTextureSize);
        ASSERT_EQ(door.pixels.size(), static_cast<std::size_t>(kDoorTextureSize) * kDoorTextureSize * 4);
        for (std::size_t i = 3; i < door.pixels.size(); i += 4) {
            EXPECT_EQ(door.pixels[i], 255);
        }
        EXPECT_EQ(make_door_texture(look).pixels, door.pixels);
    }
    EXPECT_NE(make_door_texture(DoorLook::kWood).pixels, make_door_texture(DoorLook::kMetal).pixels);
}

TEST(DoorTextureTest, WoodIsBrownAndTheBandIsGrey) {
    const Image wood = make_door_texture(DoorLook::kWood);
    const std::array<int, 3> plank = pixel_at(wood, 5, 10);
    EXPECT_GT(plank[0], plank[2] + 30);
    const std::array<int, 3> band = pixel_at(wood, 5, 45);
    EXPECT_LT(band[0] - band[2], 20);
}

TEST(DoorTextureTest, MetalIsGreyWithALitRibAndDarkSeams) {
    const Image metal = make_door_texture(DoorLook::kMetal);
    const std::array<int, 3> plate = pixel_at(metal, 10, 10);
    EXPECT_LE(plate[0], plate[2]);  // Grey, slightly blue.
    EXPECT_LT(plate[2] - plate[0], 20);
    const std::array<int, 3> seam = pixel_at(metal, 32, 10);
    EXPECT_LT(seam[0], plate[0] / 2);
    const std::array<int, 3> rib_top = pixel_at(metal, 10, 40);
    EXPECT_GT(rib_top[0], plate[0]);
}

/// A `width` x `height` image of one RGBA color.
Image plain_image(int width, int height, std::array<std::uint8_t, 4> rgba) {
    Image image{.width = width, .height = height, .pixels = {}};
    for (int i = 0; i < width * height; ++i) {
        image.pixels.insert(image.pixels.end(), rgba.begin(), rgba.end());
    }
    return image;
}

TEST(DownscaleTest, DownscalingAveragesTheCoveredPixelsByTheirOpacity) {
    // 4 x 2: the left half opaque red over transparent black, the right half half-transparent white and opaque white.
    Image image = plain_image(4, 2, {0, 0, 0, 0});
    const auto set = [&image](int x, int y, std::array<std::uint8_t, 4> rgba) {
        const std::ptrdiff_t at = ((static_cast<std::ptrdiff_t>(y) * 4) + x) * 4;
        std::ranges::copy(rgba, image.pixels.begin() + at);
    };
    set(0, 0, {255, 0, 0, 255});
    set(2, 0, {255, 255, 255, 128});
    set(3, 0, {255, 255, 255, 255});
    set(2, 1, {255, 255, 255, 255});
    set(3, 1, {255, 255, 255, 255});
    const Image small = downscale(image, 2, 1);
    ASSERT_EQ(small.width, 2);
    ASSERT_EQ(small.height, 1);
    // The red keeps its color, without the black of the transparent pixels, and a quarter of the opacity.
    EXPECT_EQ(std::vector<std::uint8_t>(small.pixels.begin(), small.pixels.begin() + 4),
              (std::vector<std::uint8_t>{255, 0, 0, 64}));
    EXPECT_EQ(std::vector<std::uint8_t>(small.pixels.begin() + 4, small.pixels.end()),
              (std::vector<std::uint8_t>{255, 255, 255, 223}));
    EXPECT_EQ(downscale(image, 0, 1).width, 0);
    // A transparent pixel gets the mean color of the visible ones, not black: one red and three white, opaque, and one
    // white, half as opaque, are 3.5 / 4.5 of green and blue in linear light, 228 in sRGB.
    Image wide = plain_image(5, 2, {0, 0, 0, 0});
    std::ranges::copy(image.pixels.begin(), image.pixels.begin() + 16, wide.pixels.begin());
    std::ranges::copy(image.pixels.begin() + 16, image.pixels.end(), wide.pixels.begin() + 20);
    const Image three = downscale(wide, 5, 1);
    EXPECT_EQ(three.pixels[19], 0);
    EXPECT_EQ(std::vector<std::uint8_t>(three.pixels.begin() + 16, three.pixels.begin() + 19),
              (std::vector<std::uint8_t>{255, 228, 228}));
}

TEST(DownscaleTest, MidGreyIsAveragedInLinearLight) {
    // Black and white average to half the light, which is 188 in sRGB, not 128.
    Image image = plain_image(2, 1, {0, 0, 0, 255});
    std::fill(image.pixels.begin() + 4, image.pixels.begin() + 7, 255);
    EXPECT_EQ(downscale(image, 1, 1).pixels, (std::vector<std::uint8_t>{188, 188, 188, 255}));
}

TEST(DownscaleTest, ScalingToATexelDensityFitsTheLongerSideKeepingTheProportions) {
    const Image image = plain_image(118, 98, {10, 20, 30, 255});
    // 0.3 m at 64 texels per metre: 19 pixels across.
    const Image small = scale_to_texel_density(image, 0.3f, 64.0f);
    EXPECT_EQ(small.width, 19);
    EXPECT_EQ(small.height, 16);
    EXPECT_EQ(std::vector<std::uint8_t>(small.pixels.begin(), small.pixels.begin() + 4),
              (std::vector<std::uint8_t>{10, 20, 30, 255}));
    const Image tall = scale_to_texel_density(plain_image(10, 40, {0, 0, 0, 255}), 0.25f, 64.0f);
    EXPECT_EQ(tall.width, 4);
    EXPECT_EQ(tall.height, 16);
    // Never scaled up.
    const Image same = scale_to_texel_density(image, 10.0f, 64.0f);
    EXPECT_EQ(same.width, 118);
    EXPECT_EQ(same.pixels, image.pixels);
}

TEST(MonsterPlaceholderTest, IsAnOpaqueSquareWithADarkBorder) {
    const Image image = make_monster_placeholder();
    ASSERT_EQ(image.width, kMonsterPlaceholderSize);
    ASSERT_EQ(image.height, kMonsterPlaceholderSize);
    ASSERT_EQ(image.pixels.size(), static_cast<std::size_t>(kMonsterPlaceholderSize * kMonsterPlaceholderSize * 4));
    const auto pixel = [&image](int x, int y) {
        const std::size_t at =
            ((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width)) + static_cast<std::size_t>(x)) * 4;
        return std::array<std::uint8_t, 4>{image.pixels[at], image.pixels[at + 1], image.pixels[at + 2],
                                           image.pixels[at + 3]};
    };
    for (std::size_t i = 3; i < image.pixels.size(); i += 4) {
        EXPECT_EQ(image.pixels[i], 255);
    }
    EXPECT_EQ(pixel(0, 0), (std::array<std::uint8_t, 4>{0, 0, 0, 255}));
    EXPECT_EQ(pixel(kMonsterPlaceholderSize - 1, 5), (std::array<std::uint8_t, 4>{0, 0, 0, 255}));
    const std::array<std::uint8_t, 4> middle = pixel(kMonsterPlaceholderSize / 2, kMonsterPlaceholderSize / 2);
    EXPECT_GT(middle[0], middle[1]);
    EXPECT_GT(middle[0], middle[2]);
}

}  // namespace
}  // namespace manifold
