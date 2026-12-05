#pragma once

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"

namespace manifold {

// The picture turns red for a moment when a fall or a monster hurts the party, see Game::last_fall_impact() and
// Game::last_monster_attack(). The red is strongest at the landing or the attack and fades out over
// kDamageFlashDuration of game time, so it stays while the game is paused.

/// How long the red of a landing or an attack lasts, in seconds of game time.
inline constexpr float kDamageFlashDuration = 0.5f;
/// The opacity of the red at the landing or the attack for the least damage and for kDamageFlashFullDamage or more.
inline constexpr float kDamageFlashMinOpacity = 0.25f;
inline constexpr float kDamageFlashMaxOpacity = 0.6f;
/// The damage of a character, in hit points, from which the red is strongest: that of an ordinary person.
inline constexpr float kDamageFlashFullDamage = 100.0f;

/// The opacity of the red, from 0 to kDamageFlashMaxOpacity, `elapsed` seconds after a landing or an attack that took
/// `damage` hit points of the character hurt most: from kDamageFlashMinOpacity to kDamageFlashMaxOpacity in proportion
/// to the damage at the landing or the attack, then falling linearly to 0 at kDamageFlashDuration. 0 before it, e.g.
/// for a negative `elapsed`, and without damage.
float damage_flash_opacity(float elapsed, int damage);

// While the party drowns, see Game::breath(), the picture stays slightly red, and redder as drowning goes on.

/// The opacity of the red when drowning starts, and once drowning has dealt kFullDrowningDamage, which kills an
/// ordinary person.
inline constexpr float kDrowningMinOpacity = 0.12f;
inline constexpr float kDrowningMaxOpacity = 0.35f;

/// The opacity of the red of drowning that has dealt `damage` hit points so far, before rounding, see
/// drowning_damage(): 0 without damage, otherwise from kDrowningMinOpacity to kDrowningMaxOpacity in proportion to the
/// damage, up to kFullDrowningDamage.
float drowning_opacity(float damage);

/// Adds a red rectangle over the whole picture with `opacity`, if it is positive.
///
/// \param[out] mesh Where the rectangle is appended.
/// \param picture   Size of the picture.
/// \param opacity   From 0 to 1, see damage_flash_opacity().
void add_damage_flash(OverlayMesh& mesh, const PixelSize& picture, float opacity);

}  // namespace manifold
