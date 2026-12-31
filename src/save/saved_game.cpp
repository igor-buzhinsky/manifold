#include "save/saved_game.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "level/layout_factory.hpp"
#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"
#include "world/door.hpp"
#include "world/monster.hpp"
#include "world/player.hpp"

namespace manifold {

namespace {

/// Indentation of the JSON, in spaces, so the file can be read and edited by hand.
constexpr int kJsonIndent = 2;

/// The field `name` of a save.
///
/// \throws std::runtime_error if there is no such field.
const nlohmann::json& field(const nlohmann::json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end()) {
        throw std::runtime_error(std::string("save has no ") + name);
    }
    return *found;
}

/// Throws std::runtime_error for a field of a save that has a wrong value.
[[noreturn]] void throw_invalid(const char* name, const nlohmann::json& value, const char* expected) {
    throw std::runtime_error(std::string("save has an invalid ") + name + ", " + value.dump() + ": expected " +
                             expected);
}

/// Whether `value` is an integer from `min` to `max`.
bool is_int_in(const nlohmann::json& value, std::int64_t min, std::int64_t max) {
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

/// Whether `value` is a finite number from `min` to `max`.
bool is_number_in(const nlohmann::json& value, double min, double max) {
    if (!value.is_number()) {
        return false;
    }
    const auto number = value.get<double>();
    return std::isfinite(number) && number >= min && number <= max;
}

/// Reads the portrait of a character of a save: null for none, or an object with a portrait `key` and an `index`.
///
/// \throws std::runtime_error if it is something else.
std::optional<Portrait> parse_portrait(const nlohmann::json& value) {
    if (value.is_null()) {
        return std::nullopt;
    }
    constexpr const char* kExpected = "null or an object with a portrait key and an index";
    if (!value.is_object()) {
        throw_invalid("portrait", value, kExpected);
    }
    const auto key_field = value.find("key");
    const auto index_field = value.find("index");
    if (key_field == value.end() || !key_field->is_string() || index_field == value.end() ||
        !is_int_in(*index_field, 0, std::numeric_limits<AssetIndex>::max())) {
        throw_invalid("portrait", value, kExpected);
    }
    const std::optional<AssetKey> key = parse_asset_key_name(key_field->get<std::string>());
    if (!key || !is_portrait_key(*key)) {
        throw_invalid("portrait", value, kExpected);
    }
    return Portrait{.key = *key, .index = index_field->get<AssetIndex>()};
}

/// Reads the attributes of a character of a save, see attribute_abbreviation().
///
/// \throws std::runtime_error if one is missing or isn't an integer of 0 or more.
Attributes parse_attributes(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("attributes", object, "an object");
    }
    Attributes attributes;
    for (const Attribute attribute : kAllAttributes) {
        const char* name = attribute_abbreviation(attribute);
        const nlohmann::json& value = field(object, name);
        if (!is_int_in(value, 0, std::numeric_limits<int>::max())) {
            throw_invalid(name, value, "an integer of 0 or more");
        }
        attributes.set(attribute, value.get<int>());
    }
    return attributes;
}

/// Reads the key of a spell, see spell_key(), from a save.
///
/// \throws std::runtime_error if it is no key of a spell.
Spell parse_saved_spell(const nlohmann::json& name) {
    const std::optional<Spell> spell = name.is_string() ? parse_spell_key(name.get<std::string>()) : std::nullopt;
    if (!spell) {
        std::string names;
        for (const Spell known : kAllSpells) {
            names += std::string(names.empty() ? "" : " or ") + spell_key(known);
        }
        throw_invalid("spell", name, names.c_str());
    }
    return *spell;
}

/// Reads the spells that a character of a save knows, `known_spells` of `object`, into `character`.
///
/// \throws std::runtime_error if the field is missing or wrong, or names a spell twice.
void parse_known_spells(const nlohmann::json& object, Character& character) {
    const nlohmann::json& known = field(object, "known_spells");
    if (!known.is_array()) {
        throw_invalid("known_spells", known, "an array");
    }
    for (const nlohmann::json& name : known) {
        if (!character.learn(parse_saved_spell(name))) {
            throw_invalid("known spell", name, "each spell at most once");
        }
    }
}

/// Reads a character of the party of a save.
///
/// \throws std::runtime_error if it lacks a field or has a wrong one.
Character parse_character(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("character", object, "an object");
    }
    Character character;
    const nlohmann::json& name = field(object, "name");
    if (!name.is_string() || name.get<std::string>().empty()) {
        throw_invalid("name", name, "a string that isn't empty");
    }
    character.name = name.get<std::string>();
    character.portrait = parse_portrait(field(object, "portrait"));

