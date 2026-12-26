#include "items/equipment.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"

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

EquipResult equip(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight) {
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
    if (equipped_weight(inventory, catalog) - old_weight + item.weight > max_weight) {
        return EquipResult::kTooHeavy;
    }
    if (old) {
        inventory.set_equipped(*old, false);
    }
    inventory.set_equipped(index, true);
    return EquipResult::kEquipped;
}

bool equip_in_free_slot(Inventory& inventory, std::size_t index, const ItemCatalog& catalog, long long max_weight) {
    const std::optional<EquipmentSlot> slot = catalog.at(inventory.stacks()[index].item).slot;
    if (!slot) {
        return false;
    }
    if (const std::optional<std::size_t> old = equipped_in(inventory, catalog, *slot)) {
        return *old == index;
    }
    return equip(inventory, index, catalog, max_weight) == EquipResult::kEquipped;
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
