#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec3.hpp>

#include "nav/nav_mesh.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/world.hpp"

class dtCrowd;  // NOLINT(readability-identifier-naming): Detour's own name.

namespace manifold {

/// The size of the bodies of monsters of `config`, for their navigation mesh.
NavAgent monster_agent(const MonsterConfig& config);

/// The monsters of a level, with the navigation mesh they walk on.
///
/// The monsters are a crowd of Detour: each follows its path along the mesh (see NavMesh), keeping clear of the
/// others, and steers around them. For now, each walks towards the player, the shortest way that the mesh allows, until
/// the gap between their bodies is MonsterConfig::approach_distance, and stands there until it grows by
/// kMonsterResumeGap. A monster that can't reach the player goes as near as it can, also under a player who swims or
/// flies up to kMonsterTargetHeight above a floor, where it stands, since it doesn't come near enough to stop. Monsters
/// stay on the floors of the mesh: they can't fly or swim, but walk on the floor under water as on dry ground.
///
/// Monsters don't block the player, nor the player them, for now.
class Monsters {
public:
    /// Builds the navigation mesh of `world`, and puts a monster of `config` at each of `spawns`, on the mesh near it.
    /// A monster whose spawn isn't near the mesh stays where it is, and doesn't move. All doors are passable until
    /// set_door_passable() says otherwise.
    ///
    /// \throws std::runtime_error if the mesh can't be built.
    Monsters(const World& world, const MonsterConfig& config, std::span<const MonsterSpawn> spawns);
    ~Monsters();
    Monsters(const Monsters&) = delete;
    Monsters& operator=(const Monsters&) = delete;
    Monsters(Monsters&&) = delete;
    Monsters& operator=(Monsters&&) = delete;

    /// The monsters, in the order of their spawns.
    std::span<const Monster> monsters() const { return monsters_; }
    /// The navigation mesh that the monsters walk on.
    const NavMesh& nav_mesh() const { return *nav_mesh_; }

    /// Whether monster `index` stands on a polygon of door `door` of World::doors(), see NavMesh::polygon_door(). The
    /// crowd moves a monster off the polygon it stands on when that polygon may no longer be walked on, so a door
    /// shouldn't close while a monster stands on it.
    ///
    /// \throws std::out_of_range if there is no such monster.
    bool stands_on_door(std::size_t index, std::size_t door) const;

    /// Moves the monsters for a frame of `dt` seconds towards `player`, see Monsters.
    void update(float dt, const VerticalCylinder& player);

    /// Lets the monsters walk through door `index` of World::doors(), or not, see NavMesh::set_door_passable(). A
    /// monster whose path crossed a door that is no longer passable looks for another path.
    ///
    /// \throws std::out_of_range if there is no such door.
    void set_door_passable(std::size_t index, bool passable);

    /// Builds the navigation mesh again where the geometry of the world changed, e.g. where an obstacle disappeared,
    /// see NavMesh::rebuild(). The monsters search their paths again. A monster whose polygon is gone, or that stood
    /// away from the mesh, is put at the nearest point of the mesh within kMonsterDropHeight below or above it,
    /// standing still, e.g. on the floor under an obstacle that disappeared below it; one that is still away from the
    /// mesh stays where it is.
    ///
    /// \param world The world as it is now, with the same bounds and doors.
    /// \param area  Where it changed.
    void geometry_changed(const World& world, const Box2& area);

    /// Puts monster `index` at `position`, on the mesh near it, standing still, with `hp` hit points, e.g. as a save
    /// says. The hit points are clamped to [0, Monster::max_hp].
    ///
    /// \throws std::out_of_range if there is no such monster.
    void place(std::size_t index, const glm::vec3& position, int hp);

private:
    /// Adds monster `index` to the crowd at `position`, and sets its Monster from the crowd.
    void add_agent(std::size_t index, const glm::vec3& position);
    /// Copies the positions and velocities of the crowd into monsters_.
    void read_crowd();

    MonsterConfig config_;
    std::unique_ptr<NavMesh> nav_mesh_;
    std::unique_ptr<dtCrowd, void (*)(dtCrowd*)> crowd_;
    std::vector<Monster> monsters_;
    std::vector<int> agents_;  ///< The index of each monster in the crowd.
    /// Whether each monster walks towards the player now, or stands near them, see Monsters.
    std::vector<bool> approaching_;
    /// Where each monster that approaches the player was last sent, so it is sent again only when the player moved.
    std::vector<std::optional<glm::vec3>> targets_;
};

/// How far above or below a monster geometry_changed() looks for the mesh for a monster whose polygon is gone, in
/// metres: more than the height of the layers of the room layout.
inline constexpr float kMonsterDropHeight = 4.0f;

/// How far above or below the player's feet the monsters look for the floor to walk to, in metres: the whole height of
/// a debug level, so they find the floor under a player who swims or flies anywhere in it.
inline constexpr float kMonsterTargetHeight = 20.0f;

/// How far the player must move from where the monsters were sent for them to be sent to the player's new position, in
/// metres. Sending them asks for new paths, so it isn't done in every frame.
inline constexpr float kMonsterRetargetDistance = 0.5f;

}  // namespace manifold
