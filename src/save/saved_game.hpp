#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "level/level.hpp"
#include "party/drowning.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "world/door.hpp"
#include "world/monster.hpp"

namespace manifold {

/// Which of the two saves: the game as it was at the last autosave or exit, or at the start of its level.
enum class SaveKind : std::uint8_t {
    kProgress,    ///< `save.json`: the level as it was, with LevelProgress, see Game::progress_save().
    kLevelStart,  ///< `save_level_start.json`: the start of the level, see Game::level_start_save().
};

/// The name of the file of a save in the game's directory for user data: `save.json` or `save_level_start.json`.
const char* save_file_name(SaveKind kind);

/// The player in a save made in the middle of a level, see Player.
struct SavedPlayer {
    glm::vec3 position{0.0f};             ///< The point between the feet, see Player::position().
    float yaw = 0.0f;                     ///< See Player::yaw(), within [0, 2 pi).
    float pitch = 0.0f;                   ///< See Player::pitch(), within [-Player::kMaxPitch, Player::kMaxPitch].
    float vertical_speed = 0.0f;          ///< See Player::vertical_speed().
    glm::vec2 horizontal_velocity{0.0f};  ///< See Player::horizontal_velocity().
    bool on_ground = false;               ///< See Player::on_ground().

    bool operator==(const SavedPlayer&) const = default;
};

/// A stack of items in a save, see ItemStack: the key of the kind of its items, see ItemType::key, which, unlike
/// ItemId, stays right when items are added to the item file, and how many items it has.
struct SavedItemStack {
    std::string key;
    int count = 1;          ///< At least 1.
    bool equipped = false;  ///< See ItemStack::equipped. Kept only for stacks of characters.

    bool operator==(const SavedItemStack&) const = default;
};

/// A pile of items on the floor in a save, see ItemPile.
struct SavedItemPile {
    glm::vec3 center{0.0f};             ///< See ItemPile::center.
    std::vector<SavedItemStack> items;  ///< Its stacks, in order, at least one.

    bool operator==(const SavedItemPile&) const = default;
};

/// A monster in a save made in the middle of a level, see Monster.
struct SavedMonster {
    MonsterType type = MonsterType::kSkeleton;  ///< What it is, see Monster::type.
    glm::vec3 position{0.0f};                   ///< The point between its feet, see Monster::position.
    int hp = 0;                                 ///< Its hit points, 0 or more, see Monster::hp.
    /// How long until it can attack again, in seconds, 0 or more, see Monster::attack_cooldown.
    float attack_cooldown = 0.0f;
    float facing = 0.0f;  ///< Where it faces, in radians, see Monster::facing.
    bool awake = true;    ///< Whether it is awake, see Monster::awake.

    bool operator==(const SavedMonster&) const = default;
};

/// What changed in a level since its start, for a save made in the middle of it, see SavedGame::progress.
struct LevelProgress {
    double time = 0.0;             ///< Game time when the save was made, in seconds, see Game::time().
    std::vector<Character> party;  ///< The party when the save was made, see SavedGame::party.
    /// The active character when the save was made, see SavedGame::active_character.
    std::size_t active_character = 0;
    PartyMagic magic;  ///< The party's mana and spells when the save was made, see SavedGame::magic.
    std::vector<SavedItemStack> inventory;  ///< The party's items, see SavedGame::inventory.
    /// The items of each character of `party`, see SavedGame::character_inventories.
    std::vector<std::vector<SavedItemStack>> character_inventories = {};  // NOLINT(readability-redundant-member-init)
    SavedPlayer player;                                                   ///< Where the player was and how they moved.
    /// The state of each door of World::doors(), in the same order, see Game::doors().
    std::vector<DoorState> doors;
    /// The items of each chest of World::chests(), in the same order, see Game::chest_inventories().
    std::vector<std::vector<SavedItemStack>> chests;
    /// The piles of items on the floor that have items, in order, see Game::item_piles().
    // Without the initializer, GCC warns about progress that leaves it out.
    std::vector<SavedItemPile> piles = {};  // NOLINT(readability-redundant-member-init)
    /// The party's breath, see Game::breath().
    Breath breath = {};  // NOLINT(readability-redundant-member-init)
    /// Each monster of Level::monsters, in the same order, see Game::monsters().
    std::vector<SavedMonster> monsters = {};  // NOLINT(readability-redundant-member-init)
    /// The monsters added to those of the level, e.g. by the spawn_monster console command, in the order they were
    /// added, see Monsters::add().
    std::vector<SavedMonster> added_monsters = {};  // NOLINT(readability-redundant-member-init)

