#include "util/asset_mapping.hpp"

#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "audio/sound.hpp"
#include "data/game_data.hpp"
#include "level/texture_kind.hpp"
#include "render/monster_art.hpp"
#include "render/texture_image.hpp"
#include "util/asset_files.hpp"
#include "util/asset_index.hpp"
#include "util/random.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"

namespace manifold {
namespace {

TEST(AssetMappingTest, KeyNamesAreUniqueAndRoundTrip) {
    std::set<std::string_view> names;
    for (const AssetKey key : kAssetKeys) {
        EXPECT_EQ(parse_asset_key_name(asset_key_name(key)), key);
        EXPECT_TRUE(names.insert(asset_key_name(key)).second) << asset_key_name(key);
    }
    EXPECT_FALSE(parse_asset_key_name("door_open_sounds").has_value());
    EXPECT_FALSE(parse_asset_key_name("UNKNOWN").has_value());
}

TEST(AssetMappingTest, EachTextureKindHasItsFootstepsAndTextures) {
    std::set<AssetKey> keys;
    for (const TextureKind kind : kTextureKinds) {
        const AssetKey footsteps = footstep_sounds_key(kind);
        const AssetKey textures = level_textures_key(kind);
        EXPECT_EQ(asset_key_type(footsteps), AssetType::kSound);
        EXPECT_EQ(asset_key_type(textures), AssetType::kLevelTexture);
        EXPECT_TRUE(keys.insert(footsteps).second);
        EXPECT_TRUE(keys.insert(textures).second);
    }
    EXPECT_EQ(asset_key_name(footstep_sounds_key(TextureKind::kGrass)), "FOOTSTEP_SOUNDS_GRASS");
    EXPECT_EQ(asset_key_name(level_textures_key(TextureKind::kStone)), "LEVEL_TEXTURES_STONE");
    EXPECT_EQ(asset_key_type(AssetKey::kChestOpenSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_type(AssetKey::kItemMoveSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kItemMoveSounds), "ITEM_MOVE_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kUnderwaterSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kUnderwaterSounds), "UNDERWATER_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kSurfacingSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kSurfacingSounds), "SURFACING_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kSplashSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kSplashSounds), "SPLASH_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kStrikeSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kStrikeSounds), "STRIKE_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kPileOpenSounds), AssetType::kSound);
    EXPECT_EQ(asset_key_name(AssetKey::kPileOpenSounds), "PILE_OPEN_SOUNDS");
    EXPECT_EQ(asset_key_type(AssetKey::kAnyPortraits), AssetType::kPortrait);
    EXPECT_EQ(asset_key_type(AssetKey::kItemPileSprites), AssetType::kSprite);
    EXPECT_EQ(asset_key_name(AssetKey::kItemPileSprites), "ITEM_PILE_SPRITES");
}

TEST(AssetMappingTest, ChoiceIsAnIndexOfTheFilesAndReachesEach) {
    AssetCounts counts;
    counts.set(AssetKey::kDoorOpenSounds, 3);
    std::set<AssetIndex> chosen;
    Rng rng(1);
    for (int i = 0; i < 100; ++i) {
        const AssetIndex index = choose_asset(rng, counts, AssetKey::kDoorOpenSounds);
        EXPECT_LT(index, 3U);
        chosen.insert(index);
    }
    EXPECT_EQ(chosen, (std::set<AssetIndex>{0, 1, 2}));
}

TEST(AssetMappingTest, ChoiceWithoutFilesIsZeroAndUsesNoRandomNumbers) {
    Rng rng(5);
    Rng unused(5);
    EXPECT_EQ(choose_asset(rng, AssetCounts{}, AssetKey::kExitSounds), 0U);
    EXPECT_EQ(rng(), unused());
}

/// Parses `json` as a mapping of the directory `/assets`, and returns what was logged in `log`.
AssetMapping parse(std::string_view json, std::string& log) {
    testing::internal::CaptureStderr();
    AssetMapping mapping = AssetMapping::parse(json, "/assets", "test.json");
    log = testing::internal::GetCapturedStderr();
    return mapping;
}

TEST(AssetMappingTest, ParsesPathsAndListsOfPathsRelativeToTheAssets) {
    constexpr const char* kJson = R"({
        "DOOR_OPEN_SOUNDS": ["sounds/a.ogg", "sounds/b.ogg"],
        "CHEST_OPEN_SOUNDS": ["sounds/b.ogg"],
        "EXIT_SOUNDS": "/elsewhere/c.ogg",
        "PORTRAITS_ANY": []
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    const std::span<const std::filesystem::path> door_open = mapping.paths(AssetKey::kDoorOpenSounds);
    EXPECT_EQ(std::vector(door_open.begin(), door_open.end()),
              (std::vector<std::filesystem::path>{"/assets/sounds/a.ogg", "/assets/sounds/b.ogg"}));
    EXPECT_EQ(mapping.path(AssetKey::kChestOpenSounds, 0), std::filesystem::path("/assets/sounds/b.ogg"));
    EXPECT_EQ(mapping.path(AssetKey::kExitSounds, 0), std::filesystem::path("/elsewhere/c.ogg"));
    EXPECT_TRUE(mapping.paths(AssetKey::kAnyPortraits).empty());
    EXPECT_EQ(mapping.counts().of(AssetKey::kDoorOpenSounds), 2U);
    EXPECT_EQ(mapping.counts().of(AssetKey::kExitSounds), 1U);
    EXPECT_EQ(mapping.counts().of(AssetKey::kMalePortraits), 0U);
    // Keys that are missing or empty are named.
    EXPECT_NE(log.find("[warning] Asset mapping test.json has no files for PORTRAITS_ANY"), std::string::npos) << log;
    EXPECT_NE(log.find("[warning] Asset mapping test.json has no files for PORTRAITS_MALE"), std::string::npos) << log;
    EXPECT_EQ(log.find("for DOOR_OPEN_SOUNDS"), std::string::npos) << log;
}

TEST(AssetMappingTest, WrongEntriesKeepThePositionsOfTheOthers) {
    constexpr const char* kJson = R"({
        "DOOR_OPEN_SOUNDS": [1, "b.ogg", null],
        "DOOR_CLOSE_SOUNDS": 5,
        "DOOR_SOUNDS": ["c.ogg"]
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    EXPECT_EQ(mapping.counts().of(AssetKey::kDoorOpenSounds), 3U);
    EXPECT_EQ(mapping.path(AssetKey::kDoorOpenSounds, 0), std::filesystem::path());
    EXPECT_EQ(mapping.path(AssetKey::kDoorOpenSounds, 1), std::filesystem::path("/assets/b.ogg"));
    EXPECT_EQ(mapping.counts().of(AssetKey::kDoorCloseSounds), 0U);
    EXPECT_NE(log.find("DOOR_OPEN_SOUNDS has an entry 1 that is not a path, so asset 0 has no file"), std::string::npos)
        << log;
    EXPECT_NE(log.find("DOOR_OPEN_SOUNDS has an entry null that is not a path, so asset 2 has no file"),
              std::string::npos)
        << log;
    EXPECT_NE(log.find("DOOR_CLOSE_SOUNDS is 5, not a path or an array of paths"), std::string::npos) << log;
    EXPECT_NE(log.find("unknown key DOOR_SOUNDS"), std::string::npos) << log;
}

TEST(AssetMappingTest, ParsesTheIconsOfItems) {
    constexpr const char* kJson = R"({
        "EXIT_SOUNDS": ["a.ogg"],
        "ITEM_ICONS": {"small_ruby": "icons/ruby.png", "large_ruby": "/elsewhere/large.png", "small_opal": 3}
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    EXPECT_EQ(mapping.item_icon("small_ruby"), std::filesystem::path("/assets/icons/ruby.png"));
    EXPECT_EQ(mapping.item_icon("large_ruby"), std::filesystem::path("/elsewhere/large.png"));
    EXPECT_FALSE(mapping.item_icon("small_opal").has_value());
    EXPECT_FALSE(mapping.item_icon("large_opal").has_value());
    EXPECT_EQ(mapping.item_icons().size(), 2U);
    EXPECT_NE(log.find("ITEM_ICONS has an icon 3 for small_opal that is not a path"), std::string::npos) << log;
    EXPECT_EQ(log.find("unknown key"), std::string::npos) << log;

    const AssetMapping wrong = parse(R"({"ITEM_ICONS": ["a.png"]})", log);
    EXPECT_TRUE(wrong.item_icons().empty());
    EXPECT_NE(log.find(R"(ITEM_ICONS is ["a.png"], not an object, so items have no icons)"), std::string::npos) << log;
}

TEST(AssetMappingTest, ParsesTheSoundsOfSpells) {
    constexpr const char* kJson = R"({
        "EXIT_SOUNDS": ["a.ogg"],
        "SPELL_SOUNDS": {"candlelight": "spells/light.ogg", "levitate": "/elsewhere/up.ogg", "fireball": ["a.ogg"]}
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    EXPECT_EQ(mapping.spell_sound("candlelight"), std::filesystem::path("/assets/spells/light.ogg"));
    EXPECT_EQ(mapping.spell_sound("levitate"), std::filesystem::path("/elsewhere/up.ogg"));
    EXPECT_FALSE(mapping.spell_sound("fireball").has_value());
    EXPECT_EQ(mapping.spell_sounds().size(), 2U);
    EXPECT_TRUE(mapping.item_icons().empty());
    EXPECT_NE(log.find(R"(SPELL_SOUNDS has a sound ["a.ogg"] for fireball that is not a path)"), std::string::npos)
        << log;
    EXPECT_EQ(log.find("unknown key"), std::string::npos) << log;

    const AssetMapping wrong = parse(R"({"SPELL_SOUNDS": "a.ogg"})", log);
    EXPECT_TRUE(wrong.spell_sounds().empty());
    EXPECT_NE(log.find(R"(SPELL_SOUNDS is "a.ogg", not an object, so spells have no sounds)"), std::string::npos)
        << log;
}

TEST(AssetMappingTest, ParsesTheSpritesOfMonsters) {
    constexpr const char* kJson = R"({
        "EXIT_SOUNDS": ["a.ogg"],
        "MONSTER_SPRITES": {"skeleton": "monsters/skeleton.json", "zombie": "/elsewhere/zombie.json", "imp": 3}
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    EXPECT_EQ(mapping.monster_sprites("skeleton"), std::filesystem::path("/assets/monsters/skeleton.json"));
    EXPECT_EQ(mapping.monster_sprites("zombie"), std::filesystem::path("/elsewhere/zombie.json"));
    EXPECT_FALSE(mapping.monster_sprites("imp").has_value());
    EXPECT_EQ(mapping.monster_sprites().size(), 2U);
    EXPECT_NE(log.find("MONSTER_SPRITES has a file of animations 3 for imp that is not a path"), std::string::npos)
        << log;
    EXPECT_EQ(log.find("unknown key"), std::string::npos) << log;

    const AssetMapping wrong = parse(R"({"MONSTER_SPRITES": ["a.json"]})", log);
    EXPECT_TRUE(wrong.monster_sprites().empty());
    EXPECT_NE(log.find(R"(MONSTER_SPRITES is ["a.json"], not an object, so monsters have no animations)"),
              std::string::npos)
        << log;
}

TEST(AssetMappingTest, ParsesTheSoundsOfMonstersByType) {
    constexpr const char* kJson = R"({
        "EXIT_SOUNDS": ["a.ogg"],
        "MONSTER_ATTACK_SOUNDS": {"skeleton": ["sword.ogg", "/elsewhere/axe.ogg"], "zombie": "bite.ogg", "imp": 3},
        "MONSTER_HURT_SOUNDS": {"zombie": ["groan.ogg", 4, "moan.ogg"]}
    })";
    std::string log;
    const AssetMapping mapping = parse(kJson, log);
    using Paths = std::vector<std::filesystem::path>;
    const auto sounds = [&](MonsterSoundKind kind, std::string_view type) {
        const std::span<const std::filesystem::path> paths = mapping.monster_sounds(kind, type);
        return Paths(paths.begin(), paths.end());
    };
    EXPECT_EQ(sounds(MonsterSoundKind::kAttack, "skeleton"), (Paths{"/assets/sword.ogg", "/elsewhere/axe.ogg"}));
    EXPECT_EQ(sounds(MonsterSoundKind::kAttack, "zombie"), Paths{"/assets/bite.ogg"});
    EXPECT_TRUE(sounds(MonsterSoundKind::kAttack, "imp").empty());
    EXPECT_EQ(mapping.monster_sounds(MonsterSoundKind::kAttack).size(), 2U);
    // A wrong entry keeps its position, as in the keys of AssetKey.
    EXPECT_EQ(sounds(MonsterSoundKind::kHurt, "zombie"), (Paths{"/assets/groan.ogg", "", "/assets/moan.ogg"}));
    EXPECT_TRUE(sounds(MonsterSoundKind::kHurt, "skeleton").empty());
    EXPECT_NE(log.find("MONSTER_ATTACK_SOUNDS of imp is 3, not a path or an array of paths, so it is ignored"),
              std::string::npos)
        << log;
    EXPECT_NE(log.find("MONSTER_HURT_SOUNDS of zombie has an entry 4 that is not a path, so asset 1 has no file"),
              std::string::npos)
        << log;
    EXPECT_EQ(log.find("unknown key"), std::string::npos) << log;

