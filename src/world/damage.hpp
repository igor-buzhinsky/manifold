#pragma once

#include <cstdint>

#include "util/random.hpp"

namespace manifold {

// Damage is dealt in one way, whatever deals it: a Damage is made by its source (a monster's attack, a spell, a fall,
// drowning), and is applied to who takes it by apply_damage() for a character of the party, with the character's
// Defense, and by Monsters::hurt() for a monster. How the damage reaches its target (a touch, a blow, a landing) is
// up to the source.

/// What a damage is of, which tells what reduces it, see reduce_damage().
enum class DamageKind : std::uint8_t {
    kPhysical,  ///< Of blows and weapons, such as a monster's attack. Armor reduces it.
    kFire,      ///< Of flames, such as those of Burning Hands. Magical.
    kFall,      ///< Of a landing, see apply_fall_damage().
    kDrowning,  ///< Of being without air, see apply_drowning_damage().
};

/// Whether armor reduces damage of `kind`, see Defense::armor_class: only DamageKind::kPhysical.
constexpr bool armor_reduces(DamageKind kind) { return kind == DamageKind::kPhysical; }

/// A damage that something deals at once, before the defense of who takes it.
struct Damage {
    int amount = 0;  ///< In hit points, 0 or more.
    DamageKind kind = DamageKind::kPhysical;

    bool operator==(const Damage&) const = default;
};

/// The damage of a blow of a monster or a weapon, before the defense of who takes it: a uniformly random whole number
/// from `min_damage` to `max_damage`, of DamageKind::kPhysical.
Damage random_blow(int min_damage, int max_damage, Rng& rng);

/// What protects someone from damage. It isn't stored, but made of what gives it when damage is dealt, e.g. of the
/// items that a character has equipped, see character_defense().
struct Defense {
    /// The armor class (AC), 0 or more: a damage that armor reduces, see armor_reduces(), loses a uniformly random
    /// whole number of hit points from 0 to it.
    int armor_class = 0;

    bool operator==(const Defense&) const = default;
};

/// What is left of `damage` for someone with `defense`: its amount, less a uniformly random whole number from 0 to
/// Defense::armor_class if armor reduces its kind, but at least 0. Draws a random number only then, and only if the
/// armor class and the amount are positive, so that who has no armor takes the same damage from the same random
/// numbers as before there was armor.
///
/// \return The hit points to take, from 0 to Damage::amount.
int reduce_damage(const Damage& damage, const Defense& defense, Rng& rng);

}  // namespace manifold
