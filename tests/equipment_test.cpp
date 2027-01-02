#include "items/equipment.hpp"

#include <cstddef>
#include <limits>
#include <optional>

#include <gtest/gtest.h>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "test_items.hpp"
#include "world/damage.hpp"

namespace manifold {
namespace {

constexpr long long kNoLimit = std::numeric_limits<long long>::max();

/// Equips with a limit of the equipped items only, not of the storage.
EquipResult equip_up_to(Inventory& inventory, std::size_t index, const ItemCatalog& items, long long max_weight) {
    return equip(inventory, index, items, {.max_weight = kNoLimit, .max_equipped_weight = max_weight}, 0);
}

TEST(EquipmentTest, OneItemOfEachSlotIsEquippedAndAnotherReplacesIt) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kPebble, kSword, kHat, kAxe});
    EXPECT_EQ(equip_up_to(inventory, 0, items, kNoLimit), EquipResult::kNotEquippable);
    EXPECT_FALSE(inventory.stacks()[0].equipped);
    EXPECT_EQ(equip_up_to(inventory, 1, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_EQ(equip_up_to(inventory, 2, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_EQ(equipped_in(inventory, items, EquipmentSlot::kWeapon), 1U);
    EXPECT_EQ(equipped_in(inventory, items, EquipmentSlot::kFeet), std::nullopt);
    EXPECT_EQ(equip_up_to(inventory, 3, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_FALSE(inventory.stacks()[1].equipped);
    EXPECT_TRUE(inventory.stacks()[2].equipped);
    EXPECT_EQ(equipped_in(inventory, items, EquipmentSlot::kWeapon), 3U);
    // Only into a free slot, not instead of the axe.
    EXPECT_FALSE(equip_in_free_slot(inventory, 1, items, kNoLimit));
    EXPECT_TRUE(equip_in_free_slot(inventory, 3, items, kNoLimit));
    EXPECT_FALSE(equip_in_free_slot(inventory, 0, items, kNoLimit));
    inventory.set_equipped(3, false);
    EXPECT_TRUE(equip_in_free_slot(inventory, 1, items, kNoLimit));
}

TEST(EquipmentTest, WeightOfEquippedItemsCountsOneOfAStackAndIsLimited) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kSword, kSword, kSword, kHat, kAxe});
    EXPECT_EQ(equip_up_to(inventory, 0, items, 2000), EquipResult::kEquipped);
    EXPECT_EQ(equipped_weight(inventory, items), 2000);
    // The hat is too heavy with the sword, by a gram.
    EXPECT_EQ(equip_up_to(inventory, 1, items, 2499), EquipResult::kTooHeavy);
    EXPECT_FALSE(equip_in_free_slot(inventory, 1, items, 2499));
    EXPECT_FALSE(inventory.stacks()[1].equipped);
    EXPECT_EQ(equip_up_to(inventory, 1, items, 2500), EquipResult::kEquipped);
    // The axe replaces the sword, whose weight no longer counts, or if it is too heavy, the sword stays.
    EXPECT_EQ(equip_up_to(inventory, 2, items, 3499), EquipResult::kTooHeavy);
    EXPECT_TRUE(inventory.stacks()[0].equipped);
    EXPECT_EQ(equip_up_to(inventory, 2, items, 3500), EquipResult::kEquipped);
    EXPECT_EQ(equipped_weight(inventory, items), 3500);
}

TEST(EquipmentTest, AStackStaysEquippedUntilItsLastItemIsTaken) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kSword, kSword, kHat});
    Inventory other;
    equip_up_to(inventory, 0, items, kNoLimit);
    inventory.move_to_end(0);
    EXPECT_TRUE(inventory.stacks()[1].equipped);
    move_items(inventory, 1, 1, other);
    EXPECT_TRUE(inventory.stacks()[1].equipped);
    EXPECT_FALSE(other.stacks()[0].equipped);
    move_stack(inventory, 1, other);
    EXPECT_FALSE(other.stacks()[0].equipped);
    EXPECT_EQ(equipped_weight(inventory, items), 0);
    move_stack(other, 0, inventory);
    EXPECT_FALSE(inventory.stacks()[1].equipped);
}