    const AssetMapping wrong = parse(R"({"MONSTER_HURT_SOUNDS": ["a.ogg"]})", log);
    EXPECT_TRUE(wrong.monster_sounds(MonsterSoundKind::kHurt).empty());
    EXPECT_NE(log.find(R"(MONSTER_HURT_SOUNDS is ["a.ogg"], not an object, so monsters have none)"), std::string::npos)
        << log;
}

TEST(AssetMappingTest, TextThatIsNotAnObjectGivesNoFiles) {
    for (const std::string_view json : {"", "not json", R"(["a.ogg"])"}) {
        std::string log;
        const AssetMapping mapping = parse(json, log);
        EXPECT_EQ(mapping.counts(), AssetCounts{}) << json;
        EXPECT_NE(log.find("[warning] Asset mapping test.json is not"), std::string::npos) << log;
    }
}

TEST(AssetMappingTest, IndexBeyondTheFilesGivesNothingWithAWarning) {
    std::string log;
    const AssetMapping mapping = parse(R"({"EXIT_SOUNDS": ["a.ogg"]})", log);
    testing::internal::CaptureStderr();
    EXPECT_FALSE(mapping.path(AssetKey::kExitSounds, 1).has_value());
    EXPECT_FALSE(mapping.path(AssetKey::kMalePortraits, 0).has_value());
    log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] EXIT_SOUNDS has no asset 1: it has 1"), std::string::npos) << log;
    EXPECT_NE(log.find("[warning] PORTRAITS_MALE has no asset 0: it has 0"), std::string::npos) << log;
}

