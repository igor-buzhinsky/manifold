#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec3.hpp>

#include "nav/nav_mesh.hpp"
#include "world/damage.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/wading.hpp"
#include "world/world.hpp"

class dtCrowd;  // NOLINT(readability-identifier-naming): Detour's own name.

namespace manifold {

/// The size of the bodies of monsters of `config`, for their navigation mesh.
NavAgent monster_agent(const MonsterConfig& config);

/// Where and how a monster is put, see Monsters::place().
struct MonsterPlacement {
    MonsterType type = MonsterType::kSkeleton;  ///< What it is, see Monster::type.
    glm::vec3 position{0.0f};                   ///< The point between its feet, see Monster::position.
    int hp = 0;                                 ///< Its hit points, see Monster::hp.
    float attack_cooldown = 0.0f;               ///< See Monster::attack_cooldown.
    float facing = 0.0f;                        ///< Where it faces, see Monster::facing.
    bool awake = false;                         ///< Whether it is awake, see Monster::awake.
};

/// Whether nothing of the level hides the point `to` from the point `from`, e.g. walls and closed doors, for the sight
/// of monsters, see Monsters::update().
using SightTest = std::function<bool(const glm::vec3& from, const glm::vec3& to)>;

/// The monsters of a level, with the navigation mesh they walk on.
///
/// A monster is dormant or awake, see Monster::awake. A dormant monster stands where it is, until it notices the
/// player: it hears them within MonsterConfig::hear_distance, if a path of the mesh from it to the point of the mesh
/// under the player is at most twice as long, where each closed door that the shortest path crosses shortens both
/// reaches by MonsterConfig::closed_door_muffling (see NavMesh::find_sound_path()), unless the shortest path through
/// open doors only is heard at the full reach, or it sees them within MonsterConfig::sight_distance, from its eyes to
/// theirs, if nothing hides them, see SightTest, or it is hurt. Dormant monsters look out every kMonsterSenseInterval.
/// A monster that wakes alerts the dormant monsters within MonsterConfig::alert_distance of it, as if they heard it,
/// and those alert others in turn, so that a group wakes together. An awake monster becomes dormant again where it
/// stands once the player has been more than MonsterConfig::forget_distance from it for MonsterConfig::forget_time.
///
/// The monsters are a crowd of Detour: each follows its path along the mesh (see NavMesh), keeping clear of the
/// others, and steers around them. For now, each awake monster walks towards the player, the shortest way that the mesh
/// allows, until the gap between their bodies is MonsterConfig::approach_distance, about touching, and stands there
/// until it grows by kMonsterResumeGap. Within kMonsterNearGap of a player level with it, a monster walks to a point
/// beside the player, on the way from the player to it, which follows the player closely, and the crowd only keeps it
/// from walking into other monsters, rather than keep them apart, so that monsters gather around the player. A player
/// who stands on monsters counts as standing on their floor, so that those monsters stop walking, and make way, see
/// Game::slide_off_monsters(), and the others stop kMonsterMakeWayGap further from the player than usual, instead of
/// walking in under them. Which monsters are level with the player, and stop, is then judged from that floor too, a
/// monster's height below the player's feet. A monster that can't reach the player goes as near as it can, also under a
/// player who swims or flies up to kMonsterTargetHeight above a floor, where it stands, since it doesn't come near
/// enough to stop. Monsters stay on the floors of the mesh: they can't fly or swim, but walk on the floor under water,
/// slowed down by its depth as the player is, see set_water().
///
/// Monsters and the player don't walk into each other: the player collides with the bodies of the monsters, see
/// Blockers, and a monster that ends up in the player's body after a frame, e.g. one under a player who jumped, or one
/// that others pushed, is moved out of it, see move_out_of(). The player can push monsters out of the way slowly, see
/// push().
///
/// Monsters lose hit points by hurt(), and one without any is dead: it leaves the crowd, and the other methods leave it
/// alone, except for its hit flash, see Monster::alive() and Monster::shown().
class Monsters {
public:
    /// Builds the navigation mesh of `world`, and puts a monster of `config` at each of `spawns`, on the mesh near it,
    /// of the type, facing and awake as the spawn says, with the MonsterStats::max_hp of its type. A monster whose
    /// spawn isn't near the mesh stays where it is, and doesn't move. All doors are passable until set_door_passable()
    /// says otherwise. Up to kMaxAddedMonsters more can be added later, see add().
    ///
    /// \throws std::runtime_error if the mesh can't be built.
    Monsters(const World& world, const MonsterConfig& config, std::span<const MonsterSpawn> spawns);
    ~Monsters();
    Monsters(const Monsters&) = delete;
    Monsters& operator=(const Monsters&) = delete;
    Monsters(Monsters&&) = delete;
    Monsters& operator=(Monsters&&) = delete;

