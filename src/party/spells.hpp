#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "world/damage.hpp"

namespace manifold {

/// A spell that the party can cast. A spell either is an effect that lasts for a while, see PartyMagic, or takes effect
/// at once when it is cast, see SpellFields::duration.
enum class Spell : std::uint8_t {
    kCandlelight,     ///< A light at the player's eyes, see scene_lighting().
    kLevitate,        ///< No gravity: the player flies up and down, but still collides, see Game::update().
    kWaterbreathing,  ///< The party breathes under water and doesn't drown, see advance_breath().
    kMassHeal,        ///< At once, heals each living character of the party, see instant_effect() and Game::cast().
    /// At once, hurts the monster in front of the party, within touch, see instant_effect() and Game::cast().
    kBurningHands,
};

/// All spells, in the order of the enum.
inline constexpr std::array<Spell, 5> kAllSpells{Spell::kCandlelight, Spell::kLevitate, Spell::kWaterbreathing,
                                                 Spell::kMassHeal, Spell::kBurningHands};

/// The key of a spell, as saves store it, console commands take it and the spell file names it: `candlelight`,
/// `levitate`, `waterbreathing`, `mass_heal` or `burning_hands`.
const char* spell_key(Spell spell);

/// Whom a spell that takes effect at once reaches, and how: what delivers its InstantEffect, apart from what that
/// effect is, so that spells with other effects can share a way of delivery, and the other way round.
enum class SpellTarget : std::uint8_t {
    kParty,           ///< Each character of the party. Also of the spells that last, which are in effect for the party.
    kTouchedMonster,  ///< The monster in front of the party, within touch, if there is one, see
                      ///< Game::touched_monster().
};

/// Which numbers of SpellType a spell has, besides its cost, and so which fields it has in the spell file, and whom it
/// reaches. What a spell does decides it, so it is in code rather than in the file.
struct SpellFields {
    /// Whether the spell lasts for SpellType::duration. Otherwise it takes effect at once when it is cast, is never in
    /// effect, see PartyMagic::spells, and its duration is 0.
    bool duration = false;
    /// Whether the spell has a SpellType::effect_strength, a whole number, such as the hit points that it heals or the
    /// damage that it deals.
    /// Otherwise its strength is 0.
    bool effect_strength = false;
    /// Whom the spell reaches.
    SpellTarget target = SpellTarget::kParty;
};

/// The numbers that `spell` has, see SpellFields.
SpellFields spell_fields(Spell spell);

/// Hit points that a spell gives back at once to each character that it reaches, see heal().
struct Healing {
    int amount = 0;  ///< In hit points, 0 or more.

    bool operator==(const Healing&) const = default;
};

/// What a spell does at once to whom it reaches, see SpellTarget: it heals characters, or deals damage to monsters.
using InstantEffect = std::variant<Healing, Damage>;

/// The placeholder of SpellType::description that spell_description() replaces with SpellType::effect_strength.
inline constexpr std::string_view kEffectStrengthPlaceholder = "{effect_strength}";

/// The spell with the key spell_key(), or nothing if `key` is none.
std::optional<Spell> parse_spell_key(std::string_view key);

/// What a spell costs, how long it lasts and how strong it is, its name and its level, read from the spell file, see
/// load_game_data().
struct SpellType {
    std::string name;  ///< What the screen shows, e.g. "Candlelight".
    /// What the spell does, in a sentence or two, as the spellbook shows it with spell_description(). A spell with an
    /// effect strength tells it with kEffectStrengthPlaceholder, e.g. "Heals {effect_strength} HP.", since the
    /// spellbook doesn't show it otherwise.
    std::string description;
    /// Its level, 1 or more. It only orders the spells of the spellbook so far, see sort_spells().
    int level = 1;
    float cost = 0.0f;  ///< How much mana casting it costs, 0 or more.
    /// How long it lasts after it is cast, in seconds of game time: positive for a spell with SpellFields::duration,
    /// and 0 for one that takes effect at once.
    float duration = 0.0f;
    /// How strong its effect is, e.g. the hit points that Mass Heal heals or the damage that Burning Hands deals: a
    /// positive whole number for a spell with SpellFields::effect_strength, and 0 for others.
    int effect_strength = 0;
    /// How many characters of a new party know the spell, chosen at random, see give_starting_spells(): 0 or more, and
    /// all of them if the party has no more. Others must learn it, see Character::learn().
    int known_at_start_by = 3;

