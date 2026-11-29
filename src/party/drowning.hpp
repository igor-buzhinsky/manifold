#pragma once

#include <span>

#include "party/party.hpp"

namespace manifold {

/// How long the party can stay with the head under water, and how drowning hurts.
///
/// The characters hold their breath for `breath` seconds. After that, the damage grows with the square of the time
/// without air: it is kFullDrowningDamage * (t / full_damage_time)^2 after t seconds, so it starts slowly, as the
/// struggle for air, and quickens, as consciousness fades. kFullDrowningDamage are the hit points of an ordinary
/// person, so the damage doesn't depend on Character::max_hp: by default, an ordinary person holds the breath for a
/// minute and drowns two minutes after that, three minutes under water in all, as people do; a sturdier character lasts
/// longer. Above water, the breath comes back at `recovery` seconds per second, and the damage stops at once.
struct DrowningConfig {
    /// How long the characters hold their breath under water, in seconds.
    float breath = 60.0f;
    /// How long after the breath runs out the damage reaches kFullDrowningDamage, in seconds. Positive.
    float full_damage_time = 120.0f;
    /// How many seconds of breath come back per second with the head above water. Positive.
    float recovery = 10.0f;
};

/// The hit points of an ordinary person, which drowning takes in DrowningConfig::full_damage_time.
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

/// The damage that drowning deals in `drowning_time` seconds without air, before rounding: kFullDrowningDamage *
/// (drowning_time / full_damage_time)^2, and 0 for no time.
float drowning_damage(const DrowningConfig& config, float drowning_time);

/// Advances the breath by `dt` seconds, with the head under water or above it, see DrowningConfig.
///
/// \return The whole hit points that drowning takes from each character in these seconds: the rise of the rounded
///         down drowning_damage(), so that the damage of all frames together is the rounded down damage of their
///         whole time, whatever the frame rate.
int advance_breath(Breath& breath, const DrowningConfig& config, bool underwater, float dt);

/// Hurts each living character of `party` by `damage` hit points, down to 0. Dead characters, see Character::dead(),
/// take no damage.
void apply_drowning_damage(std::span<Character> party, int damage);

}  // namespace manifold
