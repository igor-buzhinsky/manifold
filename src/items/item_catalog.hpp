#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace manifold {

/// Which item of an ItemCatalog: its position in ItemCatalog::items().
using ItemId = std::uint16_t;

/// Where a character wears or wields an item, at most one item in each slot, see equip().
enum class EquipmentSlot : std::uint8_t { kWeapon, kHead, kChest, kArms, kLegs, kFeet };

/// The slots with their names in the item file.
inline constexpr std::array<std::pair<EquipmentSlot, std::string_view>, 6> kEquipmentSlotNames{{
    {EquipmentSlot::kWeapon, "weapon"},
    {EquipmentSlot::kHead, "head"},
    {EquipmentSlot::kChest, "chest"},
    {EquipmentSlot::kArms, "arms"},
    {EquipmentSlot::kLegs, "legs"},
    {EquipmentSlot::kFeet, "feet"},
}};

/// The name of `slot`, e.g. "head".
std::string_view equipment_slot_name(EquipmentSlot slot);

/// The most that ItemType::armor_class can be in the item file, so that those of all equipped items can be added up.
inline constexpr int kMaxArmorClass = 1000;

/// The least and the most that WeaponStats::cooldown can be in the item file, in seconds.
inline constexpr float kMinWeaponCooldown = 0.1f;
inline constexpr float kMaxWeaponCooldown = 60.0f;

/// How a weapon strikes, see Game::activate().
struct WeaponStats {
    /// The least and the most damage of a strike, in hit points: each deals a uniformly random whole number from
    /// `min_damage` to `max_damage`, see random_blow().
    int min_damage = 1;
    int max_damage = 1;
    /// How long a character who struck with the weapon can't act, in seconds of game time, positive, see
    /// Character::cooldown.
    float cooldown = 1.0f;

    /// The average damage per second of a character who strikes as often as the cooldown allows.
    double damage_per_second() const;
    /// How much stamina a strike takes from the character: `cooldown` in whole seconds, rounded down, but at least 1.
    float stamina_cost() const;

    bool operator==(const WeaponStats&) const = default;
};

/// A kind of item that the party can carry, such as a small ruby, with what the game needs to know about it.
struct ItemType {
    /// The item's key in the item file and in saves, e.g. `small_ruby`. Its icon is found by it too, see
    /// AssetMapping::item_icon().
    std::string key;
    std::string name;  ///< What the player sees, e.g. "Small ruby".
    /// What the item is worth, which chooses what containers hold, see fill_container(). Hidden from the player.
    int value = 0;
    int weight = 0;  ///< In grams, see format_weight().
    /// How often the item is chosen for a container, relative to the other items in the container's range of values,
    /// see fill_container(). The chances of all items needn't add up to 1. An item with no chance is never put into a
    /// container.
    double chance = 0.0;
    /// The slot in which a character can equip the item, or nothing if it can't be equipped, as a gem.
    // Without the initializer, GCC warns about items that leave it out, such as those of tests.
    std::optional<EquipmentSlot> slot = std::nullopt;  // NOLINT(readability-redundant-member-init)
    /// The armor class (AC) that the item adds to that of a character who has it equipped, see armor_class(): from 0
    /// to kMaxArmorClass, and 0 for an item without a slot.
    int armor_class = 0;
    /// How the item strikes, for an item of EquipmentSlot::kWeapon, or nothing for others.
    // Without the initializer, GCC warns about items that leave it out, such as those of tests.
    std::optional<WeaponStats> weapon = std::nullopt;  // NOLINT(readability-redundant-member-init)

    bool operator==(const ItemType&) const = default;
};

/// Name of the file of the items, in the directory of the game's data, see kDataDirName.
inline constexpr std::string_view kItemsFileName = "items.json";

/// All kinds of items of the game, read from a JSON file, so that items can be added and changed without building the
/// game again.
///
/// The file is an object whose fields are the keys of the items, each an object with `name` (a string that isn't
/// empty), `value` (a positive integer), `weight` (grams, an integer that isn't negative) and `chance` (a finite number
/// that isn't negative), and, only if it can be equipped, `slot` (a name of kEquipmentSlotNames), and, only if it has a
/// slot and protects, `armor_class` (an integer from 1 to kMaxArmorClass), e.g. `{"small_ruby": {"name": "Small ruby",
/// "value": 1000, "weight": 1, "chance": 1}}`. An item with the slot `weapon`, and no other, has `min_damage` and
/// `max_damage` (positive integers, the first at most the second) and `cooldown` (seconds, a number from
/// kMinWeaponCooldown to kMaxWeaponCooldown), see WeaponStats. The items keep the order of the file, which the random
/// choices of containers depend on, see fill_container().
class ItemCatalog {
public:
    /// A catalog without items.
    ItemCatalog() = default;

    /// A catalog of these items, e.g. for tests.
    ///
    /// \throws std::invalid_argument if there are more than can have an ItemId, or two have the same key.
    explicit ItemCatalog(std::vector<ItemType> items);

    /// Reads a catalog from the text of its JSON file.
    ///
    /// Problems don't stop it, but are logged as warnings, with `source` (e.g. the file's path): text that isn't a
    /// JSON object gives a catalog without items, and an item that isn't an object or lacks a field or has a wrong one
    /// is left out.
    static ItemCatalog parse(std::string_view json, std::string_view source);

    /// Reads the items of the game: kItemsFileName in `data_dir`, see parse(). A file that can't be read gives a
    /// catalog without items, after a warning. How many items there are is logged as info.
    static ItemCatalog load(const std::filesystem::path& data_dir);

    /// All items, in the order of the file: the position of each is its ItemId.
    std::span<const ItemType> items() const { return items_; }

    /// The item `id`.
    ///
    /// \throws std::out_of_range if there is no such item.
    const ItemType& at(ItemId id) const { return items_.at(id); }

    /// The item with the key `key`, if there is one.
    std::optional<ItemId> find(std::string_view key) const;

    bool operator==(const ItemCatalog&) const = default;

private:
    std::vector<ItemType> items_;
};

/// A weight of `kilograms`, as the constants file has them, in whole grams, as the weights of items are, so that e.g.
/// 0.1 kg, which a float holds only nearly, is 100 g.
long long to_grams(float kilograms);

/// A weight of `grams` as the game shows it: in kilograms, without a unit and without zeros at the end, but with at
/// least one decimal, e.g. "1.25" for 1250 grams, "0.004" for 4 grams and "3.0" for 3000 grams.
std::string format_weight(long long grams);

/// What the inventory tells about a stack of `count` items of `item`: its name, how many there are if
/// more than one, the armor class of one item if it has any, and the weight of all, e.g. "Small ruby x3, weight 0.003"
/// or "Leather cuirass, AC 2, weight 4.0". For a weapon, a second line, after a line break, tells the damage of a
/// strike and the average damage per second, e.g. "Steel dagger, weight 0.4,\ndamage: 2-6 (per second: 4.0)".
std::string describe_item(const ItemType& item, int count);

}  // namespace manifold
