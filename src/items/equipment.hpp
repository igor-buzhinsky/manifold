#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"

namespace manifold {

// What characters wear and wield: items of their inventories, at most one in each EquipmentSlot, see
// ItemStack::equipped. Equipped items stay in the inventory and count towards its weight.

/// How much the party can carry, in grams, see PartyConfig::max_weight and PartyConfig::max_equipped_weight.
struct WeightLimits {
    long long max_weight = 0;           ///< Of the items in the inventories of the party and all characters together.
    long long max_equipped_weight = 0;  ///< Of the items that one character has equipped.

    bool operator==(const WeightLimits&) const = default;
};

/// What equip() did.
enum class EquipResult : std::uint8_t {
    kEquipped,
    kNotEquippable,  ///< The item has no slot, see ItemType::slot.
    kTooHeavy,       ///< The equipped items would weigh more than allowed.
};

/// The place of the stack of `inventory` that is equipped in `slot`, if there is one.
///
/// \throws std::out_of_range if an item isn't in `catalog`, as the functions below.
std::optional<std::size_t> equipped_in(const Inventory& inventory, const ItemCatalog& catalog, EquipmentSlot slot);

/// The sum of the weights of the equipped items, in grams: of one item of each equipped stack.
long long equipped_weight(const Inventory& inventory, const ItemCatalog& catalog);

/// Equips an item of the stack at `index`, instead of the item in its slot if there is one, unless the equipped items
/// would then weigh more than `max_weight` grams. If it can't be equipped, nothing changes.
///
/// \param index Which stack, less than Inventory::size().
EquipResult equip(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight);

/// Equips an item of the stack at `index` as equip() does, but only if nothing is in its slot.
///
/// \param index Which stack, less than Inventory::size().
/// \return Whether the stack is equipped now.
bool equip_in_free_slot(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight);

/// How many of `stack` can be added to inventories that weigh `weight` grams without weighing more than `max_weight`:
/// from 0 to all. Items without weight always fit, also if the inventories weigh too much already.
int count_that_fits(const ItemStack& stack, const ItemCatalog& catalog, long long weight, long long max_weight);

}  // namespace manifold
