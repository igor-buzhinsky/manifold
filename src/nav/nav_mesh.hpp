#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>

#include "world/geometry.hpp"
#include "world/world.hpp"

// Detour's own names.
class dtNavMesh;       // NOLINT(readability-identifier-naming)
class dtNavMeshQuery;  // NOLINT(readability-identifier-naming)
class dtQueryFilter;   // NOLINT(readability-identifier-naming)

namespace manifold {

/// The size of the bodies that walk on a navigation mesh, and where they can walk, see NavMesh.
struct NavAgent {
    float radius = 0.4f;  ///< Radius of the body, in metres. The mesh keeps this far from walls and blocks.
    float height = 1.6f;  ///< Height of the body, in metres. The mesh leaves out places with less room above.
    /// The highest step that the body walks up or down, in metres. Higher edges, such as the sides of a block, are
    /// walls, and lower ones join the floors on both sides.
    float max_climb = 0.25f;
    float max_slope = 0.785398f;  ///< The steepest slope that the body walks on, in radians: 45 degrees by default.
};

/// A segment of the navigation mesh for drawing it, see NavMesh::edges(): from one point to the other.
using NavEdge = std::array<glm::vec3, 2>;

/// A path of sound on a NavMesh, see NavMesh::find_sound_path().
struct SoundPath {
    std::vector<glm::vec3> points;  ///< The points where it turns, as of NavMesh::find_path().
    std::size_t closed_doors = 0;   ///< How many doors that aren't passable it goes through.
};

/// A navigation mesh: the floors of a level where a body of a given size can stand, as convex polygons, and paths on
/// them. Built with Recast and searched with Detour.
///
/// The mesh is built from the level's geometry as it is in 3D: its floor, its obstacles and its ramps, so it works for
/// every layout, also for floors above each other, joined by ramps. Each obstacle and ramp is a solid, and whatever
/// is flat enough on top of one is a floor too, if there is room above it. The level bounds are walls.
///
/// The level is split into square tiles of kNavTileSize, each built on its own, on several threads at once, and a
/// change of the geometry in a small area only builds the tiles there again, see rebuild(). Obstacles aren't
/// rasterized as triangles: Recast's voxels are filled where they stand, which is much faster for the high walls of
/// room levels.
///
/// Doors are built open: only their frames are obstacles. The polygons in the opening of each door, and up to a radius
/// of the body away from its blocker on both sides, are the door's, see set_door_passable(), and paths don't go
/// through those of a door that isn't passable, except those of sound, see find_sound_path().
///
/// Positions are in the coordinates of the world. Paths are searched along the polygons that a body can walk on, and
/// then straightened, so they turn only at corners.
class NavMesh {
public:
    /// Builds the mesh of `world` for bodies of the size `agent`. All doors are passable.
    ///
    /// \throws std::runtime_error if Recast or Detour fail, e.g. out of memory.
    NavMesh(const World& world, const NavAgent& agent);
    ~NavMesh();
    NavMesh(const NavMesh&) = delete;
    NavMesh& operator=(const NavMesh&) = delete;
    NavMesh(NavMesh&&) = delete;
    NavMesh& operator=(NavMesh&&) = delete;

    /// Builds the tiles that overlap `area` again from `world`, e.g. after an obstacle there disappeared, which must
    /// have the same bounds and doors as the world that the mesh was built from. Paths over these tiles must be
    /// searched again: the polygons of the old tiles are gone. The doors keep whether they are passable.
    ///
    /// \throws std::invalid_argument if the bounds or the number of doors differ.
    /// \throws std::runtime_error if Recast or Detour fail.
    void rebuild(const World& world, const Box2& area);

    /// Lets paths go through door `index` of World::doors(), or not.
    ///
    /// \throws std::out_of_range if there is no such door.
    void set_door_passable(std::size_t index, bool passable);
    /// Whether paths may go through door `index` of World::doors(), see set_door_passable().
    ///
    /// \throws std::out_of_range if there is no such door.
    bool door_passable(std::size_t index) const { return door_passable_.at(index); }
    /// Whether `point` is on the floor of door `index` of World::doors(), see NavMesh: within the door's blocker,
    /// deeper by the body's radius and a voxel on both sides, and from NavAgent::max_climb below the door's floor up to
    /// its top. A body that stands there when the door stops being passable is moved off the door's polygons, so
    /// a door shouldn't close while a body stands there.
    ///
    /// \throws std::out_of_range if there is no such door.
    bool in_door_zone(std::size_t index, const glm::vec3& point) const;
    /// The door whose polygon the polygon `polygon` of the Detour mesh is, as a polygon whose center is in the door's
    /// zone (see in_door_zone()), or up to about half a voxel outside it, is, or nothing for a polygon of the floor or
    /// one that doesn't exist. Of doors whose zones overlap, the first one has the polygon.
    std::optional<std::size_t> polygon_door(std::uint32_t polygon) const;