    /// The monsters, in the order of their spawns, also the dead ones, and then those that add() added.
    std::span<const Monster> monsters() const { return monsters_; }
    /// How many monsters there were at the start: those of the spawns, before those that add() added.
    std::size_t spawn_count() const { return spawn_count_; }

    /// Adds a monster as place() puts it, e.g. for the spawn_monster console command or a save.
    ///
    /// \return Its index in monsters(), or nothing if it is alive and the crowd is full: the crowd has room for
    ///         kMaxAddedMonsters living monsters more than there were at the start, as dead ones leave it.
    std::optional<std::size_t> add(const MonsterPlacement& placement);
    /// The navigation mesh that the monsters walk on.
    const NavMesh& nav_mesh() const { return *nav_mesh_; }

    /// Whether monster `index` stands on a polygon of door `door` of World::doors(), see NavMesh::polygon_door(). The
    /// crowd moves a monster off the polygon it stands on when that polygon may no longer be walked on, so a door
    /// shouldn't close while a monster stands on it.
    ///
    /// \throws std::out_of_range if there is no such monster.
    bool stands_on_door(std::size_t index, std::size_t door) const;

    /// The indices of the living monsters in monsters(), see Monster::alive(), in their order.
    std::vector<std::size_t> living() const;

    /// The bodies of the living monsters, in the order of living(), e.g. for move_and_slide(). Dead monsters have
    /// none.
    std::vector<VerticalCylinder> bodies() const;

    /// Moves the awake monsters for a frame of `dt` seconds towards `player`, wakes the dormant ones that notice the
    /// player, and lets those that the player left far behind become dormant, see Monsters. `sees` tells whether a
    /// monster sees the player, whose eyes are at `player_eyes`, see Player::eye_position(). Monster::hit_flash shrinks
    /// by `dt`, down to 0, and the monsters are animated, see animate().
    void update(float dt, const VerticalCylinder& player, const glm::vec3& player_eyes, const SightTest& sees);

    /// Sets the water of the level, which slows down the monsters that walk in it from the next update() on: the
    /// fastest speed of each monster, MonsterStats::speed of its type on dry ground, is multiplied by
    /// WadingSlowdown::speed_factor() of `slowdown` for the depth of the water at its feet, as a part of its height.
    /// No water at first.
    ///
    /// \param water_level The height of the water surface, see Level::water_level, or none for no water.
    /// \param slowdown    How the water slows down walking, as it slows down the player, see Game::wading_slowdown().
    void set_water(std::optional<float> water_level, const WadingSlowdown& slowdown);

    /// Wakes monster `index`, if it is alive and dormant, and the dormant monsters that it alerts, see Monsters.
    ///
    /// \throws std::out_of_range if there is no such monster.
    void wake(std::size_t index);

    /// Animates the living monsters for a frame of `dt` seconds: Monster::walking follows the monster's speed, see
    /// kMonsterWalkSpeed, Monster::animation_time grows by `dt`, from 0 when the monster starts to walk or to stand,
    /// Monster::attack_time grows by `dt`, and Monster::facing turns the way the monster walks, or, if it stands within
    /// kMonsterFacePlayerGap of `player`, at about their height, towards them. update() does it too; this is for frames
    /// without it, e.g. while the monster AI is off.
    void animate(float dt, const VerticalCylinder& player);

