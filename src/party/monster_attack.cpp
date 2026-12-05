#include "party/monster_attack.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "party/party.hpp"
#include "util/random.hpp"
#include "world/monster.hpp"

namespace manifold {

std::optional<MonsterHit> apply_monster_attack(std::span<Character> party, const MonsterConfig& config, Rng& rng) {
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
    const int damage = random_int(rng, config.min_damage, config.max_damage);
    Character& character = party[index];
    character.hp -= std::min(damage, character.hp);
    return MonsterHit{.character = index, .damage = damage};
}

}  // namespace manifold
