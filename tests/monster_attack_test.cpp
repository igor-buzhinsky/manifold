#include "party/monster_attack.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "game.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/level.hpp"
#include "nav/monsters.hpp"
#include "party/party.hpp"
#include "save/saved_game.hpp"
#include "util/message_queue.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

constexpr float kFrame = 0.02f;

/// A party of three unhurt characters with 100 hit points.
std::vector<Character> full_party() {
    return std::vector<Character>(3, Character{.portrait = std::nullopt, .hp = 100, .max_hp = 100});
}

TEST(MonsterAttackTest, HurtsARandomLivingCharacterByADamageInRange) {
    const MonsterStats config = MonsterConfig{}.stats(MonsterType::kSkeleton);
    std::vector<Character> party = full_party();
    party[1].hp = 0;
    Rng rng(7);
    std::set<std::size_t> hurt;
    std::set<int> damages;
    for (int attack = 0; attack < 200; ++attack) {
        const std::vector<Character> before = party;
        const std::optional<MonsterHit> hit = apply_monster_attack(party, {}, config, rng);
        ASSERT_TRUE(hit.has_value());
        ASSERT_NE(hit->character, 1U);
        ASSERT_GE(hit->damage, config.min_damage);
        ASSERT_LE(hit->damage, config.max_damage);
        for (std::size_t i = 0; i < party.size(); ++i) {
            const int lost = i == hit->character ? hit->damage : 0;
            ASSERT_EQ(party[i].hp, before[i].hp - lost) << attack;
        }
        hurt.insert(hit->character);
        damages.insert(hit->damage);
        party[0].hp = 100;
        party[2].hp = 100;
    }
    EXPECT_EQ(hurt, (std::set<std::size_t>{0, 2}));
    EXPECT_EQ(damages, (std::set<int>{5, 6, 7, 8, 9, 10}));
}

TEST(MonsterAttackTest, AnAttackThatKillsStopsAtZeroAndReportsItsFullDamage) {
    const MonsterStats config{.min_damage = 5, .max_damage = 5};
    std::vector<Character> party = {Character{.portrait = std::nullopt, .hp = 2, .max_hp = 100}};
    Rng rng(1);
    EXPECT_EQ(apply_monster_attack(party, {}, config, rng), (MonsterHit{.character = 0, .damage = 5}));
    EXPECT_EQ(party[0].hp, 0);
}

TEST(MonsterAttackTest, ADeadPartyIsntAttacked) {
    std::vector<Character> party = full_party();
    for (Character& character : party) {
        character.hp = 0;
    }
    Rng rng(1);
    const Rng before = rng;
    EXPECT_FALSE(apply_monster_attack(party, {}, MonsterStats{}, rng).has_value());
    EXPECT_EQ(rng, before);
}

/// The player's body, standing at `feet`.
VerticalCylinder player_at(const glm::vec3& feet) { return {.base = feet, .radius = 0.6f, .height = 1.8f}; }

/// A monster's body, standing at `feet`.
VerticalCylinder monster_at(const glm::vec3& feet) { return {.base = feet, .radius = 0.4f, .height = 1.6f}; }

TEST(MonsterAttackTest, AMonsterReachesAPlayerWithinTheGapAtTheirHeight) {
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    // The axes 1 m apart when the bodies touch.
    EXPECT_TRUE(within_attack_reach(monster_at({1.0f, 0.0f, 0.0f}), player, 0.1f));
    EXPECT_TRUE(within_attack_reach(monster_at({0.0f, 1.09f, 0.0f}), player, 0.1f));
    EXPECT_FALSE(within_attack_reach(monster_at({0.0f, 1.11f, 0.0f}), player, 0.1f));
    EXPECT_TRUE(within_attack_reach(monster_at({0.5f, 0.0f, 0.0f}), player, 0.0f));
    // Heights that overlap, also partly.
    EXPECT_TRUE(within_attack_reach(monster_at({1.0f, 0.0f, 1.7f}), player, 0.1f));
    EXPECT_TRUE(within_attack_reach(monster_at({1.0f, 0.0f, -1.5f}), player, 0.1f));
    // A player on the monster's head, above it or below it.
    EXPECT_FALSE(within_attack_reach(monster_at({0.5f, 0.0f, -1.6f}), player, 0.1f));
    EXPECT_FALSE(within_attack_reach(monster_at({1.0f, 0.0f, -2.0f}), player, 0.1f));
    EXPECT_FALSE(within_attack_reach(monster_at({1.0f, 0.0f, 1.8f}), player, 0.1f));
}

