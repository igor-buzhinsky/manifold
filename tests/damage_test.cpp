#include "world/damage.hpp"

#include <optional>
#include <set>
#include <stdexcept>

#include <gtest/gtest.h>

#include "party/party.hpp"
#include "util/random.hpp"

namespace manifold {
namespace {

TEST(DamageTest, OnlyPhysicalDamageIsReducedByArmor) {
    EXPECT_TRUE(armor_reduces(DamageKind::kPhysical));
    for (const DamageKind kind : {DamageKind::kFire, DamageKind::kFall, DamageKind::kDrowning}) {
        EXPECT_FALSE(armor_reduces(kind));
        Rng rng(3);
        Rng untouched(3);
        EXPECT_EQ(reduce_damage({.amount = 7, .kind = kind}, {.armor_class = 100}, rng), 7);
        // No random number was drawn.
        EXPECT_EQ(rng(), untouched());
    }
}

TEST(DamageTest, ArmorTakesARandomPartUpToItsClassOfPhysicalDamage) {
    Rng rng(11);
    std::set<int> left;
    for (int i = 0; i < 300; ++i) {
        left.insert(reduce_damage({.amount = 10, .kind = DamageKind::kPhysical}, {.armor_class = 4}, rng));
    }
    EXPECT_EQ(left, (std::set<int>{6, 7, 8, 9, 10}));
    // What the armor takes beyond the damage is lost: the damage is never negative.
    left.clear();
    for (int i = 0; i < 300; ++i) {
        left.insert(reduce_damage({.amount = 2, .kind = DamageKind::kPhysical}, {.armor_class = 5}, rng));
    }
    EXPECT_EQ(left, (std::set<int>{0, 1, 2}));
}

TEST(DamageTest, WithoutArmorOrDamageNoRandomNumberIsDrawn) {
    Rng rng(5);
    Rng untouched(5);
    EXPECT_EQ(reduce_damage({.amount = 9, .kind = DamageKind::kPhysical}, {}, rng), 9);
    EXPECT_EQ(reduce_damage({.amount = 0, .kind = DamageKind::kPhysical}, {.armor_class = 3}, rng), 0);
    EXPECT_EQ(reduce_damage({.amount = -4, .kind = DamageKind::kPhysical}, {.armor_class = 3}, rng), 0);
    EXPECT_EQ(rng(), untouched());
}

TEST(DamageTest, ApplyingDamageTakesHitPointsDownToZeroAndTellsAllOfIt) {
    Character character{.portrait = std::nullopt, .hp = 10, .max_hp = 100};
    EXPECT_EQ(apply_damage(character, {.amount = 4, .kind = DamageKind::kFall}), 4);
    EXPECT_EQ(character.hp, 6);
    EXPECT_EQ(apply_damage(character, {.amount = 50, .kind = DamageKind::kDrowning}), 50);
    EXPECT_EQ(character.hp, 0);
    // A dead character takes none, and draws nothing.
    Rng rng(2);
    Rng untouched(2);
    EXPECT_EQ(apply_damage(character, {.amount = 5, .kind = DamageKind::kFall}), 0);
    EXPECT_EQ(apply_damage(character, {.amount = 5}, {.armor_class = 3}, rng), 0);
    EXPECT_EQ(character.hp, 0);
    EXPECT_EQ(rng(), untouched());
}

TEST(DamageTest, ApplyingDamageToAnArmoredCharacterTakesWhatTheArmorLeaves) {
    Rng rng(9);
    std::set<int> dealt;
    for (int i = 0; i < 300; ++i) {
        Character character{.portrait = std::nullopt, .hp = 100, .max_hp = 100};
        const int damage =
            apply_damage(character, {.amount = 6, .kind = DamageKind::kPhysical}, {.armor_class = 2}, rng);
        ASSERT_EQ(character.hp, 100 - damage);
        dealt.insert(damage);
        // Fire goes through the armor.
        ASSERT_EQ(apply_damage(character, {.amount = 6, .kind = DamageKind::kFire}, {.armor_class = 2}, rng), 6);
    }
    EXPECT_EQ(dealt, (std::set<int>{4, 5, 6}));
}

TEST(DamageTest, DamageThatArmorReducesIsntAppliedWithoutADefense) {
    Character character{.portrait = std::nullopt, .hp = 10, .max_hp = 100};
    EXPECT_THROW(apply_damage(character, {.amount = 4, .kind = DamageKind::kPhysical}), std::invalid_argument);
    EXPECT_EQ(character.hp, 10);
}

TEST(DamageTest, HealingStopsAtTheMaximumAndLeavesTheDeadDead) {
    Character character{.portrait = std::nullopt, .hp = 90, .max_hp = 100};
    EXPECT_EQ(heal(character, 4), 4);
    EXPECT_EQ(character.hp, 94);
    EXPECT_EQ(heal(character, 2000000000), 6);
    EXPECT_EQ(character.hp, 100);
    EXPECT_EQ(heal(character, 5), 0);
    EXPECT_EQ(heal(character, -5), 0);
    EXPECT_EQ(character.hp, 100);
    character.hp = 0;
    EXPECT_EQ(heal(character, 5), 0);
    EXPECT_EQ(character.hp, 0);
    // More hit points than the maximum, which the game doesn't make, stay.
    character.hp = 120;
    EXPECT_EQ(heal(character, 5), 0);
    EXPECT_EQ(character.hp, 120);
}

TEST(DamageTest, ABlowIsPhysicalAndOfAnyDamageInItsRange) {
    Rng rng(5);
    std::set<int> amounts;
    for (int i = 0; i < 200; ++i) {
        const Damage blow = random_blow(2, 6, rng);
        EXPECT_EQ(blow.kind, DamageKind::kPhysical);
        amounts.insert(blow.amount);
    }
    EXPECT_EQ(amounts, (std::set<int>{2, 3, 4, 5, 6}));
    EXPECT_EQ(random_blow(3, 3, rng).amount, 3);
}

}  // namespace
}  // namespace manifold
