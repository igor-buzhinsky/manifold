#include "party/stamina.hpp"

#include <algorithm>
#include <limits>
#include <span>

#include "party/party.hpp"

namespace manifold {

namespace {

/// The cost of `exertion` alone, see stamina_cost().
float exertion_cost(const StaminaConfig& config, Exertion exertion) {
    switch (exertion) {
        case Exertion::kNone:
            return 0.0f;
        case Exertion::kRunning:
            return config.run_cost;
        case Exertion::kSwimming:
            return config.swim_cost;
        case Exertion::kFloating:
            return config.float_cost;
    }
    return 0.0f;
}

}  // namespace

float stamina_cost(const StaminaConfig& config, Exertion exertion, bool without_air) {
    return exertion_cost(config, exertion) + (without_air ? config.underwater_cost : 0.0f);
}

void advance_stamina(std::span<Character> party, const StaminaConfig& config, Exertion exertion, float dt,
                     bool without_air) {
    const float change = (config.regeneration - stamina_cost(config, exertion, without_air)) * dt;
    for (Character& character : party) {
        if (!character.dead()) {
            character.stamina = std::clamp(character.stamina + change, 0.0f, character.max_stamina);
        }
    }
}

void spend_stamina(std::span<Character> party, float amount) {
    for (Character& character : party) {
        if (!character.dead()) {
            character.stamina = std::max(character.stamina - amount, 0.0f);
        }
    }
}

float lowest_stamina(std::span<const Character> party) {
    float lowest = std::numeric_limits<float>::infinity();
    for (const Character& character : party) {
        if (!character.dead()) {
            lowest = std::min(lowest, character.stamina);
        }
    }
    return lowest;
}

}  // namespace manifold