    const nlohmann::json& gender = field(object, "gender");
    const std::optional<Gender> parsed =
        gender.is_string() ? parse_gender_name(gender.get<std::string>()) : std::nullopt;
    if (!parsed) {
        throw_invalid("gender", gender, "male or female");
    }
    character.gender = *parsed;

    const nlohmann::json& max_hp = field(object, "max_hp");
    if (!is_int_in(max_hp, 1, std::numeric_limits<int>::max())) {
        throw_invalid("max_hp", max_hp, "a positive integer");
    }
    character.max_hp = max_hp.get<int>();

    const nlohmann::json& hp = field(object, "hp");
    if (!is_int_in(hp, 0, character.max_hp)) {
        throw_invalid("hp", hp, "an integer from 0 to max_hp");
    }
    character.hp = hp.get<int>();

    const nlohmann::json& max_stamina = field(object, "max_stamina");
    if (!is_number_in(max_stamina, 0.0, std::numeric_limits<float>::max()) || max_stamina.get<float>() <= 0.0f) {
        throw_invalid("max_stamina", max_stamina, "a positive number");
    }
    character.max_stamina = max_stamina.get<float>();

    const nlohmann::json& stamina = field(object, "stamina");
    if (!is_number_in(stamina, 0.0, character.max_stamina)) {
        throw_invalid("stamina", stamina, "a number from 0 to max_stamina");
    }
    // Saves made before the dead had none may hold some.
    character.stamina = character.dead() ? 0.0f : stamina.get<float>();
    const nlohmann::json& cooldown = field(object, "cooldown");
    if (!is_number_in(cooldown, 0.0, std::numeric_limits<float>::max())) {
        throw_invalid("cooldown", cooldown, "a number of 0 or more");
    }
    character.cooldown = cooldown.get<float>();
    character.attributes = parse_attributes(field(object, "attributes"));
    parse_known_spells(object, character);
    return character;
}

/// Reads the party's mana and the spells in effect from a save.
///
/// \throws std::runtime_error if a field is missing or wrong.
PartyMagic parse_magic(const nlohmann::json& object) {
    PartyMagic magic;
    const nlohmann::json& max_mana = field(object, "max_mana");
    if (!is_number_in(max_mana, 0.0, std::numeric_limits<float>::max()) || max_mana.get<double>() <= 0.0) {
        throw_invalid("max_mana", max_mana, "a positive number");
    }
    magic.max_mana = max_mana.get<float>();

    const nlohmann::json& mana = field(object, "mana");
    if (!is_number_in(mana, 0.0, magic.max_mana)) {
        throw_invalid("mana", mana, "a number from 0 to max_mana");
    }
    magic.mana = mana.get<float>();

    const nlohmann::json& spells = field(object, "spells");
    if (!spells.is_array()) {
        throw_invalid("spells", spells, "an array");
    }
    for (const nlohmann::json& active : spells) {
        if (!active.is_object()) {
            throw_invalid("spell in effect", active, "an object");
        }
        const nlohmann::json& name = field(active, "spell");
        const Spell spell = parse_saved_spell(name);
        if (!spell_fields(spell).duration) {
            throw_invalid("spell", name, "a spell that lasts");
        }
        if (magic.active(spell)) {
            throw_invalid("spell", name, "each spell at most once");
        }
        const nlohmann::json& remaining = field(active, "remaining");
        // The duration of a spell can change in the data files, so a longer time left is only cut, see Game::load().
        if (!is_number_in(remaining, 0.0, std::numeric_limits<float>::max()) || remaining.get<double>() <= 0.0) {
            throw_invalid("remaining", remaining, "a positive number of seconds");
        }
        magic.spells.push_back({.spell = spell, .remaining = remaining.get<float>()});
    }
    return magic;
}