    /// Deals `damage` to monster `index`, if it is alive: takes its Damage::amount of hit points, whatever its kind,
    /// since monsters have no defense yet, down to 0, and shows it all white for kMonsterHitFlash, see
    /// Monster::hit_flash. A monster left without hit points dies: it leaves the crowd at once, standing still, and is
    /// gone from the level, see Monster::alive(), but is still drawn white until the flash ends, see Monster::shown().
    /// A dormant monster that lives on wakes, see wake().
    ///
    /// \param index  Index of the monster in monsters().
    /// \param damage The damage. All damage to monsters is dealt by this function.
    /// \return Whether the monster died of it.
    /// \throws std::out_of_range if there is no such monster.
    bool hurt(std::size_t index, const Damage& damage);

    /// Shortens Monster::hit_flash of each monster, also of the dead ones, by `dt` seconds, down to 0. update() does
    /// it too.
    void fade_hit_flashes(float dt);

    /// Stops all monsters where they are: each forgets where it walked to, and its velocity is 0. They walk again at
    /// the next update(), e.g. when the monster AI is turned on again, see Game::set_monster_ai().
    void stop();

    /// Moves each monster on the mesh whose body overlaps `player` out of it, straight away from the player, along the
    /// mesh, as far as the mesh allows. One that the mesh keeps from getting out, e.g. at a wall, goes back along the
    /// mesh to where it stood before the last update(), if it overlapped the player less there. The crowd keeps the
    /// monsters apart, but doesn't know the player, so this is done after update(), unless the player flies with
    /// noclip.
    void move_out_of(const VerticalCylinder& player);

    /// Lets the player, who walks in `direction`, push the monsters that they touch. Each monster on the mesh whose
    /// body touches `player`, within kMonsterPushContact, is moved straight away from the player by `distance` times
    /// the cosine of the angle between `direction` and the way from the player to the monster, along the mesh, as far
    /// as the mesh allows. Pushing at a wall thus moves the monster less, or not at all. Other monsters don't stop it:
    /// the crowd moves them apart in the next update(), and so the push shoves them too.
    ///
    /// \param player    The player's body.
    /// \param direction The horizontal direction the player walks in, of length 1 at most. Its length scales the push.
    /// \param distance  How far a monster straight ahead is pushed, in metres, see MonsterConfig::push_speed.
    void push(const VerticalCylinder& player, const glm::vec2& direction, float distance);

    /// Lets the monsters attack the player for a frame of `dt` seconds: each monster's Monster::attack_cooldown first
    /// shrinks by `dt`, down to 0, and then each living, awake monster (with hit points left, see Monster::awake) whose
    /// cooldown is 0 and that reaches `player`, see within_attack_reach() and MonsterConfig::attack_reach, attacks: its
    /// cooldown becomes MonsterStats::attack_interval of its type, it turns to face the player, and
    /// Monster::attack_time starts at 0, which shows the animation of the attack. What an attack does is up to the
    /// caller, see apply_monster_attack().
    ///
    /// \return The indices of the monsters that attack, in the order of monsters().
    std::vector<std::size_t> attack(float dt, const VerticalCylinder& player);

    /// Moves monster `index` horizontally by `offset`, along the mesh, as far as the mesh allows, e.g. from under a
    /// player who slides off it, see Game::slide_off_monsters(). A monster away from the mesh doesn't move.
    ///
    /// \throws std::out_of_range if there is no such monster.
    void move_by(std::size_t index, const glm::vec2& offset);

    /// Lets the monsters walk through door `index` of World::doors(), or not, see NavMesh::set_door_passable(). A
    /// monster whose path crossed a door that is no longer passable looks for another path.
    ///
    /// \throws std::out_of_range if there is no such door.
    void set_door_passable(std::size_t index, bool passable);

