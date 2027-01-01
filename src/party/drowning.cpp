#include "party/drowning.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "party/party.hpp"
#include "world/damage.hpp"

namespace manifold {

float drowning_damage(const DrowningConfig& config, float drowning_time) {
    if (drowning_time <= 0.0f) {
        return 0.0f;
    }
    // The quadratic damage grows by 2 * kFullDrowningDamage * t / full_damage_time^2 per second, as fast as the least
    // damage at `turn`.
    const float squared_time = config.full_damage_time * config.full_damage_time;
    const float turn = config.min_damage_per_second * squared_time / (2.0f * kFullDrowningDamage);
    if (drowning_time <= turn) {
        return config.min_damage_per_second * drowning_time;
    }
    return (config.min_damage_per_second * turn) +
           (kFullDrowningDamage * ((drowning_time * drowning_time) - (turn * turn)) / squared_time);
}

int advance_breath(Breath& breath, const DrowningConfig& config, bool underwater, float dt, bool water_breathing) {
    if (dt <= 0.0f) {
        return 0;
    }
    if (!underwater) {
        breath.drowning_time = 0.0f;
        breath.air = std::min(breath.air + (config.recovery * dt), config.breath);
        return 0;
    }
    if (water_breathing) {
        breath = {.air = 0.0f, .drowning_time = 0.0f};
        return 0;
    }
    const float before = drowning_damage(config, breath.drowning_time);
    const float air_used = std::min(breath.air, dt);
    breath.air -= air_used;
    breath.drowning_time += dt - air_used;
    const float after = drowning_damage(config, breath.drowning_time);
    return static_cast<int>(std::ceil(after) - std::ceil(before));
}

void apply_drowning_damage(std::span<Character> party, int damage) {
    if (damage <= 0) {
        return;
    }
    for (Character& character : party) {
        if (!character.dead()) {
            apply_damage(character, {.amount = damage, .kind = DamageKind::kDrowning});
            character.stamina = std::max(character.stamina - static_cast<float>(damage), 0.0f);
        }
    }
}

}  // namespace manifold