World empty_world() {
    return World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 10.0f});
}

TEST(MonsterAttackTest, AZombieHurtsLessThanASkeleton) {
    const MonsterConfig config;
    const MonsterStats& skeleton = config.stats(MonsterType::kSkeleton);
    const MonsterStats& zombie = config.stats(MonsterType::kZombie);
    EXPECT_EQ(zombie.min_damage, skeleton.min_damage);
    EXPECT_LT(zombie.max_damage, skeleton.max_damage);
    EXPECT_GT(zombie.attack_interval, skeleton.attack_interval);
    std::vector<Character> party = full_party();
    Rng rng(3);
    std::set<int> damages;
    for (int attack = 0; attack < 200; ++attack) {
        const std::optional<MonsterHit> hit = apply_monster_attack(party, {}, zombie, rng);
        ASSERT_TRUE(hit.has_value());
        damages.insert(hit->damage);
        party = full_party();
    }
    EXPECT_EQ(damages, (std::set<int>{5, 6, 7, 8}));
}

TEST(MonsterAttackTest, AMonsterAttacksAtOnceAndThenOncePerInterval) {
    const MonsterConfig config;
    Monsters monsters(empty_world(), config,
                      std::vector<MonsterSpawn>{{.position = {1.05f, 0.0f, 0.0f}, .awake = true}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    const float interval = config.stats(MonsterType::kSkeleton).attack_interval;
    EXPECT_EQ(monsters.attack(kFrame, player), std::vector<std::size_t>{0});
    EXPECT_FLOAT_EQ(monsters.monsters()[0].attack_cooldown, interval);
    // It turns to the player, at -x of it, and the animation of its attack starts, and goes on with the time.
    EXPECT_FLOAT_EQ(monsters.monsters()[0].facing, std::numbers::pi_v<float>);
    EXPECT_EQ(monsters.monsters()[0].attack_time, 0.0f);
    monsters.animate(0.25f, player);
    EXPECT_FLOAT_EQ(monsters.monsters()[0].attack_time, 0.25f);
    const int frames = static_cast<int>(std::lround(interval / kFrame));
    for (int frame = 1; frame < frames; ++frame) {
        ASSERT_TRUE(monsters.attack(kFrame, player).empty()) << frame;
    }
    // A little more than an interval later, to allow for rounding.
    EXPECT_EQ(monsters.attack(kFrame * 1.01f, player), std::vector<std::size_t>{0});
    // Out of reach, the time passes, and the monster attacks as soon as it reaches the player again.
    const VerticalCylinder away = player_at({-1.0f, 0.0f, 0.0f});
    EXPECT_TRUE(monsters.attack(interval, away).empty());
    EXPECT_EQ(monsters.monsters()[0].attack_cooldown, 0.0f);
    EXPECT_EQ(monsters.attack(kFrame, player), std::vector<std::size_t>{0});
}

TEST(MonsterAttackTest, ADeadMonsterDoesntAttack) {
    Monsters monsters(empty_world(), MonsterConfig{},
                      std::vector<MonsterSpawn>{{.position = {1.05f, 0.0f, 0.0f}, .awake = true}});
    monsters.place(0, {.position = {1.05f, 0.0f, 0.0f}, .hp = 0, .facing = 0.0f});
    EXPECT_TRUE(monsters.attack(kFrame, player_at({0.0f, 0.0f, 0.0f})).empty());
}

/// An empty level of 20 x 20 m with the player at the origin facing +x, and a monster of type `type` at `monster`.
Level open_level(const glm::vec3& monster, MonsterType type = MonsterType::kSkeleton) {
    return {.layout = LayoutKind::kDebug,
            .world = World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 5.0f}),
            .player_start = {0.0f, 0.0f, 0.0f},
            .player_yaw = 0.0f,
            .info = "An empty level with a monster",
            .monsters = {{.type = type, .position = monster}}};
}

/// The hit points of all characters of `game` together.
int party_hp(const Game& game) {
    int hp = 0;
    for (const Character& character : game.party()) {
        hp += character.hp;
    }
    return hp;
}

