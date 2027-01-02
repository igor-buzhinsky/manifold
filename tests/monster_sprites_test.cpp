#include "world/monster_sprites.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>
#include <stb_image_write.h>

#include "render/monster_art.hpp"
#include "render/texture_image.hpp"
#include "world/monster.hpp"

namespace manifold {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

/// The text of a file of sprites whose sheet `sheet.png` has 3 x 3 cells, and whose animations are `stand`, `walk` and
/// `attack`.
std::string sprites_json(const std::string& stand, const std::string& walk, const std::string& attack) {
    return R"({"sheet": "sheet.png", "columns": 3, "rows": 3, "body_height": 100, "animations": {"stand": )" + stand +
           R"(, "walk": )" + walk + R"(, "attack": )" + attack + "}}";
}

// The cells that they show, in the order of MonsterSprites::cells: (0, 0), (1, 0), (1, 1), (2, 0), (2, 1), (0, 2), as
// (row, column); the attack ends with the cell of the stand.
const std::string kStand = R"({"loop": true, "rows": [0], "frames": [{"column": 0, "duration": 0.5}]})";
const std::string kWalk =
    R"({"loop": true, "rows": [1, 2], "frames": [{"column": 0, "duration": 0.1}, {"column": 1, "duration": 0.3}]})";
const std::string kAttack =
    R"({"loop": false, "rows": [0], "frames": [{"column": 2, "duration": 0.2}, {"column": 0, "duration": 0.2}]})";

/// The log of parsing `json`, which must fail.
std::string parse_error(const std::string& json) {
    testing::internal::CaptureStderr();
    const std::optional<MonsterSprites> sprites = parse_monster_sprites(json, "dir", "test.json");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_FALSE(sprites.has_value()) << json;
    return log;
}

/// The text of a file of sprites with kWalk and kAttack whose stand is `frames` from row 0.
std::string stand_json(const std::string& frames) {
    return sprites_json(R"({"loop": true, "rows": [0], "frames": [)" + frames + "]}", kWalk, kAttack);
}

TEST(MonsterSpritesTest, ParsesAnimationsAndListsEachCellOnce) {
    const std::optional<MonsterSprites> sprites =
        parse_monster_sprites(sprites_json(kStand, kWalk, kAttack), "dir", "test.json");
    ASSERT_TRUE(sprites.has_value());
    EXPECT_EQ(sprites->sheet, std::filesystem::path("dir") / "sheet.png");
    EXPECT_EQ(sprites->columns, 3);
    EXPECT_EQ(sprites->rows, 3);
    EXPECT_EQ(sprites->body_height, 100);
    EXPECT_EQ(sprites->cells, (std::vector<SpriteCell>{{.row = 0, .column = 0},
                                                       {.row = 1, .column = 0},
                                                       {.row = 1, .column = 1},
                                                       {.row = 2, .column = 0},
                                                       {.row = 2, .column = 1},
                                                       {.row = 0, .column = 2}}));
    EXPECT_TRUE(sprites->stand.loop);
    EXPECT_EQ(sprites->stand.looks, (std::vector<std::vector<SpriteFrame>>{{{.image = 0, .duration = 0.5f}}}));
    // Each row is a look, with the same columns.
    ASSERT_EQ(sprites->walk.looks.size(), 2U);
    EXPECT_EQ(sprites->walk.looks[0],
              (std::vector<SpriteFrame>{{.image = 1, .duration = 0.1f}, {.image = 2, .duration = 0.3f}}));
    EXPECT_EQ(sprites->walk.looks[1],
              (std::vector<SpriteFrame>{{.image = 3, .duration = 0.1f}, {.image = 4, .duration = 0.3f}}));
    EXPECT_FLOAT_EQ(sprites->walk.duration(), 0.4f);
    EXPECT_FALSE(sprites->attack.loop);
    // The attack ends with the picture of the stand, which is the same cell.
    EXPECT_EQ(sprites->attack.looks[0],
              (std::vector<SpriteFrame>{{.image = 5, .duration = 0.2f}, {.image = 0, .duration = 0.2f}}));
}

TEST(MonsterSpritesTest, WrongFilesGiveNothingWithAWarning) {
    EXPECT_NE(parse_error("{").find("[warning] Monster sprites test.json are not valid JSON"), std::string::npos);
    EXPECT_NE(parse_error("[]").find("the file is [], not an object"), std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 1, "rows": 1, "body_height": 100})")
                  .find("the file has no animations"),
              std::string::npos);
    EXPECT_NE(
        parse_error(R"({"columns": 1, "rows": 1, "body_height": 100, "animations": {}})").find("the file has no sheet"),
        std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "", "columns": 1, "rows": 1, "body_height": 1, "animations": {}})")
                  .find(R"(the file has the sheet "", not a path)"),
              std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 0, "rows": 1, "body_height": 1, "animations": {}})")
                  .find("the file has the columns 0, not a whole number from 1 to"),
              std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 1, "rows": 1.5, "body_height": 1, "animations": {}})")
                  .find("the file has the rows 1.5, not a whole number from 1 to"),
              std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 1, "rows": 1, "body_height": 0, "animations": {}})")
                  .find("the file has the body_height 0, not a whole number from 1 to"),
              std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 1, "rows": 1, "body_height": 1, "animations": {}, "x": 1})")
                  .find("the file has an unknown field x"),
              std::string::npos);
    EXPECT_NE(parse_error(R"({"sheet": "a.png", "columns": 1, "rows": 1, "body_height": 1,
                              "animations": {"stand": 1, "walk": 1}})")
                  .find("animations has no attack"),
              std::string::npos);
    EXPECT_NE(
        parse_error(
            sprites_json(kStand, R"({"loop": true, "rows": [], "frames": [{"column": 0, "duration": 1}]})", kAttack))
            .find("the animation walk has no array of rows"),
        std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": true, "rows": [0], "frames": []})", kAttack))
                  .find("the animation walk has no array of frames"),
              std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": 1, "rows": [0], "frames": [{"column": 0, "duration": 1}]})",
                                       kAttack))
                  .find("has the loop 1"),
              std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": true, "looks": [[]]})", kAttack))
                  .find("the animation walk has no rows"),
              std::string::npos);
    // Rows and columns outside the grid of 3 x 3 cells.
    EXPECT_NE(
        parse_error(sprites_json(kStand, R"({"loop": true, "rows": [1, 3], "frames": [{"column": 0, "duration": 1}]})",
                                 kAttack))
            .find("the animation walk has the row 3, not a whole number from 0 to 2"),
        std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": -1, "duration": 1})"))
                  .find("a frame of the animation stand has the column -1, not a whole number from 0 to 2"),
              std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": 3, "duration": 1})")).find("has the column 3"), std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": "0", "duration": 1})")).find(R"(has the column "0")"),
              std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": 0, "duration": 0})"))
                  .find("a frame of the animation stand has the duration 0"),
              std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": 0, "duration": 1e-60})")).find("has the duration 1e-60"),
              std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": 0, "duration": 1e39})")).find("has the duration 1e+39"),
              std::string::npos);
    EXPECT_NE(parse_error(stand_json(R"({"column": 0})")).find("a frame of the animation stand has no duration"),
              std::string::npos);
}

