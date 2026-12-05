#pragma once

#include <glm/vec3.hpp>

#include "world/geometry.hpp"

namespace manifold {

/// What monsters are like, read from the constants file, see load_game_data(). For now, all monsters are alike.
///
/// Monsters walk on the floors of a level, up and down ramps, following the navigation mesh, see NavMesh. They can't
/// fly or swim: under water, they walk on the floor as on dry ground.
struct MonsterConfig {
    float radius = 0.4f;  ///< Radius of a monster's body, in metres.
    float height = 1.6f;  ///< Height of a monster's body, in metres.
    float speed = 2.0f;   ///< Fastest walking speed, in metres per second: a little slower than the player walks.
    /// How fast a monster speeds up and slows down, in metres per second squared.
    float acceleration = 8.0f;
    int max_hp = 100;  ///< Hit points of a new monster.
    /// How close a monster comes to the player: the gap between their bodies, horizontally, at which it stops, in
    /// metres. It walks on once the gap grows by kMonsterResumeGap. Near the player, it walks to a point beside them,
    /// see Monsters.
    float approach_distance = 0.05f;
    /// How fast the player pushes a monster out of the way by walking into it, in metres per second, see
    /// Monsters::push(): much slower than walking.
    float push_speed = 0.2f;
    /// How fast a player who stands on a monster, e.g. after falling onto it, slides off it, in metres per second.
    float slide_off_speed = 1.0f;
    /// The highest step up or down that monsters walk over, in metres, see NavAgent::max_climb.
    float max_climb = 0.25f;
    /// The steepest slope that monsters walk on, in degrees, see NavAgent::max_slope.
    float max_slope = 45.0f;

    bool operator==(const MonsterConfig&) const = default;
};

/// How much the gap between a monster that stopped near the player and the player must grow before the monster walks
/// on, in metres, see MonsterConfig::approach_distance. Without it, a monster would stop and start in turns while the
/// player moves slowly away.
inline constexpr float kMonsterResumeGap = 0.05f;

/// Where a monster stands at the start of a level, see Level::monsters.
struct MonsterSpawn {
    glm::vec3 position{0.0f};  ///< The point between its feet, on a floor.

    bool operator==(const MonsterSpawn&) const = default;
};

/// A monster as it is now, see Monsters.
struct Monster {
    glm::vec3 position{0.0f};  ///< The point between its feet.
    glm::vec3 velocity{0.0f};  ///< In metres per second.
    float radius = 0.0f;       ///< Radius of its body, in metres.
    float height = 0.0f;       ///< Height of its body, in metres.
    /// Hit points, from 0 to `max_hp`. Nothing changes them yet.
    int hp = 0;
    int max_hp = 0;  ///< Hit points of the monster when unhurt.

    /// The monster's body, as an upright cylinder.
    VerticalCylinder body() const { return {.base = position, .radius = radius, .height = height}; }
};

}  // namespace manifold
