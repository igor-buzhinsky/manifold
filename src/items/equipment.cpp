#include "items/equipment.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "world/damage.hpp"

namespace manifold {

std::optional<std::size_t> equipped_in(const Inventory& inventory, const ItemCatalog& catalog, EquipmentSlot slot) {
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        const ItemStack& stack = inventory.stacks()[i];
        if (stack.equipped && catalog.at(stack.item).slot == slot) {
            return i;
        }
    }
    return std::nullopt;
}

long long equipped_weight(const Inventory& inventory, const ItemCatalog& catalog) {
    long long total = 0;
    for (const ItemStack& stack : inventory.stacks()) {
        if (stack.equipped) {
            total += catalog.at(stack.item).weight;
        }
    }
    return total;
}

int armor_class(const Inventory& inventory, const ItemCatalog& catalog) {
    int total = 0;
    for (const ItemStack& stack : inventory.stacks()) {
        if (stack.equipped) {
            total += catalog.at(stack.item).armor_class;
        }
    }
    return total;
}

Defense character_defense(const Inventory& inventory, const ItemCatalog& catalog) {
    return {.armor_class = armor_class(inventory, catalog)};
}

std::optional<WeaponStats> equipped_weapon(const Inventory& inventory, const ItemCatalog& catalog) {
    const std::optional<std::size_t> index = equipped_in(inventory, catalog, EquipmentSlot::kWeapon);
    return index ? catalog.at(inventory.stacks()[*index].item).weapon : std::nullopt;
}

long long stored_weight(const Inventory& inventory, const ItemCatalog& catalog) {
    return inventory.weight(catalog) - equipped_weight(inventory, catalog);
}

EquipResult equip(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, const WeightLimits& limits,
                  long long storage_weight) {
    const ItemStack stack = inventory.stacks()[index];
    if (stack.equipped) {
        return EquipResult::kEquipped;
    }
    const ItemType& item = catalog.at(stack.item);
    if (!item.slot) {
        return EquipResult::kNotEquippable;
    }
    const std::optional<std::size_t> old = equipped_in(inventory, catalog, *item.slot);
    const long long old_weight = old ? catalog.at(inventory.stacks()[*old].item).weight : 0;
    if (equipped_weight(inventory, catalog) - old_weight + item.weight > limits.max_equipped_weight) {
        return EquipResult::kTooHeavy;
    }
    // The new item leaves the storage, and the old one goes there.
    if (old_weight > item.weight && storage_weight - item.weight + old_weight > limits.max_weight) {
        return EquipResult::kStorageFull;
    }
    if (old) {
        inventory.set_equipped(*old, false);
    }
    inventory.set_equipped(index, true);
    return EquipResult::kEquipped;
}

bool can_take_off(const ItemStack& stack, const ItemCatalog& catalog, const WeightLimits& limits,
                  long long storage_weight) {
    return count_that_fits({.item = stack.item, .count = 1}, catalog, storage_weight, limits.max_weight) == 1;
}

bool equip_in_free_slot(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight) {
    const std::optional<EquipmentSlot> slot = catalog.at(inventory.stacks()[index].item).slot;
    if (!slot) {
        return false;
    }
    if (const std::optional<std::size_t> old = equipped_in(inventory, catalog, *slot)) {
        return *old == index;
    }
    // Nothing goes back to the storage.
    const WeightLimits limits{.max_weight = 0, .max_equipped_weight = max_weight};
    return equip(inventory, index, catalog, limits, 0) == EquipResult::kEquipped;
}

int count_that_fits(const ItemStack& stack, const ItemCatalog& catalog, long long weight, long long max_weight) {
    const long long item_weight = catalog.at(stack.item).weight;
    if (item_weight == 0) {
        return stack.count;
    }
    const long long room = std::max(max_weight - weight, 0LL);
    return static_cast<int>(std::min(room / item_weight, static_cast<long long>(stack.count)));
}

}  // namespace manifold