/// Reads the party of a save, or of its progress, from the field `party` of `object`.
///
/// \throws std::runtime_error if it isn't an array of at least one valid character.
std::vector<Character> parse_party(const nlohmann::json& object) {
    const nlohmann::json& party = field(object, "party");
    if (!party.is_array() || party.empty()) {
        throw_invalid("party", party, "an array of at least one character");
    }
    std::vector<Character> characters;
    for (const nlohmann::json& character : party) {
        characters.push_back(parse_character(character));
    }
    return characters;
}

/// Reads the index of the active character of a party of `size` characters from the field `active_character` of
/// `object`, a save or its progress.
///
/// \throws std::runtime_error if it isn't an index of one of them.
std::size_t parse_active_character(const nlohmann::json& object, std::size_t size) {
    const nlohmann::json& active = field(object, "active_character");
    if (!is_int_in(active, 0, static_cast<std::int64_t>(size) - 1)) {
        throw_invalid("active_character", active, "the index of a character of the party");
    }
    return active.get<std::size_t>();
}

/// Reads an array of stacks of items, such as the party's items or those of a chest, see SavedItemStack.
///
/// \param name         The name of the field, for the message of an error.
/// \param of_character Whether the items are those of a character, whose stacks have `equipped`.
/// \throws std::runtime_error if `value` isn't an array of stacks, each an object with a string `item`, a positive
///         integer `count` that an int can hold and, only if `of_character`, a boolean `equipped`.
std::vector<SavedItemStack> parse_item_stacks(const nlohmann::json& value, const char* name,
                                              bool of_character = false) {
    if (!value.is_array()) {
        throw_invalid(name, value, "an array of stacks of items");
    }
    std::vector<SavedItemStack> stacks;
    for (const nlohmann::json& stack : value) {
        if (!stack.is_object()) {
            throw_invalid("stack", stack, "an object");
        }
        const nlohmann::json& item = field(stack, "item");
        if (!item.is_string()) {
            throw_invalid("item", item, "an item key");
        }
        const nlohmann::json& count = field(stack, "count");
        if (!is_int_in(count, 1, std::numeric_limits<int>::max())) {
            throw_invalid("count", count, "a positive integer");
        }
        bool equipped = false;
        if (of_character) {
            const nlohmann::json& is_equipped = field(stack, "equipped");
            if (!is_equipped.is_boolean()) {
                throw_invalid("equipped", is_equipped, "true or false");
            }
            equipped = is_equipped.get<bool>();
        }
        stacks.push_back({.key = item.get<std::string>(), .count = count.get<int>(), .equipped = equipped});
    }
    return stacks;
}

/// The stacks as JSON, see save_to_json(), with `equipped` if they are `of_character`, a character's.
nlohmann::ordered_json item_stacks_to_json(const std::vector<SavedItemStack>& stacks, bool of_character = false) {
    nlohmann::ordered_json json = nlohmann::ordered_json::array();
    for (const SavedItemStack& stack : stacks) {
        json.push_back({{"item", stack.key}, {"count", stack.count}});
        if (of_character) {
            json.back()["equipped"] = stack.equipped;
        }
    }
    return json;
}

/// The finite float of the field `name` of `object`, within [min, max].
///
/// \throws std::runtime_error if there is no such field or it is something else.
float parse_float(const nlohmann::json& object, const char* name, float min = std::numeric_limits<float>::lowest(),
                  float max = std::numeric_limits<float>::max()) {
    const nlohmann::json& value = field(object, name);
    if (!is_number_in(value, min, max)) {
        throw_invalid(name, value, "a finite number in range");
    }
    return value.get<float>();
}

