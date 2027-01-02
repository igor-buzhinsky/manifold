#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "party/attributes.hpp"
#include "party/spells.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"

namespace manifold {

/// The gender of a character, which chooses the portraits it can have, see make_party().
enum class Gender : std::uint8_t {
    kMale,
    kFemale,
};

/// The name of a gender, as saves store it and the `party` command shows it: `male` or `female`.
const char* gender_name(Gender gender);

/// The gender named by gender_name(), or nothing if `name` names none.
std::optional<Gender> parse_gender_name(std::string_view name);

/// A portrait of a character: one of the files of a portrait key in the asset mapping.
struct Portrait {
    /// AssetKey::kMalePortraits, AssetKey::kFemalePortraits or AssetKey::kAnyPortraits.
    AssetKey key = AssetKey::kAnyPortraits;
    AssetIndex index = 0;  ///< Which file of the key.

    bool operator==(const Portrait&) const = default;
};

/// Whether `key` is one of portraits: AssetKey::kMalePortraits, AssetKey::kFemalePortraits or AssetKey::kAnyPortraits.
bool is_portrait_key(AssetKey key);

/// A member of the party.
struct Character {
    /// The full name, a given name and a surname, see name_characters(), or empty for a character not named yet.
    // Without the initializer, GCC warns about characters that leave it out, such as those of tests.
    std::string name = {};  // NOLINT(readability-redundant-member-init)
    /// The portrait, or nothing if the character has none, see make_party().
    std::optional<Portrait> portrait;
    Gender gender = Gender::kMale;
    int hp = 0;      ///< Current hit points, from 0 to `max_hp`.
    int max_hp = 0;  ///< Hit points when unhurt, positive.
    /// Current stamina, from 0 to `max_stamina`, which running, jumping, swimming, being under water, striking and
    /// drowning use up, see StaminaConfig, WeaponStats::stamina_cost() and apply_drowning_damage(). Unlike a character
    /// without hit points, one without stamina is alive, but can't strike, and the party can't run or jump. A dead
    /// character has none.
    float stamina = 0.0f;
    float max_stamina = 0.0f;  ///< Stamina when rested, positive.
    /// Seconds of game time until the character can act again, e.g. cast a spell or strike, 0 or more, see
    /// PartyConfig::action_cooldown and WeaponStats::cooldown.
    float cooldown = 0.0f;
    /// Strength, dexterity and so on, see random_attributes().
    // Without the initializer, GCC warns about characters that leave it out, such as those of tests.
    Attributes attributes = Attributes();  // NOLINT(readability-redundant-member-init)
    /// The spells that the character knows, and so can cast, each once, in the order of kAllSpells, see learn() and
    /// give_starting_spells().
    // Without the initializer, GCC warns about characters that leave it out, such as those of tests.
    std::vector<Spell> known_spells = {};  // NOLINT(readability-redundant-member-init)

    /// The part of `max_hp` that is left, from 0 to 1. A character without `max_hp` has none left.
    float hp_fraction() const;
    /// The part of `max_stamina` that is left, from 0 to 1. A character without `max_stamina` has none left.
    float stamina_fraction() const;
    /// Whether the character is dead: it has no hit points left. Its portrait is then gray, and once all characters of
    /// the party are dead, the game is over, see party_defeated().
    bool dead() const { return hp <= 0; }
    /// Whether the character is alive, but can't act yet, see `cooldown`. Its portrait is then dimmed.
    bool on_cooldown() const { return !dead() && cooldown > 0.0f; }
    /// Whether the character can act, and so can be made the active one: it is alive and not on cooldown.
    bool ready() const { return !dead() && cooldown <= 0.0f; }
    /// Whether the character knows `spell`, see `known_spells`.
    bool knows(Spell spell) const;
    /// Lets the character know `spell`, keeping `known_spells` in the order of kAllSpells.
    ///
    /// \return False, with nothing changed, if the character already knows it.
    bool learn(Spell spell);