    bool operator==(const LevelProgress&) const = default;
};

/// What a save holds: enough to start the saved level again, from its start, and, for a save made in the middle of the
/// level, what changed in it since then.
///
/// The level isn't stored but generated again from its seed, so a save made by another version of the game can
/// give another level, if level generation changed.
struct SavedGame {
    std::uint64_t seed = 0;  ///< The seed the level was generated from, see Game::seed().
    int level_number = 0;    ///< How many levels came before it, see Game::level_number().
    /// The layout if it was given rather than chosen from the seed, see generate_level(). Only a first level can
    /// have one, given on the command line.
    std::optional<LayoutKind> layout;
    double time = 0.0;  ///< Game time at the start of the level, in seconds, see Game::time().
    /// The party at the start of the level, see Game::party(). It isn't made again from the seed, so it is kept even
    /// if the number of portraits changes, though a character shows another portrait if the files of its portrait's
    /// key change.
    std::vector<Character> party;
    /// The index in `party` of the active character at the start of the level, see Game::active_character().
    std::size_t active_character = 0;
    /// The party's mana and the spells in effect at the start of the level, see Game::magic().
    PartyMagic magic;
    /// The stacks of items that the party carried at the start of the level, in order, see Game::inventory().
    // Without the initializer, GCC warns about saves that leave it out.
    std::vector<SavedItemStack> inventory = {};  // NOLINT(readability-redundant-member-init)
    /// The stacks of items that each character of `party` carried at the start of the level, in the same order, see
    /// Game::character_inventories().
    std::vector<std::vector<SavedItemStack>> character_inventories = {};  // NOLINT(readability-redundant-member-init)
    /// For a save made in the middle of the level, see SaveKind::kProgress, the state of the level and the party when
    /// it was made, which Game::load() restores after starting the level. A save without it, such as one made by an
    /// older version of the game, starts the level from its start.
    // Without the initializer, GCC warns about saves that leave it out.
    std::optional<LevelProgress> progress = std::nullopt;  // NOLINT(readability-redundant-member-init)