    /// The point of a polygon that a body can walk on nearest to `point`, within `half_extents` of it along each axis.
    ///
    /// \return The point, or nothing if there is no such polygon there.
    std::optional<glm::vec3> nearest_point(const glm::vec3& point, const glm::vec3& half_extents) const;

    /// A path for a body from `from` to `to`, both near the mesh (see kNavSearchExtents): the points where it turns,
    /// from the nearest point of the mesh to `from` to the one to `to`. If `to` can't be reached, the path leads to the
    /// reachable point nearest to it.
    ///
    /// \return The points, at least two, or nothing if `from` or `to` is not near the mesh.
    std::optional<std::vector<glm::vec3>> find_path(const glm::vec3& from, const glm::vec3& to) const;
    /// A path of sound from `from` to `to`, as find_path() finds, which also goes through doors that aren't passable,
    /// though it goes around them through passable ones, unless that way is about 10 m longer or more.
    ///
    /// \return The path, or nothing if `from` or `to` is not near the mesh.
    std::optional<SoundPath> find_sound_path(const glm::vec3& from, const glm::vec3& to) const;

    /// The edges of all polygons, a little above them, for drawing the mesh. The edges between two polygons come twice.
    std::vector<NavEdge> edges() const;

    /// How many polygons the mesh has.
    std::size_t polygon_count() const;
    /// How many tiles have polygons.
    std::size_t tile_count() const;

    /// The size of the bodies that the mesh is for.
    const NavAgent& agent() const { return agent_; }

    /// The Detour mesh, for a crowd of bodies on it, see Monsters.
    dtNavMesh& detour_mesh() { return *mesh_; }
    /// The filter of the polygons that bodies may walk on, which leaves out the doors that aren't passable.
    const dtQueryFilter& filter() const { return *filter_; }

private:
    /// Columns and rows of tiles, both ends included. Columns go along +x from x_min, and rows along -y from y_max, as
    /// Detour's tiles go along its own x and z.
    struct TileRange {
        int first_column = 0;
        int last_column = 0;
        int first_row = 0;
        int last_row = 0;
    };

    /// A path of find_path() or find_sound_path(), with the polygons it crosses, in order.
    struct SearchedPath {
        std::vector<glm::vec3> points;
        std::vector<std::uint32_t> corridor;
    };

    /// Finds a path as find_path() does, on the polygons that `filter` lets through, at their costs.
    std::optional<SearchedPath> search_path(const glm::vec3& from, const glm::vec3& to,
                                            const dtQueryFilter& filter) const;
    /// Builds the tiles of `range` from `world`, replacing the old ones, if any. The tiles are built on as many threads
    /// as the machine has, and then added to the mesh in order, so the mesh is the same however many there are. If
    /// building one fails, none is replaced; if Detour fails to add one, e.g. out of memory, the mesh is left partly
    /// rebuilt, without the polygons of the doors found again.
    void build_tiles(const World& world, const TileRange& range);
    /// Finds the polygons of each door, see polygon_door(), for door_polygons_ and polygon_doors_, after tiles were
    /// built.
    void find_door_polygons();
    /// Sets the flags of the polygons of door `index`, as door_passable_ says.
    void set_door_flags(std::size_t index);

    NavAgent agent_;
    WorldBounds bounds_;
    std::vector<Door> doors_;
    std::vector<bool> door_passable_;
    /// The polygons of each door, see polygon_door(), and the door of each of them, so that a door that opens or
    /// closes changes the flags of its own polygons only.
    std::vector<std::vector<std::uint32_t>> door_polygons_;
    std::unordered_map<std::uint32_t, std::size_t> polygon_doors_;
    int tile_columns_ = 0;
    int tile_rows_ = 0;
    std::unique_ptr<dtNavMesh, void (*)(dtNavMesh*)> mesh_;
    std::unique_ptr<dtNavMeshQuery, void (*)(dtNavMeshQuery*)> query_;
    std::unique_ptr<dtQueryFilter> filter_;
    /// The filter of find_sound_path(): all polygons, with those of doors that aren't passable costlier.
    std::unique_ptr<dtQueryFilter> sound_filter_;
};

/// Side of the square tiles of a NavMesh, in metres.
inline constexpr float kNavTileSize = 6.4f;

/// How far from a point NavMesh::find_path() looks for the mesh, along each axis, in metres: horizontally a little,
/// vertically enough for a point at the feet of a body that jumps.
inline constexpr glm::vec3 kNavSearchExtents{1.0f, 1.0f, 2.0f};

}  // namespace manifold