TEST(MonsterSpritesTest, AMissingFileGivesThePlaceholderWithAWarning) {
    testing::internal::CaptureStderr();
    const MonsterArt art =
        load_monster_art(std::filesystem::temp_directory_path() / "manifold_MonsterSpritesTest_missing.json");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] Can't read the monster sprites"), std::string::npos) << log;
    EXPECT_NE(log.find("so these monsters are red squares"), std::string::npos) << log;
    ASSERT_EQ(art.images.size(), 1U);
    EXPECT_EQ(art.images[0].width, kMonsterPlaceholderSize);
    EXPECT_EQ(art.sprites, placeholder_monster_sprites(kMonsterPlaceholderSize));
    // The placeholder is as high as the monster's body, whatever it does.
    Monster monster{.position = {1.0f, 2.0f, 3.0f}, .height = 1.6f, .hp = 1, .max_hp = 1};
    monster.walking = true;
    const std::vector<MonsterView> views = monster_views(std::vector<Monster>{monster}, art.sprites, glm::vec3(0.0f));
    ASSERT_EQ(views.size(), 1U);
    EXPECT_EQ(views[0].image, 0U);
    EXPECT_FLOAT_EQ(views[0].pixel_size * static_cast<float>(kMonsterPlaceholderSize), 1.6f);
}