/// Reads an array of `Count` finite floats, such as a position.
///
/// \throws std::runtime_error if the field `name` of `object` is something else.
template <std::size_t Count>
std::array<float, Count> parse_floats(const nlohmann::json& object, const char* name) {
    const nlohmann::json& value = field(object, name);
    if (!value.is_array() || value.size() != Count) {
        throw_invalid(name, value, (std::string("an array of ") + std::to_string(Count) + " numbers").c_str());
    }
    std::array<float, Count> numbers{};
    for (std::size_t i = 0; i < Count; ++i) {
        if (!is_number_in(value[i], std::numeric_limits<float>::lowest(), std::numeric_limits<float>::max())) {
            throw_invalid(name, value, (std::string("an array of ") + std::to_string(Count) + " numbers").c_str());
        }
        numbers.at(i) = value[i].get<float>();
    }
    return numbers;
}

/// Reads the player of the progress of a save.
///
/// \throws std::runtime_error if a field is missing or wrong.
SavedPlayer parse_player(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("player", object, "an object");
    }
    SavedPlayer player;
    const std::array<float, 3> position = parse_floats<3>(object, "position");
    player.position = {position[0], position[1], position[2]};
    // Player::yaw() is below 2 pi, while is_number_in() includes its bounds, so the limit is the float before 2 pi.
    player.yaw = parse_float(object, "yaw", 0.0f, std::nextafter(2.0f * std::numbers::pi_v<float>, 0.0f));
    player.pitch = parse_float(object, "pitch", -Player::kMaxPitch, Player::kMaxPitch);
    player.vertical_speed = parse_float(object, "vertical_speed");
    const std::array<float, 2> velocity = parse_floats<2>(object, "horizontal_velocity");
    player.horizontal_velocity = {velocity[0], velocity[1]};
    const nlohmann::json& on_ground = field(object, "on_ground");
    if (!on_ground.is_boolean()) {
        throw_invalid("on_ground", on_ground, "true or false");
    }
    player.on_ground = on_ground.get<bool>();
    return player;
}

/// Reads the state of a door of the progress of a save.
///
/// \throws std::runtime_error if a field is missing or wrong.
DoorState parse_door(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("door", object, "an object");
    }
    DoorState door;
    door.openness = parse_float(object, "openness", 0.0f, 1.0f);
    const nlohmann::json& target = field(object, "target");
    if (!target.is_number() || (target.get<double>() != 0.0 && target.get<double>() != 1.0)) {
        throw_invalid("target", target, "0 or 1");
    }
    door.target = target.get<float>();
    return door;
}

/// Reads a pile of items of the progress of a save.
///
/// \throws std::runtime_error if a field is missing or wrong, or the pile has no stacks.
SavedItemPile parse_pile(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("pile", object, "an object");
    }
    SavedItemPile pile;
    const std::array<float, 3> center = parse_floats<3>(object, "center");
    pile.center = {center[0], center[1], center[2]};
    pile.items = parse_item_stacks(field(object, "items"), "items");
    if (pile.items.empty()) {
        throw_invalid("items", field(object, "items"), "a non-empty array of stacks of items");
    }
    return pile;
}

/// The names of all types of monsters, e.g. "skeleton or zombie", for errors.
std::string monster_type_names() {
    std::string names;
    for (std::size_t i = 0; i < kMonsterTypes.size(); ++i) {
        if (i > 0) {
            names += i + 1 == kMonsterTypes.size() ? " or " : ", ";
        }
        names += monster_type_name(kMonsterTypes.at(i));
    }
    return names;
}

/// Reads a monster of the progress of a save.
///
/// \throws std::runtime_error if a field is missing or wrong.
SavedMonster parse_monster(const nlohmann::json& object) {
    if (!object.is_object()) {
        throw_invalid("monster", object, "an object");
    }
    SavedMonster monster;
    const nlohmann::json& type = field(object, "type");
    const std::optional<MonsterType> parsed_type =
        type.is_string() ? parse_monster_type(type.get<std::string>()) : std::nullopt;
    if (!parsed_type) {
        throw_invalid("type", type, monster_type_names().c_str());
    }
    monster.type = *parsed_type;
    const std::array<float, 3> position = parse_floats<3>(object, "position");
    monster.position = {position[0], position[1], position[2]};
    const nlohmann::json& hp = field(object, "hp");
    if (!is_int_in(hp, 0, std::numeric_limits<int>::max())) {
        throw_invalid("hp", hp, "a non-negative integer");
    }
    monster.hp = hp.get<int>();
    monster.attack_cooldown = parse_float(object, "attack_cooldown", 0.0f);
    monster.facing = parse_float(object, "facing");
    const nlohmann::json& awake = field(object, "awake");
    if (!awake.is_boolean()) {
        throw_invalid("awake", awake, "true or false");
    }
    monster.awake = awake.get<bool>();
    return monster;
}

