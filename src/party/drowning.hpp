#pragma once

#include <span>

#include "party/party.hpp"

namespace manifold {

/// How long the party can stay with the head under water, and how drowning hurts.
///
/// The characters hold their breath for `breath` seconds. After that, they lose hit points at `min_damage_per_second`
/// at least, and faster once the damage of the square of the time without air, kFullDrowningDamage * (t /
/// full_damage_time)^2 after t seconds, grows faster than that: the damage per second is the larger of
/// `min_damage_per_second` and 2 * kFullDrowningDamage * t / full_damage_time^2, so it starts steadily, as the struggle
/// for air, and quickens, as consciousness fades. kFullDrowningDamage are the hit points of an ordinary person, so the
/// damage doesn't depend on Character::max_hp: by default, the quadratic damage takes over after 72 s without air, and
/// an ordinary person, who holds the breath for a minute, drowns about 96 s after that, about 2.6 minutes under water
/// in all; a sturdier character lasts longer. Above water, the breath comes back at `recovery` seconds per second, and
/// the damage stops at once.
struct DrowningConfig {
    /// How long the characters hold their breath under water, in seconds.
    float breath = 60.0f;
    /// The least damage per second without air, in hit points. 0 or more.
    float min_damage_per_second = 1.0f;
    /// How long after the breath runs out the quadratic damage alone would reach kFullDrowningDamage, in seconds.
    /// Positive.
    float full_damage_time = 120.0f;
    /// How many seconds of breath come back per second with the head above water. Positive.
    float recovery = 10.0f;
};

/// The hit points of an ordinary person, which the quadratic damage of drowning takes in
/// DrowningConfig::full_damage_time.
inline constexpr float kFullDrowningDamage = 100.0f;

/// The breath of the party, which all its characters share.
struct Breath {
    /// Seconds of breath left, from 0 to DrowningConfig::breath.
    float air = DrowningConfig{}.breath;
    /// Seconds under water since the breath ran out, 0 while there is breath left or the head is above water.
    float drowning_time = 0.0f;

    /// A full breath for `config`.
    static Breath full(const DrowningConfig& config) { return {.air = config.breath, .drowning_time = 0.0f}; }

    bool operator==(const Breath&) const = default;
};

/// The damage that drowning deals in `drowning_time` seconds without air, before rounding, see DrowningConfig: the
/// integral of the damage per second, `min_damage_per_second` * t until the quadratic damage grows faster, and from
/// there on the quadratic damage's growth, so 0 for no time.
float drowning_damage(const DrowningConfig& config, float drowning_time);

/// Advances the breath by `dt` seconds, with the head under water or above it, see DrowningConfig.
///
/// With `water_breathing` (the spell Waterbreathing) under water, the party breathes the water: it neither drowns
/// nor holds its breath, so `air` and `drowning_time` become 0, and when the spell ends under water, drowning starts
/// at once. Above water, `water_breathing` changes nothing.
///
/// \return The whole hit points that drowning takes from each character in these seconds: the rise of the rounded
///         up drowning_damage(), so that the damage of all frames together is the rounded up damage of their
///         whole time, whatever the frame rate.
int advance_breath(Breath& breath, const DrowningConfig& config, bool underwater, float dt,
                   bool water_breathing = false);

/// Takes `damage` hit points, as DamageKind::kDrowning, which no defense reduces, see apply_damage(), and as much
/// stamina from each living character of `party`, each down to 0. Dead characters, see Character::dead(), lose nothing.
void apply_drowning_damage(std::span<Character> party, int damage);

}  // namespace manifold
