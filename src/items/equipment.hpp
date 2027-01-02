#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "world/damage.hpp"

namespace manifold {

// What characters wear and wield: items of their inventories, at most one in each EquipmentSlot, see
// ItemStack::equipped. Equipped items stay in the inventory, but are out of the dimensional storage that all
// inventories of the party are parts of: they don't count towards its weight, and need room there when they are taken
// off.

/// How much the party can carry, in grams, see PartyConfig::max_weight and PartyConfig::max_equipped_weight.
struct WeightLimits {
    /// Of the items in the inventories of the party and all characters together, without what is equipped, see
    /// stored_weight().
    long long max_weight = 0;
    long long max_equipped_weight = 0;  ///< Of the items that one character has equipped.

    bool operator==(const WeightLimits&) const = default;
};

/// What equip() did.
enum class EquipResult : std::uint8_t {
    kEquipped,
    kNotEquippable,  ///< The item has no slot, see ItemType::slot.
    kTooHeavy,       ///< The equipped items would weigh more than allowed.
    kStorageFull,    ///< The storage has no room for the item that would be replaced.
};

/// The place of the stack of `inventory` that is equipped in `slot`, if there is one.
///
/// \throws std::out_of_range if an item isn't in `catalog`, as the functions below.
std::optional<std::size_t> equipped_in(const Inventory& inventory, const ItemCatalog& catalog, EquipmentSlot slot);

/// The sum of the weights of the equipped items, in grams: of one item of each equipped stack.
long long equipped_weight(const Inventory& inventory, const ItemCatalog& catalog);

/// The armor class (AC) that the equipped items give who wears them: the sum of their ItemType::armor_class. It is
/// added up whenever it is needed rather than kept, so it always matches what is equipped.
int armor_class(const Inventory& inventory, const ItemCatalog& catalog);

/// The defense of a character with the items of `inventory` equipped: their armor_class().
Defense character_defense(const Inventory& inventory, const ItemCatalog& catalog);

/// How the weapon that is equipped strikes, or nothing without one.
std::optional<WeaponStats> equipped_weapon(const Inventory& inventory, const ItemCatalog& catalog);

/// The sum of the weights of the items that aren't equipped, in grams: what the inventory takes of the storage.
long long stored_weight(const Inventory& inventory, const ItemCatalog& catalog);

/// Equips an item of the stack at `index`, instead of the item in its slot if there is one, unless the equipped items
/// would then be too heavy, or the storage, which the replaced item goes back to. If it can't be equipped, nothing
/// changes. A storage that is too heavy already may stay so if it doesn't get heavier.
///
/// \param index          Which stack, less than Inventory::size().
/// \param storage_weight What the whole storage holds now, in grams, see Game::storage_weight().
EquipResult equip(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, const WeightLimits& limits,
                  long long storage_weight);

/// Whether the storage, which holds `storage_weight` grams, has room for the equipped item of `stack`, so that it can
/// be taken off, or its whole stack moved to another inventory, where it isn't equipped.
bool can_take_off(const ItemStack& stack, const ItemCatalog& catalog, const WeightLimits& limits,
                  long long storage_weight);

/// Equips an item of the stack at `index` as equip() does, but only if nothing is in its slot, and the equipped items
/// then weigh at most `max_weight` grams.
///
/// \param index Which stack, less than Inventory::size().
/// \return Whether the stack is equipped now.
bool equip_in_free_slot(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight);

/// How many of `stack` can be added to inventories that weigh `weight` grams without weighing more than `max_weight`:
/// from 0 to all. Items without weight always fit, also if the inventories weigh too much already.
int count_that_fits(const ItemStack& stack, const ItemCatalog& catalog, long long weight, long long max_weight);

}  // namespace manifold