/// Reads the items of the characters of a save or its progress, `object`, see SavedGame::character_inventories.
///
/// \param characters How many characters the party has.
/// \throws std::runtime_error if the field is missing or wrong, or has another number of inventories.
std::vector<std::vector<SavedItemStack>> parse_character_inventories(const nlohmann::json& object,
                                                                     std::size_t characters) {
    const nlohmann::json& array = field(object, "character_inventories");
    if (!array.is_array() || array.size() != characters) {
        throw_invalid("character_inventories", array, "an array with an inventory for each character");
    }
    std::vector<std::vector<SavedItemStack>> inventories;
    inventories.reserve(characters);
    for (const nlohmann::json& inventory : array) {
        inventories.push_back(parse_item_stacks(inventory, "character_inventories", true));
    }
    return inventories;
}

/// Reads the progress of a save made in the middle of a level.
///
/// \param level_time The game time at the start of the level, which the progress can't be before.
/// \throws std::runtime_error if a field is missing or wrong.
LevelProgress parse_progress(const nlohmann::json& object, double level_time) {
    if (!object.is_object()) {
        throw_invalid("progress", object, "an object");
    }
    LevelProgress progress;
    const nlohmann::json& time = field(object, "time");
    if (!is_number_in(time, level_time, std::numeric_limits<double>::max())) {
        throw_invalid("progress time", time, "a number not less than the time of the level");
    }
    progress.time = time.get<double>();
    progress.party = parse_party(object);
    progress.active_character = parse_active_character(object, progress.party.size());
    progress.magic = parse_magic(object);
    progress.inventory = parse_item_stacks(field(object, "inventory"), "inventory");
    progress.character_inventories = parse_character_inventories(object, progress.party.size());
    progress.player = parse_player(field(object, "player"));
    const nlohmann::json& doors = field(object, "doors");
    if (!doors.is_array()) {
        throw_invalid("doors", doors, "an array");
    }
    for (const nlohmann::json& door : doors) {
        progress.doors.push_back(parse_door(door));
    }
    const nlohmann::json& chests = field(object, "chests");
    if (!chests.is_array()) {
        throw_invalid("chests", chests, "an array");
    }
    for (const nlohmann::json& chest : chests) {
        progress.chests.push_back(parse_item_stacks(chest, "chest"));
    }
    const nlohmann::json& piles = field(object, "piles");
    if (!piles.is_array()) {
        throw_invalid("piles", piles, "an array");
    }
    for (const nlohmann::json& pile : piles) {
        progress.piles.push_back(parse_pile(pile));
    }
    const nlohmann::json& breath = field(object, "breath");
    if (!breath.is_object()) {
        throw_invalid("breath", breath, "an object");
    }
    progress.breath.air = parse_float(breath, "air", 0.0f);
    progress.breath.drowning_time = parse_float(breath, "drowning_time", 0.0f);
    for (const auto& [name, list] :
         {std::pair{"monsters", &progress.monsters}, std::pair{"added_monsters", &progress.added_monsters}}) {
        const nlohmann::json& monsters = field(object, name);
        if (!monsters.is_array()) {
            throw_invalid(name, monsters, "an array");
        }
        for (const nlohmann::json& monster : monsters) {
            list->push_back(parse_monster(monster));
        }
    }
    return progress;
}