    bool operator==(const SpellType&) const = default;
};

/// The SpellType::description of `type` as the spellbook shows it: with each kEffectStrengthPlaceholder replaced by
/// the effect strength.
std::string spell_description(const SpellType& type);

/// What `spell` does at once when it is cast, with the SpellType::effect_strength of `type`, its settings: Mass Heal
/// heals as many hit points, and Burning Hands deals as much damage of DamageKind::kFire. Game::cast() delivers it to
/// the SpellFields::target.
///
/// \return The effect, or nothing for a spell that lasts instead, see SpellFields::duration.
std::optional<InstantEffect> instant_effect(Spell spell, const SpellType& type);

/// An amount of mana or seconds as the spellbook shows it: a whole number if it is one, and otherwise with one decimal,
/// e.g. "5" or "2.5".
std::string format_spell_amount(float amount);

/// Mana of a new party by default, which is also its maximum, see MagicConfig::max_mana.
inline constexpr float kStartMana = 100.0f;

/// Settings of the party's magic: its mana and the spells, read from the data files, see load_game_data().
struct MagicConfig {
    /// Mana of a new party, which is also its maximum, positive. A loaded party keeps the maximum of its save.
    float max_mana = kStartMana;
    /// How much mana the party regains per second of game time, up to its maximum, 0 or more.
    float mana_regeneration = 1.0f;
    /// Each spell, in the order of kAllSpells.
    std::array<SpellType, kAllSpells.size()> spells{{
        {.name = "Candlelight",
         .description = "A warm light shines from the party's eyes and shows the way where no torch burns.",
         .cost = 5.0f,
         .duration = 60.0f},
        {.name = "Levitate",
         .description = "The party floats free of gravity and can fly up and down. When the spell ends in the air, the "
                        "party falls.",
         .level = 2,
         .cost = 10.0f,
         .duration = 60.0f},
        {.name = "Waterbreathing",
         .description = "The party breathes under water. It holds no breath there, so when the spell ends under water, "
                        "drowning starts at once.",
         .level = 2,
         .cost = 10.0f,
         .duration = 120.0f},
        {.name = "Mass Heal",
         .description = "Instantly heals {effect_strength} HP for all living party members.",
         .level = 2,
         .cost = 20.0f,
         .effect_strength = 5},
        {.name = "Burning Hands",
         .description =
             "Flames burst from the party's hands and deal {effect_strength} damage to the monster in front, "
             "if it is within touch.",
         .cost = 10.0f,
         .effect_strength = 35,
         // Unlike in data/spells.json, so that the tests have a spell to learn.
         .known_at_start_by = 0},
    }};

    /// The settings of `spell`.
    const SpellType& spell(Spell spell) const { return spells.at(static_cast<std::size_t>(spell)); }
    SpellType& spell(Spell spell) { return spells.at(static_cast<std::size_t>(spell)); }

    bool operator==(const MagicConfig&) const = default;
};

/// Puts `spells` into the order in which the spellbook lists them: by SpellType::level, then by SpellType::name, each
/// from `config`. Spells that are equal in both stay in their order.
void sort_spells(std::vector<Spell>& spells, const MagicConfig& config);

/// A spell that is in effect, one with SpellFields::duration.
struct ActiveSpell {
    Spell spell = Spell::kCandlelight;
    float remaining = 0.0f;  ///< Seconds of game time until it ends, positive.

    bool operator==(const ActiveSpell&) const = default;
};

/// The party's shared mana, and the spells in effect. Which spells can be cast is up to each character, see
/// Character::known_spells.
struct PartyMagic {
    float mana = kStartMana;      ///< From 0 to `max_mana`.
    float max_mana = kStartMana;  ///< Positive.
    /// The spells in effect, in the order they were first cast, each at most once. A spell without
    /// SpellFields::duration is never among them.
    std::vector<ActiveSpell> spells;

    /// A party of a new game, with all mana of `config` and no spells in effect.
    static PartyMagic fresh(const MagicConfig& config);

    /// Casts a spell, if there is enough mana: takes its SpellType::cost, and lets it last for its SpellType::duration
    /// if it has SpellFields::duration. A spell that is already in effect keeps its place in `spells`, and lasts for
    /// the duration from now: what was left of it is not added. A spell that takes effect at once only costs mana here:
    /// Game::cast() gives its effect, and checks that the caster knows the spell.
    ///
    /// \param spell  The spell.
    /// \param config Costs and durations of the spells.
    /// \param free   Whether the spell costs nothing, so that it needs no mana and takes none, as in god mode, see
    ///               Game::god_mode().
    /// \return False, with nothing changed, if the party has less mana than the spell costs, unless `free`.
    bool cast(Spell spell, const MagicConfig& config = {}, bool free = false);

    /// Advances by `dt` seconds of game time: regains `regeneration` mana per second, up to `max_mana`, and ends the
    /// spells that have no time left.
    void advance(float dt, float regeneration = MagicConfig{}.mana_regeneration);

    /// Whether `spell` is in effect.
    bool active(Spell spell) const;

    /// Sets the mana, e.g. as a cheat, clamped to [0, max_mana].
    void set_mana(float value);

    /// The part of `max_mana` that is left, from 0 to 1.
    float mana_fraction() const;

    bool operator==(const PartyMagic&) const = default;
};

/// The party's mana and its maximum as the screens show them, e.g. "Mana: 87 / 100": always rounded down to whole
/// numbers, so that the mana is never shown enough for a spell that it isn't.
std::string mana_text(const PartyMagic& magic);

}  // namespace manifold