/// The color of the pixels of the cell (`row`, `column`) of the sheets of write_art().
std::vector<std::uint8_t> cell_color(int row, int column) {
    return {static_cast<std::uint8_t>(10 + (row * 3) + column), 100, 200, 255};
}

/// Writes the file of sprites of sprites_json() and its sheet, of `width` x `height` pixels unless it is `missing`,
/// into an empty directory. Each cell of 3 x 3 cells has its color, see cell_color(), as far as the size divides.
///
/// \return The JSON file.
std::filesystem::path write_art(const std::string& name, int width, int height, bool missing = false) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("manifold_MonsterSpritesTest_" + name);
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    if (!missing) {
        std::vector<std::uint8_t> pixels;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const std::vector<std::uint8_t> color = cell_color(y / (height / 3), x / (width / 3));
                pixels.insert(pixels.end(), color.begin(), color.end());
            }
        }
        // stb's fopen() takes the path in the code page on Windows, which is fine for the ASCII names of the tests.
        EXPECT_NE(stbi_write_png((dir / "sheet.png").string().c_str(), width, height, 4, pixels.data(), width * 4), 0);
    }
    std::ofstream(dir / "sprites.json") << sprites_json(kStand, kWalk, kAttack);
    return dir / "sprites.json";
}

TEST(MonsterSpritesTest, ArtCutsThePicturesOfItsCellsOutOfTheSheet) {
    const std::filesystem::path path = write_art("loads", 15, 9);
    testing::internal::CaptureStderr();
    const MonsterArt art = load_monster_art(path);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    EXPECT_EQ(art.sprites, load_monster_sprites(path));
    ASSERT_EQ(art.images.size(), 6U);
    for (std::size_t i = 0; i < art.images.size(); ++i) {
        const Image& image = art.images[i];
        EXPECT_EQ(image.width, 5);
        EXPECT_EQ(image.height, 3);
        // Each picture is all of the color of its cell.
        const SpriteCell& cell = art.sprites.cells.at(i);
        const std::vector<std::uint8_t> color = cell_color(cell.row, cell.column);
        ASSERT_EQ(image.pixels.size(), 5U * 3U * 4U);
        for (std::size_t pixel = 0; pixel < image.pixels.size(); pixel += 4) {
            EXPECT_EQ(std::vector<std::uint8_t>(image.pixels.begin() + static_cast<std::ptrdiff_t>(pixel),
                                                image.pixels.begin() + static_cast<std::ptrdiff_t>(pixel) + 4),
                      color)
                << i << " " << pixel;
        }
    }
    std::filesystem::remove_all(path.parent_path());
}

TEST(MonsterSpritesTest, ArtWithAMissingOrWrongSheetIsThePlaceholder) {
    // The sheet is missing, or its width or height isn't a multiple of 3 cells.
    const std::vector<std::tuple<int, int, bool, std::string>> cases{
        {15, 9, true, "[warning] Can't load "},
        {16, 9, false, "sheet.png is 16x9 pixels, which aren't 3 columns and 3 rows of whole cells"},
        {15, 10, false, "is 15x10 pixels"}};
    for (const auto& [width, height, missing, warning] : cases) {
        const std::filesystem::path path = write_art("unusable", width, height, missing);
        testing::internal::CaptureStderr();
        const MonsterArt art = load_monster_art(path);
        const std::string log = testing::internal::GetCapturedStderr();
        EXPECT_NE(log.find(warning), std::string::npos) << log;
        EXPECT_NE(log.find("so these monsters are red squares"), std::string::npos) << log;
        EXPECT_EQ(art.sprites, placeholder_monster_sprites(kMonsterPlaceholderSize));
        EXPECT_EQ(art.images.size(), 1U);
        std::filesystem::remove_all(path.parent_path());
    }
}