/// Writes a party, its magic and its items into `json`, as save_to_json() does, for a save or its progress.
void add_party(nlohmann::ordered_json& json, const std::vector<Character>& characters, std::size_t active_character,
               const PartyMagic& magic, const std::vector<SavedItemStack>& inventory,
               const std::vector<std::vector<SavedItemStack>>& character_inventories) {
    nlohmann::ordered_json party = nlohmann::ordered_json::array();
    for (const Character& character : characters) {
        nlohmann::ordered_json portrait = nullptr;
        if (character.portrait) {
            portrait = {{"key", std::string(asset_key_name(character.portrait->key))},
                        {"index", character.portrait->index}};
        }
        nlohmann::ordered_json attributes = nlohmann::ordered_json::object();
        for (const Attribute attribute : kAllAttributes) {
            attributes[attribute_abbreviation(attribute)] = character.attributes.of(attribute);
        }
        nlohmann::ordered_json known = nlohmann::ordered_json::array();
        for (const Spell spell : character.known_spells) {
            known.push_back(spell_key(spell));
        }
        party.push_back({
            {"name", character.name},
            {"portrait", std::move(portrait)},
            {"gender", gender_name(character.gender)},
            {"hp", character.hp},
            {"max_hp", character.max_hp},
            {"stamina", character.stamina},
            {"max_stamina", character.max_stamina},
            {"cooldown", character.cooldown},
            {"attributes", std::move(attributes)},
            {"known_spells", std::move(known)},
        });
    }
    json["party"] = std::move(party);
    json["active_character"] = active_character;
    json["mana"] = magic.mana;
    json["max_mana"] = magic.max_mana;
    nlohmann::ordered_json spells = nlohmann::ordered_json::array();
    for (const ActiveSpell& active : magic.spells) {
        spells.push_back({{"spell", spell_key(active.spell)}, {"remaining", active.remaining}});
    }
    json["spells"] = std::move(spells);
    json["inventory"] = item_stacks_to_json(inventory);
    nlohmann::ordered_json inventories = nlohmann::ordered_json::array();
    for (const std::vector<SavedItemStack>& stacks : character_inventories) {
        inventories.push_back(item_stacks_to_json(stacks, true));
    }
    json["character_inventories"] = std::move(inventories);
}

/// The progress of a save as JSON, see save_to_json().
nlohmann::ordered_json progress_to_json(const LevelProgress& progress) {
    nlohmann::ordered_json json = {{"time", progress.time}};
    add_party(json, progress.party, progress.active_character, progress.magic, progress.inventory,
              progress.character_inventories);
    const SavedPlayer& player = progress.player;
    json["player"] = {
        {"position", {player.position.x, player.position.y, player.position.z}},
        {"yaw", player.yaw},
        {"pitch", player.pitch},
        {"vertical_speed", player.vertical_speed},
        {"horizontal_velocity", {player.horizontal_velocity.x, player.horizontal_velocity.y}},
        {"on_ground", player.on_ground},
    };
    nlohmann::ordered_json doors = nlohmann::ordered_json::array();
    for (const DoorState& door : progress.doors) {
        doors.push_back({{"openness", door.openness}, {"target", door.target}});
    }
    json["doors"] = std::move(doors);
    nlohmann::ordered_json chests = nlohmann::ordered_json::array();
    for (const std::vector<SavedItemStack>& chest : progress.chests) {
        chests.push_back(item_stacks_to_json(chest));
    }
    json["chests"] = std::move(chests);
    nlohmann::ordered_json piles = nlohmann::ordered_json::array();
    for (const SavedItemPile& pile : progress.piles) {
        piles.push_back(
            {{"center", {pile.center.x, pile.center.y, pile.center.z}}, {"items", item_stacks_to_json(pile.items)}});
    }
    json["piles"] = std::move(piles);
    json["breath"] = {{"air", progress.breath.air}, {"drowning_time", progress.breath.drowning_time}};
    for (const auto& [name, list] :
         {std::pair{"monsters", &progress.monsters}, std::pair{"added_monsters", &progress.added_monsters}}) {
        nlohmann::ordered_json monsters = nlohmann::ordered_json::array();
        for (const SavedMonster& monster : *list) {
            nlohmann::ordered_json entry = nlohmann::ordered_json::object();
            entry["type"] = std::string(monster_type_name(monster.type));
            entry["position"] = {monster.position.x, monster.position.y, monster.position.z};
            entry["hp"] = monster.hp;
            entry["attack_cooldown"] = monster.attack_cooldown;
            entry["facing"] = monster.facing;
            entry["awake"] = monster.awake;
            monsters.push_back(std::move(entry));
        }
        json[name] = std::move(monsters);
    }
    return json;
}

}  // namespace