TEST(EquipmentTest, EquippedItemsAreOutOfTheStorageAndNeedRoomToGoBack) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kSword, kSword, kAxe, kHat});
    EXPECT_EQ(stored_weight(inventory, items), 7500);
    const WeightLimits limits{.max_weight = 6000, .max_equipped_weight = 100000};
    EXPECT_EQ(equip(inventory, 0, items, limits, stored_weight(inventory, items)), EquipResult::kEquipped);
    EXPECT_EQ(stored_weight(inventory, items), 5500);
    EXPECT_FALSE(can_take_off(inventory.stacks()[0], items, limits, 5500));
    EXPECT_FALSE(can_take_off(inventory.stacks()[0], items, limits, 4001));
    EXPECT_TRUE(can_take_off(inventory.stacks()[0], items, limits, 4000));
    // An axe of 3 kg instead of a sword of 2 kg makes the storage lighter, so it is never refused, also if the storage
    // is still too heavy then, e.g. after a cheat.
    EXPECT_EQ(equip(inventory, 1, items, limits, 9000), EquipResult::kEquipped);
    EXPECT_EQ(stored_weight(inventory, items), 4500);
    // The other way round, the storage gets a kilogram heavier.
    EXPECT_EQ(equip(inventory, 0, items, limits, 5001), EquipResult::kStorageFull);
    EXPECT_TRUE(inventory.stacks()[1].equipped);
    EXPECT_FALSE(inventory.stacks()[0].equipped);
    EXPECT_EQ(equip(inventory, 0, items, limits, 5000), EquipResult::kEquipped);
}

TEST(EquipmentTest, AsManyItemsFitAsTheLimitLeavesRoomFor) {
    const ItemCatalog items({{.key = "bar", .name = "Bar", .value = 1, .weight = 1000},
                             {.key = "feather", .name = "Feather", .value = 1, .weight = 0}});
    const ItemStack bars{.item = 0, .count = 5};
    EXPECT_EQ(count_that_fits(bars, items, 0, 10000), 5);
    EXPECT_EQ(count_that_fits(bars, items, 7000, 10000), 3);
    EXPECT_EQ(count_that_fits(bars, items, 7001, 10000), 2);
    EXPECT_EQ(count_that_fits(bars, items, 10000, 10000), 0);
    EXPECT_EQ(count_that_fits(bars, items, 20000, 10000), 0);  // After a cheat.
    EXPECT_EQ(count_that_fits({.item = 1, .count = 5}, items, 20000, 10000), 5);
}

TEST(EquipmentTest, ArmorClassIsTheSumOfTheEquippedItems) {
    const ItemCatalog items({
        {.key = "cap",
         .name = "Cap",
         .value = 1,
         .weight = 1,
         .chance = 0.0,
         .slot = EquipmentSlot::kHead,
         .armor_class = 1},
        {.key = "mail",
         .name = "Mail",
         .value = 1,
         .weight = 1,
         .chance = 0.0,
         .slot = EquipmentSlot::kChest,
         .armor_class = 4},
        {.key = "shirt", .name = "Shirt", .value = 1, .weight = 1, .chance = 0.0, .slot = EquipmentSlot::kChest},
    });
    Inventory inventory({0, 0, 1, 2});
    ASSERT_EQ(inventory.size(), 3U);
    EXPECT_EQ(armor_class(inventory, items), 0);
    EXPECT_EQ(character_defense(inventory, items), Defense{});
    // One cap of the two is worn.
    inventory.set_equipped(0, true);
    EXPECT_EQ(armor_class(inventory, items), 1);
    inventory.set_equipped(1, true);
    EXPECT_EQ(armor_class(inventory, items), 5);
    EXPECT_EQ(character_defense(inventory, items), Defense{.armor_class = 5});
    // The shirt replaces the mail.
    EXPECT_EQ(equip_up_to(inventory, 2, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_EQ(armor_class(inventory, items), 1);
}

TEST(EquipmentTest, OnlyAnEquippedWeaponStrikes) {
    const WeaponStats stats{.min_damage = 2, .max_damage = 3, .cooldown = 0.5f};
    const ItemCatalog items({
        {.key = "knife",
         .name = "Knife",
         .value = 1,
         .weight = 100,
         .chance = 0.0,
         .slot = EquipmentSlot::kWeapon,
         .weapon = stats},
        {.key = "cap", .name = "Cap", .value = 1, .weight = 100, .chance = 0.0, .slot = EquipmentSlot::kHead},
    });
    Inventory inventory({1, 0});
    inventory.set_equipped(0, true);
    EXPECT_FALSE(equipped_weapon(inventory, items).has_value());
    inventory.set_equipped(1, true);
    EXPECT_EQ(equipped_weapon(inventory, items), stats);
}

}  // namespace
}  // namespace manifold