TEST(MonsterSpritesTest, TheLookIsTheOneNearestToWhereTheViewerIs) {
    // A monster that faces +x.
    EXPECT_EQ(monster_look(0.0f, {5.0f, 0.0f}, 8), 0U);  // Seen from the front.
    EXPECT_EQ(monster_look(0.0f, {5.0f, 5.0f}, 8), 1U);
    EXPECT_EQ(monster_look(0.0f, {0.0f, 3.0f}, 8), 2U);   // From its left.
    EXPECT_EQ(monster_look(0.0f, {-2.0f, 0.0f}, 8), 4U);  // From behind.
    EXPECT_EQ(monster_look(0.0f, {0.0f, -3.0f}, 8), 6U);  // From its right.
    EXPECT_EQ(monster_look(0.0f, {5.0f, -5.0f}, 8), 7U);
    // The nearest look: up to 22.5 degrees to either side of it.
    EXPECT_EQ(monster_look(0.0f, {5.0f, 2.0f}, 8), 0U);
    EXPECT_EQ(monster_look(0.0f, {5.0f, -2.0f}, 8), 0U);
    EXPECT_EQ(monster_look(0.0f, {5.0f, 2.2f}, 8), 1U);
    // A monster that faces +y, or -x, is seen from the front from there.
    EXPECT_EQ(monster_look(kPi / 2.0f, {0.0f, 3.0f}, 8), 0U);
    EXPECT_EQ(monster_look(kPi / 2.0f, {3.0f, 0.0f}, 8), 6U);
    EXPECT_EQ(monster_look(kPi, {-3.0f, 0.1f}, 8), 0U);
    EXPECT_EQ(monster_look(kPi, {-3.0f, -0.1f}, 8), 0U);
    EXPECT_EQ(monster_look(-kPi / 2.0f, {0.0f, 3.0f}, 8), 4U);
    // Other numbers of looks, and a viewer on the monster's axis.
    EXPECT_EQ(monster_look(0.0f, {-2.0f, 0.0f}, 1), 0U);
    EXPECT_EQ(monster_look(0.0f, {-2.0f, 0.1f}, 2), 1U);
    EXPECT_EQ(monster_look(0.0f, {0.0f, 3.0f}, 4), 1U);
    EXPECT_EQ(monster_look(1.0f, {0.0f, 0.0f}, 8), 0U);
}

TEST(MonsterSpritesTest, FramesFollowTheirDurations) {
    const std::vector<SpriteFrame> frames{
        {.image = 0, .duration = 0.1f}, {.image = 1, .duration = 0.3f}, {.image = 2, .duration = 0.2f}};
    EXPECT_EQ(animation_frame(frames, 0.0f, true), 0U);
    EXPECT_EQ(animation_frame(frames, 0.09f, true), 0U);
    EXPECT_EQ(animation_frame(frames, 0.11f, true), 1U);
    EXPECT_EQ(animation_frame(frames, 0.39f, true), 1U);
    EXPECT_EQ(animation_frame(frames, 0.41f, true), 2U);
    // A loop starts again, and an animation that is played once stays at its last frame.
    EXPECT_EQ(animation_frame(frames, 0.65f, true), 0U);
    EXPECT_EQ(animation_frame(frames, 6.15f, true), 1U);
    EXPECT_EQ(animation_frame(frames, 0.65f, false), 2U);
    EXPECT_EQ(animation_frame(frames, std::numeric_limits<float>::infinity(), false), 2U);
    EXPECT_EQ(animation_frame(frames, -1.0f, true), 0U);
    EXPECT_EQ(animation_frame({}, 1.0f, true), 0U);
}

