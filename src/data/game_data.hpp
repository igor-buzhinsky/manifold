#pragma once

#include <filesystem>
#include <stdexcept>
#include <string_view>

#include "game.hpp"
#include "level/layout_factory.hpp"
#include "party/spells.hpp"
#include "render/lighting.hpp"

namespace manifold {

// The settings of the game that are read from the files of its data directory (see kDataDirName), so that they can be
// tuned without building the game again. Unlike the items (see ItemCatalog), these files must be complete and right:
// every field must be there, with a value of the right type and range, and no field may be unknown, so that a typo
// can't leave a value unchanged unnoticed. The structs keep defaults in code, which tests use; the game and the
// movement simulation use the files.

/// Name of the file of the spells: their names, descriptions, levels, costs, durations and effect strengths,
/// and how many characters of a new party know them, see parse_spells().
inline constexpr std::string_view kSpellsFileName = "spells.json";
/// Name of the file of the settings of the level layouts, see parse_level_layouts().
inline constexpr std::string_view kLevelLayoutsFileName = "level_layouts.json";
/// Name of the file of the other constants: of the player, the party, the objects of levels and the lights, see
/// parse_constants().
inline constexpr std::string_view kConstantsFileName = "constants.json";

/// A data file that is missing, isn't valid JSON, or has a field that is missing, unknown or wrong. Its message lists
/// all problems found, one per line, each with the file.
class GameDataError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Reads the spells from the text of kSpellsFileName into `magic`: an object with a field for each spell, named by
/// spell_key(), whose value is an object with `name` and `description` (strings that aren't empty), `level` (a positive
/// integer, see SpellType::level), `cost` (mana, 0 or more), `known_at_start_by` (an integer from 0 to 6, see
/// SpellType::known_at_start_by), and the numbers of spell_fields(): `duration` (seconds, positive) for a spell that
/// lasts, and `effect_strength` (a positive integer) for one with an effect strength, e.g. `{"candlelight": {"name":
/// "Candlelight", "description": "...", "level": 1, "cost": 5, "known_at_start_by": 3, "duration": 60}, ...}`. A spell
/// has neither of the two if spell_fields() doesn't name it. The description of a spell with an effect strength must
/// tell it with kEffectStrengthPlaceholder, and descriptions have no other braces.
///
/// \param source Where the text comes from, e.g. the file's path, for the messages.
/// \throws GameDataError if a spell or a field is missing, unknown or wrong. Then `magic` may be partly changed.
void parse_spells(std::string_view json, std::string_view source, MagicConfig& magic);

/// Reads the settings of the layouts from the text of kLevelLayoutsFileName into `level`: an object with `rooms` and
/// `debug`, each an object with `probability` (see LevelConfig) and the fields of RoomLayoutConfig or
/// DebugLayoutConfig by their names, e.g. `{"rooms": {"probability": 1, "grid_width": 80, ...}, "debug": {...}}`.
///
/// Besides the type and range of each field, it checks that the smallest of a range isn't above its largest (such as
/// `min_holes` and `max_holes`), that `min_ramps` isn't above `min_holes`, that the largest room fits into the grid
/// with its walls, that the debug level isn't empty, and that not all probabilities are 0. Counts and attempts have
/// upper limits (1000 and 1000000), and the debug level must lie within 10 km of the origin and get at most 1000
/// torches, so that a typo can't take all memory or time. load_game_data() also generates a level of each layout,
/// which finds most of the rest.
///
/// \throws GameDataError if a field is missing, unknown or wrong. Then `level` may be partly changed.
void parse_level_layouts(std::string_view json, std::string_view source, LevelConfig& level);

/// Reads the other constants from the text of kConstantsFileName into `game` and `lights`: an object with
/// - `player`: `radius`, `height` and `eye_depth` (metres, see PlayerParams), `walk_speed` and `run_speed` (metres
///   per second), `turn_speed` and `look_speed` (degrees per second, unlike GameConfig), `jump_height` (metres) and
///   `max_snap_slope`, see GameConfig;
/// - `party`: `size`, `max_hp` and `max_stamina`, see PartyConfig, `max_mana` and `mana_regeneration` (per second), see
///   MagicConfig, `attributes` with `base`, `random_points` and `max_initial` (integers from 0 to 1000), see
///   AttributeConfig, `starting_items`, an array of keys of items, `max_weight` and `max_equipped_weight` (kilograms,
///   up to 1000000), see PartyConfig, and `names` with `max_length` and the arrays `male`, `female`, `other` and
///   `surnames`, see NameConfig, whose names are printable ASCII, without spaces at their ends or two in a row;
/// - `stamina`: `regeneration`, `run_cost`, `swim_cost`, `float_cost` and `underwater_cost` (per second),
///   `jump_cost`, `strike_cost`, `min_to_start_running` and `min_to_jump`, see StaminaConfig;
/// - `level_objects`: `torch_flames`, an object with the weights `orange`, `blue` and `green`, and
///   `golden_chest_chance`, see LevelObjectChances, and `wooden_chest` and `golden_chest`, each an object with the
///   fields of ContainerLoot, see ChestLoot;
/// - `item_piles`: `drop_distance` (metres), `bags` with an object of `size` (metres) and `min_weight` (kilograms) for
///   each name of kBagSizeNames, `bag_texels_per_metre`, `same_floor_height` and `max_drop_depth` (metres), see
///   ItemPileConfig;
/// - `lighting`: `candlelight` with `color` (an array of 3 numbers, linear RGB), `intensity` and `range`, the
///   player's light of LightSettings; `torch` and `exit`, each with `intensity` and `range`; `fade_distance`; and
///   `level_ambient` with `chance` and `luminance`, see LevelAmbientConfig; and `ambient_occlusion` with `enabled`,
///   `radius`, `strength`, `bias`, `samples` (1 to 64) and `divisor` (1 to 8), see AmbientOcclusionSettings.
///
/// Besides the type and range of each field, it checks that the walk isn't faster than the run, that rested
/// characters can start to run and can jump, that the smallest of a range of the loot isn't above its largest, that
/// each size of bags is larger and for heavier items than the one before, from a weight of 0, that a drop puts its pile
/// closer to the player than the player's radius and may be as deep as that and the radius together, that not all torch
/// flames have a weight of 0, that there are surnames and given names for each gender, that the attributes' `base`
/// isn't above their `max_initial`, and that they have room for all random points. A party has at most 6 characters,
/// which the HUD has room for, the ranges of lights are at least 0.1 m, and the draws of loot at most 1000. A loot
/// whose largest total is below its dearest item only gets a warning, see check_container_loot().
///
/// \throws GameDataError if a field is missing, unknown or wrong. Then `game` and `lights` may be partly changed.
void parse_constants(std::string_view json, std::string_view source, GameConfig& game, LightSettings& lights);

/// The settings of the game from its data files, see load_game_data().
struct GameData {
    /// Settings of a new game. Its `level.assets` are not set, since they come from the asset mapping.
    GameConfig game;
    LightSettings lights;  ///< The lights as they are at the start, before the debug overlay changes them.
};

/// Reads all data files of `data_dir`: the items (see ItemCatalog::load(), which only warns about problems),
/// kSpellsFileName, kLevelLayoutsFileName and kConstantsFileName. Then it checks the settings of several files that
/// must fit together: the player must be lower than a layer of rooms, the party's mana must pay for every spell, a
/// party must have at least as many characters as should know each spell (SpellType::known_at_start_by), and the
/// party's starting items must be among the items that were read, and light enough to be carried and equipped.
/// Last, it checks that each layout can generate a level, with the seed 1 and the player's radius as the clearance,
/// since some settings only fail together, such as tiles too small for the player. Settings that fail only for some
/// seeds, such as too few `max_plan_attempts`, can still pass, and stop the game later when such a level is generated.
///
/// \throws GameDataError with all problems of all files if one is missing or has a problem, or a layout can't generate
///         a level.
GameData load_game_data(const std::filesystem::path& data_dir);

}  // namespace manifold
