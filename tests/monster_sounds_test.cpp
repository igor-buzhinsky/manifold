#include "audio/monster_sounds.hpp"

#include <cstdint>
#include <string>

#include <gtest/gtest.h>

#include "audio/sound.hpp"
#include "util/asset_mapping.hpp"
#include "world/monster.hpp"

namespace manifold {
namespace {

/// Loads the monster sounds of `json`, a mapping of the game's assets, and returns what was logged in `log`.
MonsterSounds load(const std::string& json, std::string& log) {
    testing::internal::CaptureStderr();
    const AssetMapping mapping = AssetMapping::parse(json, MANIFOLD_ASSETS_DIR, "test.json");
    MonsterSounds sounds(mapping);
    log = testing::internal::GetCapturedStderr();
    return sounds;
}

TEST(MonsterSoundsTest, EachTypeHasItsOwnSoundsOfEachKind) {
    std::string log;
    MonsterSounds sounds = load(R"({
        "MONSTER_ATTACK_SOUNDS": {
            "skeleton": "sounds/door_open/kenney-rpg-audio/doorOpen_1.ogg",
            "zombie": [
                "sounds/door_close/kenney-rpg-audio/doorClose_1.ogg",
                "sounds/door_close/kenney-rpg-audio/doorClose_2.ogg"
            ]
        },
        "MONSTER_HURT_SOUNDS": {
            "skeleton": "sounds/door_open/kenney-rpg-audio/doorOpen_2.ogg",
            "zombie": "sounds/door_close/kenney-rpg-audio/doorClose_3.ogg"
        }
    })",
                                log);
    EXPECT_NE(log.find("[info] 1 of 1 MONSTER_ATTACK_SOUNDS of skeleton loaded"), std::string::npos) << log;
    EXPECT_NE(log.find("[info] 2 of 2 MONSTER_ATTACK_SOUNDS of zombie loaded"), std::string::npos) << log;
    EXPECT_NE(log.find("[info] 1 of 1 MONSTER_HURT_SOUNDS of zombie loaded"), std::string::npos) << log;
    EXPECT_EQ(log.find("Monsters of type"), std::string::npos) << log;
    EXPECT_EQ(sounds.sounds(MonsterSoundKind::kAttack, MonsterType::kZombie).size(), 2U);

    const Sound* skeleton_attack = sounds.pick(MonsterSoundKind::kAttack, MonsterType::kSkeleton, 0);
    const Sound* skeleton_hurt = sounds.pick(MonsterSoundKind::kHurt, MonsterType::kSkeleton, 0);
    const Sound* zombie_hurt = sounds.pick(MonsterSoundKind::kHurt, MonsterType::kZombie, 0);
    ASSERT_NE(skeleton_attack, nullptr);
    ASSERT_NE(skeleton_hurt, nullptr);
    ASSERT_NE(zombie_hurt, nullptr);
    EXPECT_EQ(skeleton_attack, sounds.sounds(MonsterSoundKind::kAttack, MonsterType::kSkeleton).get(0));
    EXPECT_EQ(skeleton_hurt, sounds.sounds(MonsterSoundKind::kHurt, MonsterType::kSkeleton).get(0));
    EXPECT_EQ(zombie_hurt, sounds.sounds(MonsterSoundKind::kHurt, MonsterType::kZombie).get(0));
    EXPECT_NE(skeleton_attack->samples, skeleton_hurt->samples);
    EXPECT_NE(skeleton_hurt->samples, zombie_hurt->samples);
}

TEST(MonsterSoundsTest, TwoPicksInARowOfAKindAndTypeDiffer) {
    std::string log;
    MonsterSounds sounds = load(R"({
        "MONSTER_ATTACK_SOUNDS": {
            "skeleton": "sounds/door_open/kenney-rpg-audio/doorOpen_1.ogg",
            "zombie": [
                "sounds/door_close/kenney-rpg-audio/doorClose_1.ogg",
                "sounds/door_close/kenney-rpg-audio/doorClose_2.ogg",
                "sounds/door_close/kenney-rpg-audio/doorClose_3.ogg"
            ]
        }
    })",
                                log);
    const Sound* previous = sounds.pick(MonsterSoundKind::kAttack, MonsterType::kZombie, 0);
    for (std::uint64_t random = 0; random < 20; ++random) {
        // A pick of another type in between doesn't count.
        EXPECT_NE(sounds.pick(MonsterSoundKind::kAttack, MonsterType::kSkeleton, random), nullptr);
        const Sound* sound = sounds.pick(MonsterSoundKind::kAttack, MonsterType::kZombie, random);
        ASSERT_NE(sound, nullptr);
        EXPECT_NE(sound, previous) << random;
        previous = sound;
    }
}

TEST(MonsterSoundsTest, TypeWithoutSoundsHasNoneAfterAWarning) {
    std::string log;
    MonsterSounds sounds = load(R"({
        "MONSTER_ATTACK_SOUNDS": {"skeleton": "sounds/door_open/kenney-rpg-audio/doorOpen_1.ogg",
                                  "imp": "sounds/door_open/kenney-rpg-audio/doorOpen_2.ogg"},
        "MONSTER_HURT_SOUNDS": {"zombie": "sounds/missing.ogg"}
    })",
                                log);
    EXPECT_EQ(sounds.pick(MonsterSoundKind::kAttack, MonsterType::kZombie, 0), nullptr);
    EXPECT_EQ(sounds.pick(MonsterSoundKind::kHurt, MonsterType::kSkeleton, 0), nullptr);
    EXPECT_EQ(sounds.pick(MonsterSoundKind::kHurt, MonsterType::kZombie, 0), nullptr);
    EXPECT_NE(log.find("[warning] Monsters of type zombie have no sounds in MONSTER_ATTACK_SOUNDS"), std::string::npos)
        << log;
    EXPECT_NE(log.find("[warning] Monsters of type skeleton have no sounds in MONSTER_HURT_SOUNDS"), std::string::npos)
        << log;
    EXPECT_NE(log.find("[warning] MONSTER_ATTACK_SOUNDS has sounds for imp, which is no type of monsters"),
              std::string::npos)
        << log;
    EXPECT_NE(log.find("missing.ogg"), std::string::npos) << log;
    EXPECT_NE(log.find("[info] 0 of 1 MONSTER_HURT_SOUNDS of zombie loaded"), std::string::npos) << log;
}

TEST(GameMonsterSoundsTest, EveryTypeOfTheGameHasSoundsOfEachKind) {
    testing::internal::CaptureStderr();
    const AssetMapping mapping = AssetMapping::load(MANIFOLD_ASSETS_DIR);
    MonsterSounds sounds(mapping);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    for (const MonsterSoundKind kind : kMonsterSoundKinds) {
        for (const MonsterType type : kMonsterTypes) {
            EXPECT_NE(sounds.pick(kind, type, 0), nullptr)
                << monster_sounds_key(kind) << " " << monster_type_name(type);
        }
    }
    // Skeletons and zombies sound different.
    EXPECT_NE(sounds.sounds(MonsterSoundKind::kHurt, MonsterType::kSkeleton).get(0)->samples,
              sounds.sounds(MonsterSoundKind::kHurt, MonsterType::kZombie).get(0)->samples);
}

}  // namespace
}  // namespace manifold