TEST(GameMonsterAttackTest, AMonsterThatComesUpToThePlayerHurtsThePartyOncePerInterval) {
    const GameConfig config;
    for (const MonsterType type : kMonsterTypes) {
        SCOPED_TRACE(monster_type_name(type));
        const MonsterStats& stats = config.monsters.stats(type);
        Game game(config, open_level({3.0f, 0.0f, 0.0f}, type));
        const int start_hp = party_hp(game);
        std::vector<MonsterAttack> attacks;
        std::vector<std::size_t> listed;
        for (int frame = 0; frame < 500; ++frame) {
            game.update({}, kFrame);
            const std::optional<MonsterAttack>& attack = game.last_monster_attack();
            if (attack && (attacks.empty() || attack->time != attacks.back().time)) {
                attacks.push_back(*attack);
            }
            std::ranges::copy(game.take_monster_attacks(), std::back_inserter(listed));
        }
        EXPECT_EQ(listed, std::vector<std::size_t>(attacks.size(), 0));
        // The monster walks up within about 2 s, and then attacks every 2 s (a skeleton) or 2.5 s (a zombie) until the
        // end, at 10 s.
        ASSERT_GE(attacks.size(), 4U);
        ASSERT_LE(attacks.size(), 5U);
        int damage = 0;
        for (std::size_t i = 0; i < attacks.size(); ++i) {
            EXPECT_EQ(attacks[i].monster, 0U);
            EXPECT_GE(attacks[i].hit.damage, stats.min_damage);
            EXPECT_LE(attacks[i].hit.damage, stats.max_damage);
            damage += attacks[i].hit.damage;
            if (i > 0) {
                EXPECT_GE(attacks[i].time - attacks[i - 1].time, stats.attack_interval - 1e-3);
                EXPECT_LE(attacks[i].time - attacks[i - 1].time, stats.attack_interval + kFrame + 1e-3);
            }
        }
        EXPECT_EQ(party_hp(game), start_hp - damage);
    }
}

TEST(GameMonsterAttackTest, AMessageTellsWhomAMonsterKilled) {
    Game game(GameConfig{}, open_level({1.05f, 0.0f, 0.0f}));
    for (std::size_t i = 0; i < game.party().size(); ++i) {
        game.set_hp(i, 1);
    }
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    ASSERT_EQ(game.messages().size(), 1U);
    const MessageKey& key = game.messages()[0].key;
    EXPECT_EQ(key.kind, MessageKind::kCharacterDied);
    EXPECT_TRUE(game.party()[key.character].dead());
}

TEST(GameMonsterAttackTest, MonstersDontAttackANoclipPlayerNorADeadParty) {
    Game noclip(GameConfig{}, open_level({1.05f, 0.0f, 0.0f}));
    noclip.set_noclip(true);
    Game dead(GameConfig{}, open_level({1.05f, 0.0f, 0.0f}));
    for (std::size_t i = 0; i < dead.party().size(); ++i) {
        dead.set_hp(i, 0);
    }
    for (int frame = 0; frame < 100; ++frame) {
        noclip.update({}, kFrame);
        dead.update({}, kFrame);
    }
    EXPECT_FALSE(noclip.last_monster_attack().has_value());
    EXPECT_FALSE(dead.last_monster_attack().has_value());
    EXPECT_TRUE(noclip.take_monster_attacks().empty());
    EXPECT_TRUE(dead.take_monster_attacks().empty());
    EXPECT_EQ(party_hp(noclip), 300);
}

TEST(GameMonsterAttackTest, TheTimeBetweenAttacksDoesntPassWithNoclip) {
    Game game(GameConfig{}, open_level({1.05f, 0.0f, 0.0f}));
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    const float cooldown = game.monsters()[0].attack_cooldown;
    game.set_noclip(true);
    for (int frame = 0; frame < 50; ++frame) {
        game.update({}, kFrame);
    }
    EXPECT_EQ(game.monsters()[0].attack_cooldown, cooldown);
}