    /// Builds the navigation mesh again where the geometry of the world changed, e.g. where an obstacle disappeared,
    /// see NavMesh::rebuild(). The monsters search their paths again. A monster whose polygon is gone, or that stood
    /// away from the mesh, is put at the nearest point of the mesh within kMonsterDropHeight below or above it,
    /// standing still, e.g. on the floor under an obstacle that disappeared below it, with its white flash and the
    /// animation of its attack as they were; one that is still away from the mesh stays where it is.
    ///
    /// \param world The world as it is now, with the same bounds and doors.
    /// \param area  Where it changed.
    void geometry_changed(const World& world, const Box2& area);

    /// Puts monster `index` at MonsterPlacement::position, on the mesh near it, standing still, as `placement` says,
    /// e.g. as a save does. It becomes of the placement's type, with the MonsterStats::max_hp of that type as its
    /// Monster::max_hp. Its animations start again, and a facing outside [-pi, pi] is brought into it. The hit points
    /// are clamped to [0, Monster::max_hp], and the cooldown to [0, MonsterStats::attack_interval]. A monster
    /// put without hit points is dead: it stays at the position, out of the crowd, and dormant. A monster put awake
    /// alerts no others.
    ///
    /// \throws std::out_of_range if there is no such monster.
    void place(std::size_t index, const MonsterPlacement& placement);

private:
    /// Adds monster `index` to the crowd at `position`, and sets its Monster from the crowd.
    void add_agent(std::size_t index, const glm::vec3& position);
    /// Takes monster `index` out of the crowd, if it is in it, so that it no longer moves.
    void remove_agent(std::size_t index);
    /// Copies the positions and velocities of the crowd into monsters_.
    void read_crowd();
    /// Lets the crowd keep monster `index`, which has an agent, apart from the others, or not, see
    /// DT_CROWD_SEPARATION.
    void set_separation(std::size_t index, bool separate);
    /// The fastest speed of a monster of type `type` that stands at `position`, in metres per second:
    /// MonsterStats::speed of the type, slowed down by the water there, see set_water().
    float max_speed(MonsterType type, const glm::vec3& position) const;
    /// Sets the fastest speed of each monster in the crowd for where it stands, see max_speed().
    void slow_down_in_water();
    /// Whether monster `index` is awake and in the crowd, so that update() sends it towards the player.
    bool goes_for_player(std::size_t index) const;
    /// Whether monster `index` is on the mesh, so that the crowd moves it.
    bool on_mesh(std::size_t index) const;
    /// Moves monster `index`, which is on the mesh, towards `position` along the mesh, as far as the mesh allows, see
    /// dtNavMeshQuery::moveAlongSurface(). Its corridor starts again at the new position, and update() sends it to the
    /// player again if it approaches them.
    void move_along_mesh(std::size_t index, const glm::vec3& position);
    /// Whether monster `index` hears a sound at `source`, whose point of the mesh is `point`, from up to `reach` away,
    /// see Monsters.
    bool hears(std::size_t index, const glm::vec3& source, const glm::vec3& point, float reach) const;
    /// Makes the dormant monsters that notice the player wake, see Monsters, if it is time for them to look out again
    /// after a frame of `dt` seconds, see kMonsterSenseInterval.
    ///
    /// \param dt        The duration of the frame, in seconds.
    /// \param player      The player's body.
    /// \param player_eyes Where the player's eyes are, which a monster sees.
    /// \param reachable   Whether there is a point of the mesh under the player's feet.
    /// \param target      That point, if there is one.
    /// \param sees        Whether a monster sees the player.
    void sense(float dt, const VerticalCylinder& player, const glm::vec3& player_eyes, bool reachable,
               const glm::vec3& target, const SightTest& sees);
    /// Lets the awake monsters that have been far from `player` for long become dormant, after a frame of `dt` seconds,
    /// see Monsters.
    void forget(float dt, const VerticalCylinder& player);
    /// Makes monster `index` dormant: it stops where it is.
    void make_dormant(std::size_t index);
    /// Adds a monster to monsters_ as place() puts it, and to the crowd if it is alive.
    void add_monster(const MonsterPlacement& placement);

