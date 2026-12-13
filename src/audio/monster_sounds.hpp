#pragma once

#include <array>
#include <cstdint>

#include "audio/sound.hpp"
#include "audio/sound_set.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "world/monster.hpp"

namespace manifold {

/// The sounds of each type of monsters, of each MonsterSoundKind, loaded from the fields of monster_sounds_key() of the
/// asset mapping, see AssetMapping::monster_sounds().
class MonsterSounds {
public:
    /// No sounds.
    MonsterSounds() = default;

    /// Loads the sounds of each kind of each type of monsters, see SoundSet, which logs how many were loaded. A type
    /// without sounds of a kind in the mapping has none, after a warning, and so does a type of the mapping that is no
    /// type of monsters.
    explicit MonsterSounds(const AssetMapping& mapping);

    /// The sounds of `kind` of the monsters of `type`.
    const SoundSet& sounds(MonsterSoundKind kind, MonsterType type) const { return set(kind, type).sounds; }

    /// A random sound of `kind` of a monster of `type`, other than the one that the call before for the same kind and
    /// type gave, if there are several, see SoundSet::pick_other().
    ///
    /// \param random A random number, which picks the sound.
    /// \return The sound, or null if the type has no sounds of the kind or the file of the one picked couldn't be
    ///         loaded. It lives as long as the object.
    const Sound* pick(MonsterSoundKind kind, MonsterType type, std::uint64_t random);

private:
    /// The sounds of a kind of a type, and the one picked last.
    struct Set {
        SoundSet sounds;
        AssetIndex previous = 0;  ///< The index of the sound that pick() gave last.
    };

    const Set& set(MonsterSoundKind kind, MonsterType type) const {
        return sets_.at(static_cast<std::size_t>(kind)).at(monster_type_index(type));
    }

    /// By kind, in the order of kMonsterSoundKinds, then by type, in the order of kMonsterTypes.
    std::array<std::array<Set, kMonsterTypeCount>, kMonsterSoundKinds.size()> sets_;
};

}  // namespace manifold
