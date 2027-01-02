#include "world/damage.hpp"

#include <algorithm>

#include "util/random.hpp"

namespace manifold {

Damage random_blow(int min_damage, int max_damage, Rng& rng) {
    return {.amount = random_int(rng, min_damage, max_damage), .kind = DamageKind::kPhysical};
}

int reduce_damage(const Damage& damage, const Defense& defense, Rng& rng) {
    if (damage.amount <= 0) {
        return 0;
    }
    if (!armor_reduces(damage.kind) || defense.armor_class <= 0) {
        return damage.amount;
    }
    return std::max(damage.amount - random_int(rng, 0, defense.armor_class), 0);
}

}  // namespace manifold