    bool operator==(const SavedGame&) const = default;
};

/// The version of the save format that save_to_json() writes and parse_saved_game() reads.
///
/// Increase it when the fields or their meaning change, e.g. when a field is added or level generation from a seed
/// changes, so older saves are refused instead of being read wrong or giving other levels. Older formats aren't read,
/// see AGENTS.md.
inline constexpr int kSaveFormatVersion = 14;

/// Writes a save as JSON: an object with `version` (kSaveFormatVersion), `seed`, `level_number`, `time`, `party`,
/// `active_character` (its index in `party`), `mana`, `max_mana`, `known_spells`, `spells`, `inventory`,
/// `character_inventories`, only if the layout was given, `layout` with its name, see layout_name(), and only if the
/// save has SavedGame::progress, `progress`.
///
/// `party` is an array with an object for each character: `name`, `portrait` (null for none, otherwise an object with
/// the `key` of the portrait, see asset_key_name(), and its `index` among the files of the key), `gender` (see
/// gender_name()), `hp`, `max_hp`, `stamina` (0 for a dead character; a valid one above 0 is read as 0), `max_stamina`,
/// `cooldown` (see Character::cooldown) and `attributes` (an object with the value of each attribute by its
/// attribute_abbreviation(), e.g. `STR`). `known_spells` is an array of the keys of PartyMagic::known, see spell_key().
/// `spells` is an array with an object for each spell in effect, in the order of PartyMagic::spells: `spell` (see
/// spell_key()) and `remaining` (seconds). `inventory` is an array of the keys of the party's stacks of items, see
/// SavedGame::inventory, each an object with the `item` key and the `count` of items. `character_inventories` is an
/// array with such an array for each character of `party`, whose stacks also have `equipped`, true or false, see
/// ItemStack::equipped.
///
/// `progress` is an object with `time`, `party`, `active_character`, `mana`, `max_mana`, `known_spells`, `spells`,
/// `inventory` and `character_inventories` as above, `player` (an object with `position` [x, y, z], `yaw`, `pitch`,
/// `vertical_speed`, `horizontal_velocity` [x, y] and `on_ground`), `doors` (an array with an object of `openness` and
/// `target` for each door), `chests` (an array with an array of stacks of items for each chest, as in `inventory`),
/// `piles` (an array with an object for each pile of items on the floor: its `center` [x, y, z] and its `items`, stacks
/// as in `inventory`), `breath` (an object with `air` and `drowning_time`, see Breath), `monsters` (an array with an
/// object of `type`, `position` [x, y, z], `hp`, `attack_cooldown`, `facing` and `awake` for each monster) and
/// `added_monsters` (the same for each added monster).
std::string save_to_json(const SavedGame& save);

/// Reads a save written by save_to_json().
///
/// \throws std::runtime_error if `json` is not valid JSON, has another version, or lacks a field or has a wrong one,
///         such as a negative level number or an unknown layout. A party must have at least one character, and each a
///         string `name` that isn't empty, a positive `max_hp`, an `hp` from 0 to it, the same for
///         `max_stamina` and `stamina`, a `cooldown` of 0 or more, which Game::load() cuts to
///         PartyConfig::action_cooldown, all `attributes` as integers of 0
///         or more, and a portrait that is null or of a portrait key with a non-negative index, which may be beyond the
///         files of the key, see AssetMapping::path(). `active_character` must be an index of one of them. `max_mana`
///         must be positive and `mana` from 0 to it. `known_spells` must name each spell at most once, by its key. Each
///         spell in effect must be one of kAllSpells (not necessarily one that the party knows), last (see
///         SpellFields::duration), appear at most once, and have a positive `remaining` time, which Game::load() cuts
///         to the spell's duration. `inventory` must be an array of stacks, each with a string `item` and a positive
///         `count`, and `character_inventories` an array of as many such arrays, whose stacks have a boolean `equipped`
///         too, as the party has characters. `progress` is optional, but if it is there, it must have all its fields,
///         with the same checks, a `time` not before the level's, finite numbers for the player, a `pitch` within the
///         limits of Player::pitch() and a `yaw` within [0, 2 pi), doors with an `openness` from 0 to 1 and a `target`
///         of 0 or 1, piles with at least one stack, and a `breath` with a non-negative `air` and `drowning_time`,
///         which Game::load() cuts to DrowningConfig::breath. A monster must have a `type` named by
///         monster_type_name(), a finite `position`, an `hp` of 0 or more, an `attack_cooldown` of 0 or more, which
///         Game::load() cuts to MonsterStats::attack_interval of the monster's type, a finite `facing` and a boolean
///         `awake`. Unknown fields are ignored.
SavedGame parse_saved_game(std::string_view json);

/// Writes a save file, replacing the old one.
///
/// The file is first written next to `path`, with `.tmp` appended, and then renamed, so a game that stops while
/// saving keeps the old save.
///
/// \throws std::runtime_error if the file can't be written.
void write_save_file(const std::filesystem::path& path, const SavedGame& save);

/// Reads a save file written by write_save_file().
///
/// \throws std::runtime_error if the file can't be read, e.g. if it doesn't exist, or if parse_saved_game() fails.
SavedGame read_save_file(const std::filesystem::path& path);

}  // namespace manifold