TEST(GameMonsterAttackTest, ASaveKeepsTheTimeUntilTheNextAttack) {
    // A debug level, which load() generates again from its seed, with a monster on an empty floor.
    GameConfig config;
    config.level.debug.obstacle_count = 0;
    config.level.debug.ramp_count = 0;
    config.level.debug.monster_counts = {1, 0};
    Game game(config, 1, LayoutKind::kDebug);
    ASSERT_EQ(game.monsters().size(), 1U);
    game.teleport(game.monsters()[0].position - glm::vec3(1.05f, 0.0f, 0.0f));
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    const float cooldown = game.monsters()[0].attack_cooldown;
    ASSERT_GT(cooldown, 1.0f);
    const SavedGame save = game.progress_save();
    Game loaded(config, 2, LayoutKind::kDebug);
    loaded.load(save);
    EXPECT_EQ(loaded.monsters()[0].attack_cooldown, cooldown);
    EXPECT_FALSE(loaded.last_monster_attack().has_value());
}

TEST(GameMonsterAttackTest, AttacksAreDrawnFromTheSeed) {
    // Three monsters around the player, so that each game draws many attacks.
    const auto make_game = [](std::uint64_t seed) {
        Level level = open_level({1.05f, 0.0f, 0.0f});
        level.monsters.push_back({.position = {-1.05f, 0.0f, 0.0f}});
        level.monsters.push_back({.position = {0.0f, 1.05f, 0.0f}});
        return std::make_unique<Game>(GameConfig{}, std::move(level), seed);
    };
    const std::unique_ptr<Game> first = make_game(5);
    const std::unique_ptr<Game> same = make_game(5);
    const std::unique_ptr<Game> other = make_game(6);
    for (int frame = 0; frame < 500; ++frame) {
        first->update({}, kFrame);
        same->update({}, kFrame);
        other->update({}, kFrame);
    }
    ASSERT_TRUE(first->last_monster_attack().has_value());
    EXPECT_TRUE(std::ranges::equal(first->party(), same->party()));
    EXPECT_FALSE(std::ranges::equal(first->party(), other->party()));
}

TEST(MonsterAttackTest, ArmorTakesAPartOfTheDamageOfTheCharacterWhoWearsIt) {
    const MonsterStats config{.min_damage = 6, .max_damage = 6};
    // The first character wears armor, the second none, and the third has no defense listed.
    const std::vector<Defense> defenses{{.armor_class = 4}, {}};
    std::vector<Character> party = full_party();
    Rng rng(13);
    std::vector<std::set<int>> damages(party.size());
    for (int attack = 0; attack < 400; ++attack) {
        const std::optional<MonsterHit> hit = apply_monster_attack(party, defenses, config, rng);
        ASSERT_TRUE(hit.has_value());
        ASSERT_EQ(party[hit->character].hp, 100 - hit->damage);
        damages[hit->character].insert(hit->damage);
        party = full_party();
    }
    EXPECT_EQ(damages[0], (std::set<int>{2, 3, 4, 5, 6}));
    EXPECT_EQ(damages[1], (std::set<int>{6}));
    EXPECT_EQ(damages[2], (std::set<int>{6}));
}

TEST(MonsterAttackTest, AnAttackThatTheArmorStopsIsStillAHit) {
    const MonsterStats config{.min_damage = 1, .max_damage = 1};
    const std::vector<Defense> defenses{{.armor_class = 1}};
    std::vector<Character> party = {Character{.portrait = std::nullopt, .hp = 100, .max_hp = 100}};
    Rng rng(4);
    std::set<int> damages;
    for (int attack = 0; attack < 100; ++attack) {
        const std::optional<MonsterHit> hit = apply_monster_attack(party, defenses, config, rng);
        ASSERT_TRUE(hit.has_value());
        damages.insert(hit->damage);
    }
    EXPECT_EQ(damages, (std::set<int>{0, 1}));
}

