#include "party/monster_attack.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "party/party.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"
#include "world/monster.hpp"

namespace manifold {

std::optional<MonsterHit> apply_monster_attack(std::span<Character> party, std::span<const Defense> defenses,
                                               const MonsterStats& stats, Rng& rng) {
    std::vector<std::size_t> living;
    for (std::size_t i = 0; i < party.size(); ++i) {
        if (!party[i].dead()) {
            living.push_back(i);
        }
    }
    if (living.empty()) {
        return std::nullopt;
    }
    const std::size_t index = living[random_index(rng, living.size())];
    const Damage damage{.amount = random_int(rng, stats.min_damage, stats.max_damage), .kind = DamageKind::kPhysical};
    const Defense defense = index < defenses.size() ? defenses[index] : Defense{};
    return MonsterHit{.character = index, .damage = apply_damage(party[index], damage, defense, rng)};
}

}  // namespace manifold