const char* save_file_name(SaveKind kind) {
    switch (kind) {
        case SaveKind::kProgress:
            return "save.json";
        case SaveKind::kLevelStart:
            return "save_level_start.json";
    }
    return "save.json";
}

std::string save_to_json(const SavedGame& save) {
    nlohmann::ordered_json json = {
        {"version", kSaveFormatVersion},
        {"seed", save.seed},
        {"level_number", save.level_number},
        {"time", save.time},
    };
    add_party(json, save.party, save.active_character, save.magic, save.inventory, save.character_inventories);
    if (save.layout) {
        json["layout"] = std::string(layout_name(*save.layout));
    }
    if (save.progress) {
        json["progress"] = progress_to_json(*save.progress);
    }
    return json.dump(kJsonIndent) + "\n";
}

SavedGame parse_saved_game(std::string_view json) {
    nlohmann::json object;
    try {
        object = nlohmann::json::parse(json);
    } catch (const nlohmann::json::parse_error& error) {
        throw std::runtime_error(std::string("save is not valid JSON: ") + error.what());
    }
    if (!object.is_object()) {
        throw std::runtime_error("save is not a JSON object");
    }
    // A number with a fraction would be read as an integer without it, so the types are checked first.
    const nlohmann::json& version = field(object, "version");
    if (!version.is_number_integer() || version.get<std::int64_t>() != kSaveFormatVersion) {
        throw std::runtime_error("save has version " + version.dump() + ", but only version " +
                                 std::to_string(kSaveFormatVersion) + " can be read");
    }

    SavedGame save;
    const nlohmann::json& seed = field(object, "seed");
    if (!seed.is_number_unsigned()) {
        throw_invalid("seed", seed, "a non-negative integer");
    }
    save.seed = seed.get<std::uint64_t>();

    const nlohmann::json& level_number = field(object, "level_number");
    if (!level_number.is_number_unsigned() ||
        level_number.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        throw_invalid("level_number", level_number, "a non-negative integer");
    }
    save.level_number = level_number.get<int>();

    const nlohmann::json& time = field(object, "time");
    if (!time.is_number() || !std::isfinite(time.get<double>()) || time.get<double>() < 0.0) {
        throw_invalid("time", time, "a non-negative number");
    }
    save.time = time.get<double>();

    save.party = parse_party(object);
    save.active_character = parse_active_character(object, save.party.size());
    save.magic = parse_magic(object);

    save.inventory = parse_item_stacks(field(object, "inventory"), "inventory");
    save.character_inventories = parse_character_inventories(object, save.party.size());

    if (const auto layout = object.find("layout"); layout != object.end()) {
        if (layout->is_string()) {
            save.layout = parse_layout_name(layout->get<std::string>());
        }
        if (!save.layout) {
            throw_invalid("layout", *layout, "debug or rooms");
        }
    }
    if (const auto progress = object.find("progress"); progress != object.end()) {
        save.progress = parse_progress(*progress, save.time);
    }
    return save;
}

void write_save_file(const std::filesystem::path& path, const SavedGame& save) {
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << save_to_json(save);
        file.close();
        if (!file) {
            throw std::runtime_error("can't write " + path_to_utf8(temporary));
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("can't replace " + path_to_utf8(path) + ": " + error.message());
    }
}

SavedGame read_save_file(const std::filesystem::path& path) {
    const std::string text = read_text_file(path);
    try {
        return parse_saved_game(text);
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(path_to_utf8(path) + ": " + error.what());
    }
}

}  // namespace manifold
