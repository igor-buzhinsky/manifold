#include "world/monster.hpp"

#include <optional>
#include <string_view>

namespace manifold {

std::string_view monster_type_name(MonsterType type) {
    switch (type) {
        case MonsterType::kSkeleton:
            return "skeleton";
        case MonsterType::kZombie:
            return "zombie";
    }
    return "unknown";
}

std::optional<MonsterType> parse_monster_type(std::string_view name) {
    for (const MonsterType type : kMonsterTypes) {
        if (monster_type_name(type) == name) {
            return type;
        }
    }
    return std::nullopt;
}

}  // namespace manifold