TEST(GameMonsterAttackTest, EquippedArmorReducesTheDamageOfAttacks) {
    GameConfig config;
    // An armor that stops nearly every attack of a skeleton.
    config.level.items = ItemCatalog({{.key = "mail",
                                       .name = "Mail",
                                       .value = 1,
                                       .weight = 1,
                                       .chance = 0.0,
                                       .slot = EquipmentSlot::kChest,
                                       .armor_class = 1000}});
    const auto damage_after = [&config](bool armored) {
        Game game(config, open_level({1.05f, 0.0f, 0.0f}), 5);
        for (std::size_t i = 0; i < game.party().size(); ++i) {
            EXPECT_EQ(game.defense(i), Defense{});
            game.character_inventory(i).add(0);
            // Carried armor doesn't protect, only equipped armor does.
            EXPECT_EQ(game.defense(i), Defense{});
            game.character_inventory(i).set_equipped(0, armored);
            EXPECT_EQ(game.defense(i), Defense{.armor_class = armored ? 1000 : 0});
        }
        EXPECT_EQ(game.party_defenses(), std::vector<Defense>(game.party().size(), game.defense(0)));
        const int start_hp = party_hp(game);
        std::size_t attacks = 0;
        for (int frame = 0; frame < 1000; ++frame) {
            game.update({}, kFrame);
            attacks += game.take_monster_attacks().size();
        }
        // The attacks are told also when the armor stops them.
        EXPECT_GE(attacks, 9U);
        return start_hp - party_hp(game);
    };
    const int unarmored = damage_after(false);
    const int armored = damage_after(true);
    EXPECT_GE(unarmored, 9 * config.monsters.stats(MonsterType::kSkeleton).min_damage);
    EXPECT_LT(armored, unarmored / 5);
}

/// A catalog with one item, an armor for the chest with `armor_class`.
ItemCatalog armor_catalog(int armor_class) {
    return ItemCatalog({{.key = "mail",
                         .name = "Mail",
                         .value = 1,
                         .weight = 1,
                         .chance = 0.0,
                         .slot = EquipmentSlot::kChest,
                         .armor_class = armor_class}});
}

/// Gives each character of `game` the armor of armor_catalog(), equipped.
void equip_armor(Game& game) {
    for (std::size_t i = 0; i < game.party().size(); ++i) {
        game.character_inventory(i).add(0);
        game.character_inventory(i).set_equipped(0, true);
    }
}

TEST(GameMonsterAttackTest, AnAttackThatTheArmorStopsSoundsButIsntKeptAsTheLastOne) {
    GameConfig config;
    config.level.items = armor_catalog(1000);
    Game game(config, open_level({1.05f, 0.0f, 0.0f}), 5);
    // The first attack hurts.
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    const MonsterAttack first = *game.last_monster_attack();
    EXPECT_GT(first.hit.damage, 0);
    EXPECT_EQ(game.take_monster_attacks().size(), 1U);
    const int hp = party_hp(game);
    // With the armor, the next ones do nothing: they are listed, for their sounds, but the last attack that hurt
    // stays, so that its red isn't cut off.
    equip_armor(game);
    std::size_t attacks = 0;
    for (int frame = 0; frame < 500; ++frame) {
        game.update({}, kFrame);
        attacks += game.take_monster_attacks().size();
    }
    EXPECT_GE(attacks, 4U);
    EXPECT_EQ(party_hp(game), hp);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    EXPECT_EQ(game.last_monster_attack()->time, first.time);
    EXPECT_EQ(game.last_monster_attack()->hit, first.hit);
}

TEST(GameMonsterAttackTest, InGodModeArmoredCharactersAreAttackedAsWithoutIt) {
    GameConfig config;
    config.level.items = armor_catalog(4);
    Game game(config, open_level({1.05f, 0.0f, 0.0f}), 5);
    Game mortal(config, open_level({1.05f, 0.0f, 0.0f}), 5);
    game.set_god_mode(true);
    equip_armor(game);
    equip_armor(mortal);
    const int hp = party_hp(game);
    std::vector<MonsterHit> hits;
    std::vector<MonsterHit> mortal_hits;
    for (int frame = 0; frame < 1000; ++frame) {
        game.update({}, kFrame);
        mortal.update({}, kFrame);
        if (!game.take_monster_attacks().empty()) {
            hits.push_back(game.last_monster_attack()->hit);
        }
        if (!mortal.take_monster_attacks().empty()) {
            mortal_hits.push_back(mortal.last_monster_attack()->hit);
        }
    }
    // The same characters, damage and parts that the armor took are drawn, but no one is hurt.
    EXPECT_GE(hits.size(), 9U);
    EXPECT_EQ(hits, mortal_hits);
    EXPECT_EQ(party_hp(game), hp);
    EXPECT_LT(party_hp(mortal), hp);
}

}  // namespace
}  // namespace manifold
