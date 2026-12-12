#pragma once

#include <limits>

#include <glm/vec3.hpp>

#include "world/geometry.hpp"

namespace manifold {

/// What monsters are like, read from the constants file, see load_game_data(). For now, all monsters are alike.
///
/// Monsters walk on the floors of a level, up and down ramps, following the navigation mesh, see NavMesh. They can't
/// fly or swim: under water, they walk on the floor, slowed down by the depth as the player is, see
/// Monsters::set_water().
struct MonsterConfig {
    float radius = 0.4f;  ///< Radius of a monster's body, in metres.
    float height = 1.6f;  ///< Height of a monster's body, in metres.
    /// Fastest walking speed on dry ground, in metres per second: a little slower than the player walks. Water slows it
    /// down, see Monsters::set_water().
    float speed = 2.0f;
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
    /// How far apart the bodies of a monster and the player may be, horizontally, for the monster to attack the party,
    /// in metres, see Monsters::attack(). At least `approach_distance` and kMonsterResumeGap together, so that a
    /// monster that stands near the player reaches them. Nothing between the bodies stops an attack, so it should stay
    /// less than the thickness of a closed door and the voxel of the navigation mesh around it (about 0.2 m), or
    /// monsters would reach the player through closed doors.
    float attack_reach = 0.15f;
    /// The least time between two attacks of a monster, in seconds.
    float attack_interval = 2.0f;
    /// The least and the most damage of an attack, in hit points: each attack deals a uniformly random whole number
    /// from `min_damage` to `max_damage` to one living character, see apply_monster_attack().
    int min_damage = 3;
    int max_damage = 6;
    /// How far a dormant monster hears the player, in metres, see Monsters: the player must be this near in a straight
    /// line, and a path of the mesh from the monster to them at most twice as long, so that a wall between them with a
    /// door far away muffles the player. The same reach, from a monster that wakes, wakes other dormant monsters, see
    /// `alert_distance`.
    float hear_distance = 12.0f;
    /// How far a dormant monster sees the player, in metres, if nothing is in the way, see Monsters.
    float sight_distance = 40.0f;
    /// How far an awake monster must be from the player, in metres, for `forget_time`, to become dormant again where it
    /// is, see Monsters. At least `hear_distance` and `sight_distance`, so that a monster that just woke doesn't forget
    /// the player at once.
    float forget_distance = 60.0f;
    /// How long the player must stay beyond `forget_distance` from an awake monster for it to become dormant, in
    /// seconds.
    float forget_time = 30.0f;
    /// How far a monster that wakes wakes other dormant monsters, in metres, as hearing does: in a straight line, and
    /// with a path of the mesh at most twice as long. Those wake others in turn, see Monsters.
    float alert_distance = 6.0f;

    bool operator==(const MonsterConfig&) const = default;
};

/// How much the gap between a monster that stopped near the player and the player must grow before the monster walks
/// on, in metres, see MonsterConfig::approach_distance. Without it, a monster would stop and start in turns while the
/// player moves slowly away.
inline constexpr float kMonsterResumeGap = 0.05f;

/// How long a monster is drawn all white after it was hurt, in seconds of game time, see Monster::hit_flash.
inline constexpr float kMonsterHitFlash = 0.2f;

/// How fast a monster that stands must move, horizontally, to count as walking, in metres per second, see
/// Monster::walking: well below MonsterConfig::speed, and above the speeds at which the crowd nudges monsters that
/// stand.
inline constexpr float kMonsterWalkSpeed = 0.4f;

/// Below which speed a monster that walks counts as standing again, in metres per second: lower than
/// kMonsterWalkSpeed, so that a monster that moves about that fast doesn't switch in turns.
inline constexpr float kMonsterStandSpeed = 0.2f;

/// How near the player, in metres of the gap between their bodies, horizontally, a monster that stands turns to face
/// them, if their feet are less than its height apart in height, see Monster::facing.
inline constexpr float kMonsterFacePlayerGap = 2.0f;

/// Where a monster stands at the start of a level, see Level::monsters.
struct MonsterSpawn {
    glm::vec3 position{0.0f};  ///< The point between its feet, on a floor.
    float facing = 0.0f;       ///< Where it faces, see Monster::facing.
    /// Whether it is awake from the start, see Monster::awake: monsters of levels are dormant, monsters that the
    /// spawn_monster console command puts may be awake.
    bool awake = false;

    bool operator==(const MonsterSpawn&) const = default;
};

/// A monster as it is now, see Monsters.
struct Monster {
    glm::vec3 position{0.0f};  ///< The point between its feet.
    glm::vec3 velocity{0.0f};  ///< In metres per second.
    float radius = 0.0f;       ///< Radius of its body, in metres.
    float height = 0.0f;       ///< Height of its body, in metres.
    /// Hit points, from 0 to `max_hp`. A monster without any is dead, see alive().
    int hp = 0;
    int max_hp = 0;  ///< Hit points of the monster when unhurt.
    /// How long the monster must wait before it can attack again, in seconds, 0 if it can attack now, see
    /// Monsters::attack().
    float attack_cooldown = 0.0f;
    /// How long the monster is still drawn all white after it was hurt, in seconds of game time, from 0 to
    /// kMonsterHitFlash, see Monsters::hurt(). Also after the hurt killed it, see shown().
    float hit_flash = 0.0f;
    /// Where the monster faces, as an angle in radians from the X axis towards the Y axis, in [-pi, pi]: the way it
    /// walks, or, when it attacks or stands within kMonsterFacePlayerGap of the player, towards the player, see
    /// Monsters::animate(). It tells which side of the monster is seen, see monster_look().
    float facing = 0.0f;
    /// Whether the monster walks rather than stands, see kMonsterWalkSpeed, which tells its animation.
    bool walking = false;
    /// Whether the monster is awake and goes for the player, rather than dormant, standing where it is, see Monsters.
    bool awake = false;
    /// How long an awake monster has been more than MonsterConfig::forget_distance from the player, in seconds, see
    /// Monsters. Not kept in saves.
    float far_time = 0.0f;
    /// How long the monster has walked, or stood, in seconds, see `walking`: the time in that animation.
    float animation_time = 0.0f;
    /// How long ago the monster's last attack began, in seconds, infinite if it never attacked: the time in the
    /// animation of the attack, which is shown until it ends, see monster_views(). Not kept in saves.
    float attack_time = std::numeric_limits<float>::infinity();

    /// Whether the monster is alive, with hit points left. A dead monster is gone from the level: it doesn't move or
    /// attack, nothing collides with it, and it is drawn only while it flashes white after the hurt that killed it,
    /// see shown(). It keeps its place in Monsters::monsters(), so that saves keep it dead.
    bool alive() const { return hp > 0; }

    /// Whether the monster is drawn: while it is alive, and once dead, until its Monster::hit_flash ends.
    bool shown() const { return alive() || hit_flash > 0.0f; }

    /// The monster's body, as an upright cylinder.
    VerticalCylinder body() const { return {.base = position, .radius = radius, .height = height}; }
};

}  // namespace manifold