TEST(MonsterSpritesTest, AMonsterShowsItsAttackThenItsWalkOrStandFromTheSideThatIsSeen) {
    const std::optional<MonsterSprites> sprites =
        parse_monster_sprites(sprites_json(kStand, kWalk, kAttack), "dir", "test.json");
    ASSERT_TRUE(sprites.has_value());
    const glm::vec3 viewer{0.0f, 0.0f, 1.7f};
    // At +x of the viewer, facing them.
    Monster monster{.position = {4.0f, 0.0f, 0.5f}, .height = 2.0f, .hp = 1, .max_hp = 1};
    monster.facing = kPi;
    const auto view = [&] {
        const std::vector<MonsterView> views = monster_views(std::vector<Monster>{monster}, *sprites, viewer);
        EXPECT_EQ(views.size(), 1U);
        return views.empty() ? MonsterView{} : views.front();
    };
    // Standing: 100 pixels of the picture are as high as its body.
    EXPECT_EQ(view(), (MonsterView{.bottom = monster.position, .pixel_size = 0.02f, .image = 0, .white = false}));
    // Walking, seen from the front and from behind.
    monster.walking = true;
    monster.animation_time = 0.15f;
    EXPECT_EQ(view().image, 2U);
    monster.facing = 0.0f;
    EXPECT_EQ(view().image, 4U);
    monster.animation_time = 0.45f;
    EXPECT_EQ(view().image, 3U);
    // Its attack is shown from its start to its end, whatever else it does, from every side.
    monster.attack_time = 0.0f;
    EXPECT_EQ(view().image, 5U);
    monster.attack_time = 0.25f;
    EXPECT_EQ(view().image, 0U);
    monster.attack_time = 0.45f;
    EXPECT_EQ(view().image, 3U);
    // Hurt, it is white, and dead, it is shown only until the flash ends.
    monster.hit_flash = 0.1f;
    EXPECT_TRUE(view().white);
    monster.hp = 0;
    EXPECT_TRUE(view().white);
    monster.hit_flash = 0.0f;
    EXPECT_TRUE(monster_views(std::vector<Monster>{monster}, *sprites, viewer).empty());
}

TEST(MonsterSpritesTest, AShapeHasAllPixelsButNearlyTransparentOnes) {
    MonsterArt art{.sprites = placeholder_monster_sprites(1), .images = {}};
    art.images.push_back({.width = 2, .height = 2, .pixels = {9, 9, 9, 0, 9, 9, 9, 25, 9, 9, 9, 26, 9, 9, 9, 255}});
    art.images.push_back({.width = 1, .height = 1, .pixels = {9, 9, 9, 255}});  // Of another size, so never drawn.
    const MonsterShape shape = monster_shape(art);
    EXPECT_EQ(shape.sprites, art.sprites);
    EXPECT_EQ(shape.width, 2);
    EXPECT_EQ(shape.height, 2);
    ASSERT_EQ(shape.pictures.size(), 2U);
    EXPECT_EQ(shape.pictures[0], (std::vector<bool>{false, false, true, true}));
    EXPECT_EQ(shape.pictures[1], std::vector<bool>(4, false));
    EXPECT_TRUE(monster_shape({.sprites = art.sprites, .images = {}}).pictures.empty());
}

TEST(MonsterSpritesTest, TheShapeOfThePlaceholderIsASquareAsHighAsTheBody) {
    for (const MonsterShape& shape : {placeholder_monster_shape(), monster_shape(placeholder_monster_art())}) {
        EXPECT_EQ(shape.width, shape.height);
        EXPECT_EQ(shape.height, shape.sprites.body_height);
        ASSERT_EQ(shape.pictures.size(), 1U);
        EXPECT_EQ(std::ranges::count(shape.pictures[0], true), shape.width * shape.height);
    }
}

}  // namespace
}  // namespace manifold