TEST(AssetMappingTest, MissingFileGivesNoFiles) {
    testing::internal::CaptureStderr();
    const AssetMapping mapping =
        AssetMapping::load(std::filesystem::temp_directory_path() / "manifold_AssetMappingTest_missing");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(mapping.counts(), AssetCounts{});
    EXPECT_NE(log.find("[warning] Can't read the asset mapping, so no assets are used"), std::string::npos) << log;
}

/// Whether `path` is a file of the animations of a monster whose sheet loads and has whole cells. Logs why not.
bool is_usable_monster_sprites(const std::filesystem::path& path) {
    const std::optional<MonsterSprites> sprites = load_monster_sprites(path);
    const MonsterArt art = load_monster_art(path);
    return sprites && art.sprites == *sprites && art.images.size() == sprites->cells.size();
}

/// Whether `path` is a file of the type that `key` needs. Logs why not.
bool is_usable(AssetKey key, const std::filesystem::path& path) {
    switch (asset_key_type(key)) {
        case AssetType::kSound:
            return load_sound(path).has_value();
        case AssetType::kLevelTexture:
            return load_level_texture(path).has_value();
        case AssetType::kPortrait:
        case AssetType::kSprite:
            return load_image(path).has_value();
    }
    return false;
}

TEST(GameAssetMappingTest, EveryKeyHasFilesAndAllCanBeUsed) {
    testing::internal::CaptureStderr();
    const AssetMapping mapping = AssetMapping::load(MANIFOLD_ASSETS_DIR);
    std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    for (const AssetKey key : kAssetKeys) {
        EXPECT_FALSE(mapping.paths(key).empty()) << asset_key_name(key);
        for (const std::filesystem::path& path : mapping.paths(key)) {
            testing::internal::CaptureStderr();
            EXPECT_TRUE(is_usable(key, path)) << asset_key_name(key) << ": " << path;
            log = testing::internal::GetCapturedStderr();
            EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
        }
    }
    EXPECT_FALSE(mapping.item_icons().empty());
    for (const auto& [item, path] : mapping.item_icons()) {
        testing::internal::CaptureStderr();
        EXPECT_TRUE(load_image(path).has_value()) << item << ": " << path;
        log = testing::internal::GetCapturedStderr();
        EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    }
    EXPECT_FALSE(mapping.spell_sounds().empty());
    for (const auto& [spell, path] : mapping.spell_sounds()) {
        testing::internal::CaptureStderr();
        EXPECT_TRUE(load_sound(path).has_value()) << spell << ": " << path;
        log = testing::internal::GetCapturedStderr();
        EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    }
    for (const MonsterSoundKind kind : kMonsterSoundKinds) {
        EXPECT_EQ(mapping.monster_sounds(kind).size(), kMonsterTypeCount) << monster_sounds_key(kind);
        for (const MonsterType type : kMonsterTypes) {
            EXPECT_FALSE(mapping.monster_sounds(kind, monster_type_name(type)).empty())
                << monster_sounds_key(kind) << " " << monster_type_name(type);
            for (const std::filesystem::path& path : mapping.monster_sounds(kind, monster_type_name(type))) {
                testing::internal::CaptureStderr();
                EXPECT_TRUE(load_sound(path).has_value()) << monster_type_name(type) << ": " << path;
                log = testing::internal::GetCapturedStderr();
                EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
            }
        }
    }
    EXPECT_EQ(mapping.monster_sprites().size(), kMonsterTypeCount);
    for (const MonsterType type : kMonsterTypes) {
        const std::optional<std::filesystem::path> path = mapping.monster_sprites(monster_type_name(type));
        ASSERT_TRUE(path.has_value()) << monster_type_name(type);
        testing::internal::CaptureStderr();
        EXPECT_TRUE(is_usable_monster_sprites(*path)) << monster_type_name(type) << ": " << *path;
        log = testing::internal::GetCapturedStderr();
        EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    }
    // The sprites of each type are drawn at the 64 pixels per metre of the walls, with the heights of the types in the
    // data files and in code.
    testing::internal::CaptureStderr();
    const MonsterConfig shipped = load_game_data(MANIFOLD_DATA_DIR).game.monsters;
    testing::internal::GetCapturedStderr();
    for (const MonsterType type : kMonsterTypes) {
        const std::optional<std::filesystem::path> path = mapping.monster_sprites(monster_type_name(type));
        ASSERT_TRUE(path.has_value());
        const std::optional<MonsterSprites> sprites = load_monster_sprites(*path);
        ASSERT_TRUE(sprites.has_value());
        const auto body_height = static_cast<float>(sprites->body_height);
        EXPECT_NEAR(body_height / shipped.stats(type).height, 64.0f, 1.0f) << monster_type_name(type);
        EXPECT_NEAR(body_height / MonsterConfig{}.stats(type).height, 64.0f, 1.0f) << monster_type_name(type);
    }
    testing::internal::CaptureStderr();
    load_monster_arts(mapping);
    log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
}