    MonsterConfig config_;
    /// The water of the level, see set_water().
    std::optional<float> water_level_;
    WadingSlowdown wading_slowdown_;
    std::unique_ptr<NavMesh> nav_mesh_;
    std::unique_ptr<dtCrowd, void (*)(dtCrowd*)> crowd_;
    std::vector<Monster> monsters_;
    std::vector<int> agents_;  ///< The index of each monster in the crowd.
    /// Whether each monster walks towards the player now, or stands near them, see Monsters.
    std::vector<bool> approaching_;
    /// Where each monster that approaches the player was last sent, so it is sent again only when the player moved.
    std::vector<std::optional<glm::vec3>> targets_;
    /// How many monsters there were at the start, see add().
    std::size_t spawn_count_ = 0;
    /// Where each monster stood before the last update(), for move_out_of(), which clears it.
    std::vector<glm::vec3> positions_before_update_;
    /// How long until the dormant monsters look out for the player again, in seconds, see kMonsterSenseInterval.
    float sense_wait_ = 0.0f;
};

/// Whether a monster with the body `monster` reaches the player's body `player` to attack it: the gap between the
/// bodies, horizontally, is `reach` at most, and their heights overlap, by more than touching, so that a monster
/// doesn't reach a player who stands on its head, nor one who flies above it.
bool within_attack_reach(const VerticalCylinder& monster, const VerticalCylinder& player, float reach);

/// How often dormant monsters look out for the player, in seconds, see Monsters. The sight of each takes a ray through
/// the level, too much for every frame.
inline constexpr float kMonsterSenseInterval = 0.25f;

/// How many living monsters more than those of the start the crowd keeps room for, see Monsters::add().
inline constexpr std::size_t kMaxAddedMonsters = 32;

/// How high above its feet a monster's eyes are, as a part of its height, for its sight, see Monsters. It looks for the
/// player's eyes, which Monsters::update() is told.
inline constexpr float kMonsterEyeHeight = 0.9f;

/// How far above or below a monster geometry_changed() looks for the mesh for a monster whose polygon is gone, in
/// metres: more than the height of the layers of the room layout.
inline constexpr float kMonsterDropHeight = 4.0f;

/// How far above or below the player's feet the monsters look for the floor to walk to, in metres: the whole height of
/// a debug level, so they find the floor under a player who swims or flies anywhere in it.
inline constexpr float kMonsterTargetHeight = 20.0f;

/// How far apart the bodies of the player and a monster may be for the player to push the monster, in metres, see
/// Monsters::push(). The player stops when the bodies touch, see find_contact(), but a little apart, as the pushes of
/// move_and_slide() are rounded.
inline constexpr float kMonsterPushContact = 0.01f;

/// How much further from a player who stands on monsters the other monsters stop, in metres, see Monsters::update(),
/// so that they leave room for those that make way. In a passage too narrow for monsters to pass each other, those
/// that walk in would press the line together, and keep a gap from opening under the player. Chosen by trying: with
/// it, a player on a line of monsters in a passage 1.4 m wide drops between them within about 2 s.
inline constexpr float kMonsterMakeWayGap = 2.0f;

/// How far the player must move from where the monsters were sent for them to be sent to the player's new position, in
/// metres. Sending them asks for new paths, so it isn't done in every frame.
inline constexpr float kMonsterRetargetDistance = 0.5f;

/// How near the player, in metres of the gap between their bodies, a monster level with them walks to a point beside
/// them rather than to their feet, see Monsters::update(), if it can walk straight to that point on the mesh.
inline constexpr float kMonsterNearGap = 2.0f;

/// How far beyond the gap where it stops a monster near the player aims, in metres: at its point beside the player,
/// its body would overlap the player's by kMonsterAimBeyond less MonsterConfig::approach_distance. Detour slows a
/// monster down near the end of its path, so that it would creep the last centimetres to a point at the gap where it
/// stops; aiming beyond it, the monster reaches that gap still walking.
inline constexpr float kMonsterAimBeyond = 0.15f;

/// How far the point beside the player that a monster near them walks to must move for the monster to be sent to it
/// again, in metres, see kMonsterNearGap.
inline constexpr float kMonsterNearRetargetDistance = 0.05f;

}  // namespace manifold
