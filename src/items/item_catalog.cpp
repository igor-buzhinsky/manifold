#include "items/item_catalog.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "util/log.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"

namespace manifold {

namespace {

/// Whether `value` is an integer from `min` to `max`.
bool is_int_in(const nlohmann::ordered_json& value, std::int64_t min, std::int64_t max) {
    if (!value.is_number_integer()) {
        return false;
    }
    // A large unsigned number doesn't fit into std::int64_t, but is out of range anyway.
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>(max)) {
        return false;
    }
    const auto number = value.get<std::int64_t>();
    return number >= min && number <= max;
}

/// The slot with the name `name`, if there is one.
std::optional<EquipmentSlot> find_slot(std::string_view name) {
    const auto* const found =
        std::ranges::find(kEquipmentSlotNames, name, &std::pair<EquipmentSlot, std::string_view>::second);
    return found == kEquipmentSlotNames.end() ? std::nullopt : std::optional(found->first);
}

/// The field `name` of `object`, or null if it has none.
const nlohmann::ordered_json& field_of(const nlohmann::ordered_json& object, const char* name) {
    static const nlohmann::ordered_json missing;
    const auto found = object.find(name);
    return found == object.end() ? missing : *found;
}

/// What the field `name` of `object` is, for a warning, e.g. `a value 0` or `no value`, or nothing if it is `valid`.
std::optional<std::string> wrong_field(const nlohmann::ordered_json& object, const char* name, bool valid) {
    if (valid) {
        return std::nullopt;
    }
    const auto found = object.find(name);
    const char* article = std::string_view("aeiou").find(*name) != std::string_view::npos ? "an " : "a ";
    return found == object.end() ? std::string("no ") + name : article + std::string(name) + " " + found->dump();
}

/// What is wrong with a field of an item, for a warning.
struct FieldProblem {
    std::string found;     ///< See wrong_field().
    std::string expected;  ///< What the field should be.
};

/// The first problem of the fields of `object`, an item, that weapons, and nothing else, have: its damage and its
/// cooldown, or nothing if they are right.
std::optional<FieldProblem> find_weapon_problem(const nlohmann::ordered_json& object, bool is_weapon) {
    if (!is_weapon) {
        for (const char* name : {"min_damage", "max_damage", "cooldown"}) {
            if (const std::optional<std::string> found = wrong_field(object, name, !object.contains(name))) {
                return FieldProblem{.found = *found, .expected = "none, since only a weapon has one"};
            }
        }
        return std::nullopt;
    }
    constexpr int kMaxInt = std::numeric_limits<int>::max();
    const nlohmann::ordered_json& min_damage = field_of(object, "min_damage");
    if (const auto found = wrong_field(object, "min_damage", is_int_in(min_damage, 1, kMaxInt))) {
        return FieldProblem{.found = *found, .expected = "a positive integer damage"};
    }
    const bool max_valid = is_int_in(field_of(object, "max_damage"), min_damage.get<std::int64_t>(), kMaxInt);
    if (const auto found = wrong_field(object, "max_damage", max_valid)) {
        return FieldProblem{.found = *found, .expected = "an integer damage of at least min_damage"};
    }
    // Compared as floats, as the cooldown is kept, so that the limits themselves are allowed.
    const nlohmann::ordered_json& cooldown = field_of(object, "cooldown");
    const bool cooldown_valid = cooldown.is_number() && cooldown.get<float>() >= kMinWeaponCooldown &&
                                cooldown.get<float>() <= kMaxWeaponCooldown;
    if (const auto found = wrong_field(object, "cooldown", cooldown_valid)) {
        return FieldProblem{
            .found = *found,
            .expected = std::format("a cooldown from {} to {} seconds", kMinWeaponCooldown, kMaxWeaponCooldown)};
    }
    return std::nullopt;
}

/// Reads the item `key` of an item file.
///
/// \return The item, or nothing (after logging a warning with `source`) if it isn't an object or lacks a field or has
///         a wrong one.
std::optional<ItemType> parse_item(const std::string& key, const nlohmann::ordered_json& object,
                                   std::string_view source) {
    if (!object.is_object()) {
        log_warning("Items {}: {} is {}, not an object, so it is left out", source, key, object.dump());
        return std::nullopt;
    }
    const auto wrong = [&object](const char* name, bool valid) { return wrong_field(object, name, valid); };
    const auto field = [&object](const char* name) -> const nlohmann::ordered_json& { return field_of(object, name); };
    const nlohmann::ordered_json& name = field("name");
    const nlohmann::ordered_json& value = field("value");
    const nlohmann::ordered_json& weight = field("weight");
    const nlohmann::ordered_json& chance = field("chance");
    // Only items that can be equipped have a slot.
    const bool has_slot = object.contains("slot");
    const std::optional<EquipmentSlot> slot =
        has_slot && field("slot").is_string() ? find_slot(field("slot").get<std::string>()) : std::nullopt;
    // Only items that protect have an armor class, and only what can be equipped protects.
    const bool has_armor_class = object.contains("armor_class");
    const nlohmann::ordered_json& armor_class = field("armor_class");
    const std::string armor_class_range = std::format("an integer armor class from 1 to {}", kMaxArmorClass);
    const std::array<std::pair<std::optional<std::string>, const char*>, 7> checks{{
        {wrong("name", name.is_string() && !name.get<std::string>().empty()), "a name that isn't empty"},
        {wrong("value", is_int_in(value, 1, std::numeric_limits<int>::max())), "a positive integer value"},
        {wrong("weight", is_int_in(weight, 0, std::numeric_limits<int>::max())), "a weight of 0 or more grams"},
        {wrong("chance", chance.is_number() && std::isfinite(chance.get<double>()) && chance.get<double>() >= 0.0),
         "a chance of 0 or more"},
        {wrong("slot", !has_slot || slot.has_value()), "one of weapon, head, chest, arms, legs and feet"},
        {wrong("armor_class", !has_armor_class || is_int_in(armor_class, 1, kMaxArmorClass)),
         armor_class_range.c_str()},
        {wrong("armor_class", !has_armor_class || has_slot), "none, since only an item with a slot has one"},
    }};
    for (const auto& [problem, expected] : checks) {
        if (problem) {
            log_warning("Items {}: {} has {}, not {}, so it is left out", source, key, *problem, expected);
            return std::nullopt;
        }
    }
    const bool is_weapon = slot == EquipmentSlot::kWeapon;
    if (const std::optional<FieldProblem> problem = find_weapon_problem(object, is_weapon)) {
        log_warning("Items {}: {} has {}, not {}, so it is left out", source, key, problem->found, problem->expected);
        return std::nullopt;
    }
    std::optional<WeaponStats> weapon;
    if (is_weapon) {
        weapon = WeaponStats{.min_damage = field("min_damage").get<int>(),
                             .max_damage = field("max_damage").get<int>(),
                             .cooldown = field("cooldown").get<float>()};
    }
    return ItemType{.key = key,
                    .name = name.get<std::string>(),
                    .value = value.get<int>(),
                    .weight = weight.get<int>(),
                    .chance = chance.get<double>(),
                    .slot = slot,
                    .armor_class = has_armor_class ? armor_class.get<int>() : 0,
                    .weapon = weapon};
}

}  // namespace