    bool operator==(const Character&) const = default;
};

/// Whether all characters of `party` are dead, see Character::dead(), so that the game is over. A party without
/// characters isn't.
bool party_defeated(std::span<const Character> party);

/// Deals `damage` to `character`, whose `defense` may reduce it, see reduce_damage(): takes what is left of it from the
/// hit points, down to 0. All damage to characters is dealt by this function or by the one below. A dead character,
/// see Character::dead(), takes none and draws no random number.
///
/// \param rng Random numbers for the defense, see reduce_damage() for when one is drawn.
/// \return The damage dealt, after the defense, also beyond the hit points that the character had left: 0 for a dead
///         character, and for a damage that the defense took all of.
int apply_damage(Character& character, const Damage& damage, const Defense& defense, Rng& rng);

/// Deals `damage` to `character` in full, as apply_damage() above does for a character without defense: only for
/// damage of a kind that no defense reduces, such as that of falling and drowning, see armor_reduces(), so that nothing
/// gets past the armor by mistake.
///
/// \return The damage dealt, also beyond the hit points that the character had left: 0 for a dead character.
/// \throws std::invalid_argument if armor reduces damage of its kind.
int apply_damage(Character& character, const Damage& damage);

/// Heals `character` by `hp` hit points, up to its Character::max_hp. All healing of characters is done by this
/// function. A dead character stays dead, and one with Character::max_hp or more keeps what it has.
///
/// \param hp How many hit points, 0 or more.
/// \return The hit points regained.
int heal(Character& character, int hp);

/// Heals each living character of `party` by `hp` hit points, see heal().
///
/// \param party The characters.
/// \param hp    How many hit points, 0 or more.
void heal_party(std::span<Character> party, int hp);

/// Shortens the Character::cooldown of each character of `party` by `dt` seconds of game time, down to 0.
void advance_cooldowns(std::span<Character> party, float dt);

/// Which way to go through the characters of the party or the tabs of a screen, beginning again at the other end.
enum class Cycle : std::uint8_t {
    kForward,   ///< To the next one, as Tab does.
    kBackward,  ///< To the previous one, as Shift+Tab does.
};

/// The first character of `party` after `index` who can act, see Character::ready(), going on with the first character
/// after the last one, as Tab does, or with Cycle::kBackward, the first before `index`, going on with the last one, as
/// Shift+Tab does.
///
/// \return Its index, or nothing if no character but maybe `index` itself can act.
std::optional<std::size_t> next_ready_character(std::span<const Character> party, std::size_t index,
                                                Cycle cycle = Cycle::kForward);

/// The character who becomes the active one once character `index` has acted or died: next_ready_character(), or if
/// there is none, the living character with the least Character::cooldown, which may be `index` itself. Of several, the
/// first after `index`.
///
/// \return Its index, or `index` if all are dead.
std::size_t next_active_character(std::span<const Character> party, std::size_t index);

/// The lists that the names of characters are drawn from, see name_characters().
struct NameConfig {
    std::vector<std::string> male = {"Ambrose", "Lazarus", "Thaddeus"};  ///< Given names of male characters.
    std::vector<std::string> female = {"Agatha", "Hester", "Lavinia"};   ///< Given names of female characters.
    std::vector<std::string> other = {"Lark"};  ///< Given names of characters of either gender.
    /// Surnames, which may also be epithets such as "the Forgotten".
    std::vector<std::string> surnames = {"Sorrowcrow", "Mothgrave", "the Forgotten"};
    /// Most characters of a full name, with the space between its parts. Longer names are drawn only if none fits, and
    /// the player can't type longer ones, see RenameDialog.
    std::size_t max_length = 24;
};

/// `name` without spaces at its ends, and with one space where it has several in a row, as the names of NameConfig are.
/// Empty if it has only spaces.
std::string clean_name(std::string_view name);

/// Settings for a new party.
struct PartyConfig {
    std::size_t size = 3;  ///< How many characters it has.
    int max_hp = 100;      ///< Hit points of each character, positive.
    /// Stamina of each character, which starts rested, positive. A loaded party keeps the maximum of its save.
    float max_stamina = 100.0f;
    /// How long a character can't act after casting a spell, in seconds of game time, 0 or more, see
    /// Character::cooldown. After a strike, it is the WeaponStats::cooldown of the weapon.
    float action_cooldown = 2.0f;
    /// Where the names of the characters come from.
    // Without the initializer, GCC warns about configurations that leave it out, such as those of tests.
    NameConfig names = {};  // NOLINT(readability-redundant-member-init)
    /// How the attributes of the characters are chosen.
    AttributeConfig attributes = {};  // NOLINT(readability-redundant-member-init)
    /// The keys of the items that each character of a new party carries, see ItemType::key, in order. A key that comes
    /// several times gives as many items. Those that can be equipped are, one in each slot. None by default, since the
    /// catalog of the items is empty by default too.
    // Without the initializer, GCC warns about configurations that leave it out, such as those of tests.
    std::vector<std::string> starting_items = {};  // NOLINT(readability-redundant-member-init)
    /// The most that the items of the party and all its characters may weigh together, without what is equipped, in
    /// kilograms, positive, see Game::storage_weight().
    float max_weight = 500.0f;
    /// The most that the items that a character has equipped may weigh, in kilograms, positive, see equip().
    float max_equipped_weight = 50.0f;
};

/// Gives a random name to each character of `party` that has none (an empty Character::name).
///
/// A name is a given name of the character's gender or of NameConfig::other, a space and a surname, each pair of a
/// given name and a surname that is at most NameConfig::max_length characters long being equally likely, so that the
/// two are drawn independently but for the length. If no pair is that short, one of the shortest pairs is drawn, after
/// a warning, one for all characters. A given name or a surname that another character of the party has is used only if
/// nothing else fits. An empty list leaves its part out.
///
/// \param party  The characters, some of which may have names already.
/// \param names  The lists of names.
/// \param random Random numbers for the choices.
void name_characters(std::span<Character> party, const NameConfig& names, Rng& random);

/// Makes a party of new, unhurt and rested characters, each with another portrait chosen at random among the files of
/// the portrait keys of the asset mapping, a random name, see name_characters(), and random attributes, see
/// random_attributes().
///
/// The choices depend only on `seed`, `config` and how many files the portrait keys have. Each character gets the
/// gender of its portrait's key, or a random one for AssetKey::kAnyPortraits. If there are fewer portraits than
/// characters, a warning is logged, and the last characters get no portrait and a random gender. If the attributes have
/// no room for all random points, a warning is logged, and the rest of the points are left out. The attributes depend
/// only on `seed` and AttributeConfig, not on the portraits and names.
///
/// \param portraits How many files each key has, see AssetMapping::counts(). Only the portrait keys are used.
/// \param config    How many characters to make, their hit points and stamina, the lists of their names and how their
///                  attributes are chosen.
/// \param seed      Seed of the random choices.
std::vector<Character> make_party(const AssetCounts& portraits, const PartyConfig& config, std::uint64_t seed);

/// Lets the characters of `party`, a new one, know the spells that they start with: each spell is given to
/// SpellType::known_at_start_by different characters chosen at random, or to all if the party has no more.
///
/// The spells are spread evenly: if the characters know equally many before, or numbers that differ by 1, no one knows
/// 2 or more spells more than another afterwards. For that, each spell goes to the characters who know the fewest so
/// far, chosen at random among equals. The spells are given in a random order, so that no two of them are more likely
/// than others to go to the same character.
///
/// \param party  The characters, who know none of the spells yet.
/// \param config The spells.
/// \param random Random numbers for the choices.
void give_starting_spells(std::span<Character> party, const MagicConfig& config, Rng& random);

}  // namespace manifold
