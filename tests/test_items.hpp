#pragma once

#include <utility>
#include <vector>

#include "items/item_catalog.hpp"

namespace manifold {

/// Items for tests: a cheap one, a dear one, and one that is never put into containers.
inline ItemCatalog make_test_items() {
    return ItemCatalog({
        {.key = "pebble", .name = "Pebble", .value = 100, .weight = 250, .chance = 1.0},
        {.key = "gold_bar", .name = "Gold bar", .value = 1500, .weight = 1000, .chance = 2.0},
        {.key = "crown", .name = "Crown", .value = 200, .weight = 1500, .chance = 0.0},
    });
}

/// The ItemId of each item of make_test_items().
inline constexpr ItemId kPebble = 0;
inline constexpr ItemId kGoldBar = 1;
inline constexpr ItemId kCrown = 2;

/// The items of make_test_items() and some that can be equipped: two weapons and a hat.
inline ItemCatalog make_equippable_items() {
    const ItemCatalog base = make_test_items();
    std::vector<ItemType> items(base.items().begin(), base.items().end());
    items.push_back({.key = "sword",
                     .name = "Sword",
                     .value = 80,
                     .weight = 2000,
                     .chance = 0.0,
                     .slot = EquipmentSlot::kWeapon,
                     .weapon = WeaponStats{.min_damage = 4, .max_damage = 7, .cooldown = 1.0f}});
    items.push_back({.key = "axe",
                     .name = "Axe",
                     .value = 90,
                     .weight = 3000,
                     .chance = 0.0,
                     .slot = EquipmentSlot::kWeapon,
                     .weapon = WeaponStats{.min_damage = 9, .max_damage = 9, .cooldown = 3.5f}});
    items.push_back(
        {.key = "hat", .name = "Hat", .value = 10, .weight = 500, .chance = 0.0, .slot = EquipmentSlot::kHead});
    return ItemCatalog(std::move(items));
}

/// The ItemId of each item that make_equippable_items() adds.
inline constexpr ItemId kSword = 3;
inline constexpr ItemId kAxe = 4;
inline constexpr ItemId kHat = 5;

}  // namespace manifold