double WeaponStats::damage_per_second() const {
    const double average = (static_cast<double>(min_damage) + static_cast<double>(max_damage)) / 2.0;
    return average / static_cast<double>(cooldown);
}

float WeaponStats::stamina_cost() const { return std::max(1.0f, std::floor(cooldown)); }

std::string_view equipment_slot_name(EquipmentSlot slot) {
    return kEquipmentSlotNames.at(static_cast<std::size_t>(slot)).second;
}

ItemCatalog::ItemCatalog(std::vector<ItemType> items) : items_(std::move(items)) {
    if (items_.size() > static_cast<std::size_t>(std::numeric_limits<ItemId>::max()) + 1) {
        throw std::invalid_argument(std::format("too many items: {}", items_.size()));
    }
    std::set<std::string_view> keys;
    for (const ItemType& item : items_) {
        if (!keys.insert(item.key).second) {
            throw std::invalid_argument("two items have the key " + item.key);
        }
    }
}

ItemCatalog ItemCatalog::parse(std::string_view json, std::string_view source) {
    nlohmann::ordered_json object;
    try {
        object = nlohmann::ordered_json::parse(json);
    } catch (const nlohmann::ordered_json::parse_error& error) {
        log_warning("Items {} are not valid JSON, so there are no items: {}", source, error.what());
        return {};
    }
    if (!object.is_object()) {
        log_warning("Items {} are not a JSON object, so there are no items", source);
        return {};
    }
    std::vector<ItemType> items;
    for (const auto& [key, value] : object.items()) {
        if (items.size() > std::numeric_limits<ItemId>::max()) {
            log_warning("Items {} has more than {} items, so the rest are left out", source,
                        static_cast<std::size_t>(std::numeric_limits<ItemId>::max()) + 1);
            break;
        }
        if (std::optional<ItemType> item = parse_item(key, value, source)) {
            items.push_back(std::move(*item));
        }
    }
    // A JSON object has each key once, as nlohmann::json keeps only the last of keys that repeat.
    return ItemCatalog(std::move(items));
}

ItemCatalog ItemCatalog::load(const std::filesystem::path& data_dir) {
    const std::filesystem::path file = data_dir / kItemsFileName;
    std::string json;
    try {
        json = read_text_file(file);
    } catch (const std::runtime_error& error) {
        log_warning("Can't read the items, so there are none: {}", error.what());
        return {};
    }
    ItemCatalog catalog = parse(json, path_to_utf8(file));
    log_info("Items {}: {} items", path_to_utf8(file), catalog.items().size());
    return catalog;
}

std::optional<ItemId> ItemCatalog::find(std::string_view key) const {
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].key == key) {
            return static_cast<ItemId>(i);
        }
    }
    return std::nullopt;
}

long long to_grams(float kilograms) {
    constexpr double kGramsPerKilogram = 1000.0;
    return std::llround(static_cast<double>(kilograms) * kGramsPerKilogram);
}

std::string format_weight(long long grams) {
    constexpr long long kGramsPerKilogram = 1000;
    const char* sign = grams < 0 ? "-" : "";
    const unsigned long long magnitude =
        grams < 0 ? 0ULL - static_cast<unsigned long long>(grams) : static_cast<unsigned long long>(grams);
    std::string text = std::format("{}{}.{:03}", sign, magnitude / kGramsPerKilogram, magnitude % kGramsPerKilogram);
    // The digit after the point stays, also if it is 0.
    while (text.ends_with('0') && text[text.size() - 2] != '.') {
        text.pop_back();
    }
    return text;
}

std::string describe_item(const ItemType& item, int count) {
    std::string text = std::format("{}{}{}, weight {}", item.name, count > 1 ? std::format(" x{}", count) : "",
                                   item.armor_class > 0 ? std::format(", AC {}", item.armor_class) : "",
                                   format_weight(static_cast<long long>(item.weight) * count));
    if (item.weapon) {
        text += std::format(",\ndamage: {}-{} (per second: {:.1f})", item.weapon->min_damage, item.weapon->max_damage,
                            item.weapon->damage_per_second());
    }
    return text;
}

}  // namespace manifold