TEST(GameAssetMappingTest, EverySoundAndImageOfTheAssetsIsMapped) {
    testing::internal::CaptureStderr();
    const AssetMapping mapping = AssetMapping::load(MANIFOLD_ASSETS_DIR);
    testing::internal::GetCapturedStderr();
    std::set<std::filesystem::path> mapped;
    for (const AssetKey key : kAssetKeys) {
        for (const std::filesystem::path& path : mapping.paths(key)) {
            mapped.insert(path.lexically_normal());
        }
    }
    for (const auto& [item, path] : mapping.item_icons()) {
        mapped.insert(path.lexically_normal());
    }
    for (const auto& [spell, path] : mapping.spell_sounds()) {
        mapped.insert(path.lexically_normal());
    }
    for (const MonsterSoundKind kind : kMonsterSoundKinds) {
        for (const auto& [type, paths] : mapping.monster_sounds(kind)) {
            for (const std::filesystem::path& path : paths) {
                mapped.insert(path.lexically_normal());
            }
        }
    }
    // The sheets of the sprites of monsters are mapped by their file of animations.
    for (const auto& [type, path] : mapping.monster_sprites()) {
        const std::optional<MonsterSprites> sprites = load_monster_sprites(path);
        ASSERT_TRUE(sprites.has_value()) << path;
        mapped.insert(sprites->sheet.lexically_normal());
    }
    for (const std::string_view extension : {".ogg", ".png"}) {
        for (const std::filesystem::path& path : find_asset_files(MANIFOLD_ASSETS_DIR, extension)) {
            EXPECT_TRUE(mapped.contains(path.lexically_normal())) << path << " is in no key of the asset mapping";
        }
    }
}

}  // namespace
}  // namespace manifold
