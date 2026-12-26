#include "items/equipment.hpp"

#include <limits>
#include <optional>

#include <gtest/gtest.h>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "test_items.hpp"

namespace manifold {
namespace {

constexpr long long kNoLimit = std::numeric_limits<long long>::max();

TEST(EquipmentTest, OneItemOfEachSlotIsEquippedAndAnotherReplacesIt) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kPebble, kSword, kHat, kAxe});
    EXPECT_EQ(equip(inventory, 0, items, kNoLimit), EquipResult::kNotEquippable);
    EXPECT_FALSE(inventory.stacks()[0].equipped);
    EXPECT_EQ(equip(inventory, 1, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_EQ(equip(inventory, 2, items, kNoLimit), EquipResult::kEquipped);
    EXPECT_EQ(equipped_in(inventory, items, EquipmentSlot::kWeapon), 1U);
    EXPECT_EQ(equipped_in(inventory, items, EquipmentSlot::kFeet), std::nullopt);
    EXPECT_EQ(equip(inventory, 3, items, kNoLimit), EquipResult::kEquipped);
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
    EXPECT_EQ(equip(inventory, 0, items, 2000), EquipResult::kEquipped);
    EXPECT_EQ(equipped_weight(inventory, items), 2000);
    // The hat is too heavy with the sword, by a gram.
    EXPECT_EQ(equip(inventory, 1, items, 2499), EquipResult::kTooHeavy);
    EXPECT_FALSE(equip_in_free_slot(inventory, 1, items, 2499));
    EXPECT_FALSE(inventory.stacks()[1].equipped);
    EXPECT_EQ(equip(inventory, 1, items, 2500), EquipResult::kEquipped);
    // The axe replaces the sword, whose weight no longer counts, or if it is too heavy, the sword stays.
    EXPECT_EQ(equip(inventory, 2, items, 3499), EquipResult::kTooHeavy);
    EXPECT_TRUE(inventory.stacks()[0].equipped);
    EXPECT_EQ(equip(inventory, 2, items, 3500), EquipResult::kEquipped);
    EXPECT_EQ(equipped_weight(inventory, items), 3500);
}

TEST(EquipmentTest, AStackStaysEquippedUntilItsLastItemIsTaken) {
    const ItemCatalog items = make_equippable_items();
    Inventory inventory({kSword, kSword, kHat});
    Inventory other;
    equip(inventory, 0, items, kNoLimit);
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

}  // namespace
}  // namespace manifold
