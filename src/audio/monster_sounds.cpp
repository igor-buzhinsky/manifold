#include "audio/monster_sounds.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

#include "audio/sound.hpp"
#include "audio/sound_set.hpp"
#include "util/asset_mapping.hpp"
#include "util/log.hpp"
#include "world/monster.hpp"

namespace manifold {

MonsterSounds::MonsterSounds(const AssetMapping& mapping) {
    for (const MonsterSoundKind kind : kMonsterSoundKinds) {
        const std::string key(monster_sounds_key(kind));
        for (const MonsterType type : kMonsterTypes) {
            const std::span<const std::filesystem::path> paths = mapping.monster_sounds(kind, monster_type_name(type));
            if (paths.empty()) {
                log_warning("Monsters of type {} have no sounds in {}", monster_type_name(type), key);
            }
            sets_.at(static_cast<std::size_t>(kind)).at(monster_type_index(type)).sounds =
                SoundSet(paths, key + " of " + std::string(monster_type_name(type)));
        }
        for (const auto& [type, paths] : mapping.monster_sounds(kind)) {
            if (!parse_monster_type(type)) {
                log_warning("{} has sounds for {}, which is no type of monsters", key, type);
            }
        }
    }
}

const Sound* MonsterSounds::pick(MonsterSoundKind kind, MonsterType type, std::uint64_t random) {
    Set& chosen = sets_.at(static_cast<std::size_t>(kind)).at(monster_type_index(type));
    chosen.previous = chosen.sounds.pick_other(chosen.previous, random);
    return chosen.sounds.get(chosen.previous);
}

}  // namespace manifold
