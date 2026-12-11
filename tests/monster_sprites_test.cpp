#include "world/monster_sprites.hpp"

#include <filesystem>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "render/monster_art.hpp"
#include "render/texture_image.hpp"
#include "world/monster.hpp"

namespace manifold {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;

/// The text of a file of sprites whose animations are `stand`, `walk` and `attack`.
std::string sprites_json(const std::string& stand, const std::string& walk, const std::string& attack) {
    return R"({"body_height": 100, "animations": {"stand": )" + stand + R"(, "walk": )" + walk + R"(, "attack": )" +
           attack + "}}";
}

const std::string kStand = R"({"loop": true, "looks": [[{"sprite": "stand.png", "duration": 0.5}]]})";
const std::string kWalk =
    R"({"loop": true, "looks": [[{"sprite": "front_1.png", "duration": 0.1}, {"sprite": "front_2.png", "duration": 0.3}],
                                 [{"sprite": "back_1.png", "duration": 0.1}, {"sprite": "back_2.png", "duration": 0.3}]]})";
const std::string kAttack =
    R"({"loop": false, "looks": [[{"sprite": "hit.png", "duration": 0.2}, {"sprite": "stand.png", "duration": 0.2}]]})";

/// The log of parsing `json`, which must fail.
std::string parse_error(const std::string& json) {
    testing::internal::CaptureStderr();
    const std::optional<MonsterSprites> sprites = parse_monster_sprites(json, "dir", "test.json");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_FALSE(sprites.has_value()) << json;
    return log;
}

TEST(MonsterSpritesTest, ParsesAnimationsAndListsEachFileOnce) {
    const std::optional<MonsterSprites> sprites =
        parse_monster_sprites(sprites_json(kStand, kWalk, kAttack), "dir", "test.json");
    ASSERT_TRUE(sprites.has_value());
    EXPECT_EQ(sprites->body_height, 100);
    const std::filesystem::path dir = "dir";
    EXPECT_EQ(sprites->files,
              (std::vector<std::filesystem::path>{dir / "stand.png", dir / "front_1.png", dir / "front_2.png",
                                                  dir / "back_1.png", dir / "back_2.png", dir / "hit.png"}));
    EXPECT_TRUE(sprites->stand.loop);
    EXPECT_EQ(sprites->stand.looks, (std::vector<std::vector<SpriteFrame>>{{{.image = 0, .duration = 0.5f}}}));
    ASSERT_EQ(sprites->walk.looks.size(), 2U);
    EXPECT_EQ(sprites->walk.looks[1],
              (std::vector<SpriteFrame>{{.image = 3, .duration = 0.1f}, {.image = 4, .duration = 0.3f}}));
    EXPECT_FLOAT_EQ(sprites->walk.duration(), 0.4f);
    EXPECT_FALSE(sprites->attack.loop);
    // The attack ends with the picture of the stand, which is the same file.
    EXPECT_EQ(sprites->attack.looks[0],
              (std::vector<SpriteFrame>{{.image = 5, .duration = 0.2f}, {.image = 0, .duration = 0.2f}}));
}

TEST(MonsterSpritesTest, WrongFilesGiveNothingWithAWarning) {
    EXPECT_NE(parse_error("{").find("[warning] Monster sprites test.json are not valid JSON"), std::string::npos);
    EXPECT_NE(parse_error("[]").find("the file is [], not an object"), std::string::npos);
    EXPECT_NE(parse_error(R"({"body_height": 100})").find("the file has no animations"), std::string::npos);
    EXPECT_NE(parse_error(R"({"body_height": 0, "animations": {}})").find("body_height is 0"), std::string::npos);
    EXPECT_NE(parse_error(R"({"body_height": 1, "animations": {}, "x": 1})").find("the file has an unknown field x"),
              std::string::npos);
    EXPECT_NE(
        parse_error(R"({"body_height": 1, "animations": {"stand": 1, "walk": 1}})").find("animations has no attack"),
        std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": true, "looks": []})", kAttack))
                  .find("the animation walk has no array of looks"),
              std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": true, "looks": [[]]})", kAttack))
                  .find("the animation walk has a look that isn't an array of frames"),
              std::string::npos);
    EXPECT_NE(parse_error(sprites_json(kStand, R"({"loop": 1, "looks": [[]]})", kAttack)).find("has the loop 1"),
              std::string::npos);
    EXPECT_NE(
        parse_error(sprites_json(R"({"loop": true, "looks": [[{"sprite": "a.png", "duration": 0}]]})", kWalk, kAttack))
            .find("a frame of the animation stand has the duration 0"),
        std::string::npos);
    EXPECT_NE(parse_error(sprites_json(R"({"loop": true, "looks": [[{"sprite": 5, "duration": 1}]]})", kWalk, kAttack))
                  .find("has the sprite 5, not a path"),
              std::string::npos);
    EXPECT_NE(parse_error(sprites_json(R"({"loop": true, "looks": [[{"sprite": "a.png"}]]})", kWalk, kAttack))
                  .find("a frame of the animation stand has no duration"),
              std::string::npos);
}

TEST(MonsterSpritesTest, AMissingFileGivesThePlaceholderWithAWarning) {
    testing::internal::CaptureStderr();
    const MonsterArt art =
        load_monster_art(std::filesystem::temp_directory_path() / "manifold_MonsterSpritesTest_missing.json");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] Can't read the monster sprites"), std::string::npos) << log;
    EXPECT_NE(log.find("so monsters are red squares"), std::string::npos) << log;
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

}  // namespace
}  // namespace manifold
