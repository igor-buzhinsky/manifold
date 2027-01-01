#pragma once

#include <cstddef>
#include <optional>
#include <span>

#include "party/party.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"
#include "world/monster.hpp"

namespace manifold {

/// What an attack of a monster did to the party, see apply_monster_attack().
struct MonsterHit {
    std::size_t character = 0;  ///< Index of the character that was hurt, in the party.
    /// The damage dealt, in hit points: from MonsterStats::min_damage to MonsterStats::max_damage, less what the
    /// character's armor took of it, so 0 for an attack that the armor stopped, see reduce_damage(). Also beyond the
    /// hit points the character had left.
    int damage = 0;

    bool operator==(const MonsterHit&) const = default;
};

/// Hurts a living character of `party`, chosen uniformly at random among them, by a uniformly random damage from
/// `stats.min_damage` to `stats.max_damage` of the monster that attacks, of DamageKind::kPhysical, which the
/// character's armor reduces, see apply_damage(), down to 0 hit points. Draws the character first, then the damage,
/// then what the armor takes of it, if the character has any.
///
/// \param party    The characters.
/// \param defenses The defense of each character of `party`, in the same order, see character_defense(). Characters
///                 beyond its end have none.
/// \param stats    The monster that attacks.
/// \param rng      Random numbers for the choices.
/// \return What was done, or nothing, without drawing random numbers, if all characters are dead.
std::optional<MonsterHit> apply_monster_attack(std::span<Character> party, std::span<const Defense> defenses,
                                               const MonsterStats& stats, Rng& rng);

}  // namespace manifold
