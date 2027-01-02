#pragma once

#include <cstdint>
#include <span>

#include "party/party.hpp"

namespace manifold {

/// How fast the characters regain stamina and what uses it up. The costs, except `jump_cost` and `strike_cost`, are per
/// second and add to the regeneration, so running at a cost of 2 with a regeneration of 1 takes 1 per second. The rates
/// are 0 or more.
struct StaminaConfig {
    float regeneration = 1.0f;  ///< Stamina that each character regains per second of game time, up to its maximum.
    float run_cost = 2.0f;      ///< Per second of running.
    float swim_cost = 1.0f;     ///< Per second of swimming, moving in any direction.
    float float_cost = 0.5f;    ///< Per second of floating in the water without moving.
    /// Per second of holding the breath under water, or drowning there, on top of the cost of swimming or floating.
    /// Waterbreathing takes away only this part.
    float underwater_cost = 1.0f;
    float jump_cost = 3.0f;  ///< Of a jump, all at once at the take-off. The time in the air costs nothing.
    /// Of a strike with a weapon, all at once, only from the character who strikes: per second of the weapon's
    /// cooldown, see WeaponStats::cooldown.
    float strike_cost = 1.25f;
    /// The least stamina that each living character needs for the party to start to run. Once it runs, it can go on
    /// until a living character has none left. Positive, since with 0, it would start again at once.
    float min_to_start_running = 10.0f;
    float min_to_jump = 10.0f;  ///< The least stamina that each living character needs for the party to jump.
};

/// What the party does in a frame that uses up stamina, the same for all its characters.
enum class Exertion : std::uint8_t {
    kNone,  ///< Standing, walking, being in the air, flying and so on, which cost nothing.
    kRunning,
    kSwimming,
    kFloating,
};

/// How much stamina `exertion` costs per second, see StaminaConfig, without the regeneration.
///
/// \param config      The costs.
/// \param exertion    What the party does.
/// \param without_air Whether the party is under water and can't breathe there, which adds
///                    StaminaConfig::underwater_cost.
float stamina_cost(const StaminaConfig& config, Exertion exertion, bool without_air = false);

/// Changes the stamina of each living character of `party` by `dt` seconds of regeneration and of the stamina_cost() of
/// `exertion` and `without_air`, within 0 and Character::max_stamina.
void advance_stamina(std::span<Character> party, const StaminaConfig& config, Exertion exertion, float dt,
                     bool without_air = false);

/// Takes `amount` stamina at once from each living character of `party`, down to 0, e.g. StaminaConfig::jump_cost.
void spend_stamina(std::span<Character> party, float amount);

/// The stamina of the living character of `party` who has the least, or infinity if none is alive.
float lowest_stamina(std::span<const Character> party);

}  // namespace manifold
