#include "nav/nav_mesh.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "door_level.hpp"
#include "level/level.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

/// A level 20 x 20 m and 10 m high, centered on the origin.
World empty_world() {
    return World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 10.0f});
}

/// Adds a wall along y at x = 0 across the whole level, 0.4 m thick and 3 m high, which splits it into two halves.
void add_dividing_wall(World& world) {
    world.add_obstacle({.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {0.2f, 10.0f}, .height = 3.0f});
}

float path_length(const std::vector<glm::vec3>& path) {
    float length = 0.0f;
    for (std::size_t i = 1; i < path.size(); ++i) {
        length += glm::distance(path[i - 1], path[i]);
    }
    return length;
}

/// Horizontal distance between two points.
float horizontal_distance(const glm::vec3& a, const glm::vec3& b) { return glm::distance(glm::vec2(a), glm::vec2(b)); }

TEST(NavMeshTest, APathOverAnEmptyFloorIsStraight) {
    const NavMesh mesh(empty_world(), NavAgent{});
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path({-5.0f, 1.0f, 0.0f}, {5.0f, -1.0f, 0.0f});
    ASSERT_TRUE(path.has_value());
    ASSERT_EQ(path->size(), 2U);
    EXPECT_LT(horizontal_distance(path->front(), {-5.0f, 1.0f, 0.0f}), 0.01f);
    EXPECT_LT(horizontal_distance(path->back(), {5.0f, -1.0f, 0.0f}), 0.01f);
    // The detail mesh follows the floor within a voxel's height.
    EXPECT_NEAR(path->back().z, 0.0f, 0.1f);
}

TEST(NavMeshTest, TilesCoverTheLevel) {
    const NavMesh mesh(empty_world(), NavAgent{});
    // 20 m in tiles of 6.4 m: 4 along each side.
    EXPECT_EQ(mesh.tile_count(), 16U);
    EXPECT_GE(mesh.polygon_count(), 16U);
}

TEST(NavMeshTest, TheMeshKeepsARadiusAwayFromTheLevelWalls) {
    const NavAgent agent;
    const NavMesh mesh(empty_world(), agent);
    const std::optional<glm::vec3> nearest = mesh.nearest_point({9.9f, 0.0f, 0.0f}, glm::vec3(1.0f));
    ASSERT_TRUE(nearest.has_value());
    EXPECT_NEAR(nearest->x, 10.0f - agent.radius, 0.1f);
    for (const NavEdge& edge : mesh.edges()) {
        for (const glm::vec3& point : edge) {
            EXPECT_LE(std::abs(point.x), 10.0f - agent.radius + 0.01f);
            EXPECT_LE(std::abs(point.y), 10.0f - agent.radius + 0.01f);
        }
    }
}

TEST(NavMeshTest, APathGoesAroundAWall) {
    World world = empty_world();
    // From y = -6 to 6, so the way around is at either end.
    world.add_obstacle({.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {0.2f, 6.0f}, .height = 3.0f});
    const NavMesh mesh(world, NavAgent{});
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path({-3.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f});
    ASSERT_TRUE(path.has_value());
    EXPECT_GT(path->size(), 2U);
    EXPECT_LT(horizontal_distance(path->back(), {3.0f, 0.0f, 0.0f}), 0.01f);
    // Around an end of the wall, a radius away from it: at least 2 * sqrt(3^2 + 6.4^2).
    EXPECT_GT(path_length(*path), 14.0f);
}

TEST(NavMeshTest, APathToAnUnreachablePlaceEndsAsNearAsItCanGet) {
    World world = empty_world();
    add_dividing_wall(world);
    const NavMesh mesh(world, NavAgent{});
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path({-5.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f});
    ASSERT_TRUE(path.has_value());
    EXPECT_LT(path->back().x, 0.0f);
    EXPECT_GT(path->back().x, -1.0f);
}

TEST(NavMeshTest, NoPathStartsFarFromTheMesh) {
    const NavMesh mesh(empty_world(), NavAgent{});
    EXPECT_FALSE(mesh.find_path({0.0f, 0.0f, 5.0f}, {1.0f, 0.0f, 0.0f}).has_value());
    EXPECT_FALSE(mesh.nearest_point({0.0f, 0.0f, 5.0f}, glm::vec3(1.0f)).has_value());
}

/// A slab 6 x 6 m from z = 3 to 3.3, with the floor under it, and a ramp from the floor at x = 9 up to its top along
/// -x.
World world_with_slab(float ramp_length) {
    World world = empty_world();
    world.add_obstacle({.base_center = {0.0f, 0.0f, 3.0f}, .half_size = {3.0f, 3.0f}, .height = 0.3f});
    world.add_ramp({.base_center = {3.0f + (ramp_length / 2.0f), 0.0f, 0.0f},
                    .half_length = ramp_length / 2.0f,
                    .half_width = 1.0f,
                    .rise = 3.3f,
                    .yaw = std::numbers::pi_v<float>});
    return world;
}

TEST(NavMeshTest, PathsLeadToFloorsAboveEachOther) {
    // The ramp rises at 29 degrees.
    const NavMesh mesh(world_with_slab(6.0f), NavAgent{});
    const glm::vec3 start{-8.0f, -8.0f, 0.0f};
    const std::optional<std::vector<glm::vec3>> below = mesh.find_path(start, {0.0f, 0.0f, 0.0f});
    ASSERT_TRUE(below.has_value());
    EXPECT_LT(horizontal_distance(below->back(), {0.0f, 0.0f, 0.0f}), 0.01f);
    EXPECT_NEAR(below->back().z, 0.0f, 0.1f);
    const std::optional<std::vector<glm::vec3>> above = mesh.find_path(start, {0.0f, 0.0f, 3.3f});
    ASSERT_TRUE(above.has_value());
    EXPECT_LT(horizontal_distance(above->back(), {0.0f, 0.0f, 0.0f}), 0.01f);
    EXPECT_NEAR(above->back().z, 3.3f, 0.1f);
    // Up the ramp, which starts at x = 9.
    EXPECT_GT(path_length(*above), 20.0f);
}

TEST(NavMeshTest, SolidsHaveNoFloorInside) {
    // A block 8 x 8 m and 3 m high, and a ramp that is 3.3 m high at its end, with room for a body under its top.
    World world = world_with_slab(6.0f);
    world.add_obstacle({.base_center = {-5.0f, -5.0f, 0.0f}, .half_size = {4.0f, 4.0f}, .height = 3.0f});
    const NavMesh mesh(world, NavAgent{});
    // Detour finds the polygons near a point by their bounding boxes, so the nearest point may be on the slope above,
    // or beside the ramp, whose sides are 1 m away, but not on a floor inside.
    const glm::vec3 near{0.5f, 0.5f, 0.5f};
    for (const glm::vec3& inside : {glm::vec3(-5.0f, -5.0f, 0.0f), glm::vec3(4.0f, 0.0f, 0.0f)}) {
        const std::optional<glm::vec3> nearest = mesh.nearest_point(inside, near);
        if (nearest) {
            EXPECT_TRUE(nearest->z > 2.0f || horizontal_distance(*nearest, inside) > 1.0f)
                << nearest->x << ", " << nearest->y << ", " << nearest->z;
        }
    }
    const std::optional<glm::vec3> top = mesh.nearest_point({-5.0f, -5.0f, 3.0f}, near);
    ASSERT_TRUE(top.has_value());
    EXPECT_NEAR(top->z, 3.0f, 0.1f);
}

TEST(NavMeshTest, ARampSteeperThanTheLimitLeadsNowhere) {
    // 3.3 m up over 2 m: 59 degrees, more than the 45 of NavAgent.
    const NavMesh mesh(world_with_slab(2.0f), NavAgent{});
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path({-8.0f, -8.0f, 0.0f}, {0.0f, 0.0f, 3.3f});
    // The nearest point that can be reached is on the floor.
    ASSERT_TRUE(path.has_value());
    EXPECT_NEAR(path->back().z, 0.0f, 0.1f);
}

TEST(NavMeshTest, PathsDontGoThroughADoorThatIsntPassable) {
    // A wall with a door in the middle from x = -3 to 3, open beyond.
    const Level level = make_door_level();
    NavMesh mesh(level.world, NavAgent{});
    const glm::vec3 from{0.0f, -3.0f, 0.0f};
    const glm::vec3 to{0.0f, 3.0f, 0.0f};
    const std::optional<std::vector<glm::vec3>> through = mesh.find_path(from, to);
    ASSERT_TRUE(through.has_value());
    EXPECT_NEAR(path_length(*through), 6.0f, 0.01f);
    EXPECT_TRUE(mesh.in_door_zone(0, {0.0f, 0.0f, 0.0f}));
    EXPECT_TRUE(mesh.in_door_zone(0, {0.0f, -0.5f, 0.0f}));
    EXPECT_FALSE(mesh.in_door_zone(0, {0.0f, -1.0f, 0.0f}));
    EXPECT_FALSE(mesh.in_door_zone(0, {0.0f, 0.0f, 4.0f}));

    EXPECT_FALSE(mesh.polygon_door(0).has_value());

    mesh.set_door_passable(0, false);
    EXPECT_FALSE(mesh.door_passable(0));
    const std::optional<std::vector<glm::vec3>> around = mesh.find_path(from, to);
    ASSERT_TRUE(around.has_value());
    EXPECT_LT(horizontal_distance(around->back(), to), 0.01f);
    // Around an end of the wall at x = 3: at least 2 * sqrt(3^2 + 3^2).
    EXPECT_GT(path_length(*around), 8.4f);

    mesh.set_door_passable(0, true);
    const std::optional<std::vector<glm::vec3>> again = mesh.find_path(from, to);
    ASSERT_TRUE(again.has_value());
    EXPECT_NEAR(path_length(*again), 6.0f, 0.01f);
    EXPECT_THROW(mesh.set_door_passable(1, false), std::out_of_range);
}

TEST(NavMeshTest, PathsStopOutsideTheZoneOfADoorThatIsntPassableOnBothSides) {
    // A wall along x at y = 0 with a door 2 m wide in the middle.
    World world = empty_world();
    for (const float x : {-5.5f, 5.5f}) {
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {4.5f, 0.2f}, .height = 3.0f});
    }
    world.add_door({.base_center = {0.0f, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    // The edges of the zone, half the door's thickness, the radius and a voxel from its middle, lie on the centers of
    // voxels for a radius of 0.4 m, at 0.55 m, and on their borders for 0.35 m, at 0.5 m.
    for (const float radius : {0.4f, 0.35f}) {
        NavMesh mesh(world, NavAgent{.radius = radius});
        mesh.set_door_passable(0, false);
        for (const float side : {-1.0f, 1.0f}) {
            const std::optional<std::vector<glm::vec3>> path =
                mesh.find_path({3.0f, 5.0f * side, 0.0f}, {0.0f, -5.0f * side, 0.0f});
            ASSERT_TRUE(path.has_value());
            EXPECT_FALSE(mesh.in_door_zone(0, path->back()))
                << "radius " << radius << ", side " << side << ", y " << path->back().y;
        }
    }
}

/// How far from the side of a block with the half size `half_size` along `direction`, a unit vector from its center,
/// the path from 6 m beyond that side to just beside it ends: where the mesh stops before the side.
float gap_beside(const NavMesh& mesh, const glm::vec2& center, const glm::vec2& direction, float half_size) {
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path(
        {center + ((half_size + 6.0f) * direction), 0.0f}, {center + ((half_size + 0.1f) * direction), 0.0f});
    return path ? glm::dot(glm::vec2(path->back()) - center, direction) - half_size : -1.0f;
}

TEST(NavMeshTest, EachDoorLetsPathsThroughItselfOnly) {
    // A wall along x at y = 0 across the whole level, with doors 2 m wide at x = -4 and 4.
    World world = empty_world();
    for (const float x : {-7.5f, 0.0f, 7.5f}) {
        const float half_length = x == 0.0f ? 3.0f : 2.5f;
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {half_length, 0.2f}, .height = 3.0f});
    }
    for (const float x : {-4.0f, 4.0f}) {
        world.add_door({.base_center = {x, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    }
    NavMesh mesh(world, NavAgent{});
    const glm::vec3 from{-4.0f, -3.0f, 0.0f};
    const glm::vec3 to{-4.0f, 3.0f, 0.0f};
    mesh.set_door_passable(0, false);
    // Through the other door, 8 m away along the wall.
    const std::optional<std::vector<glm::vec3>> around = mesh.find_path(from, to);
    ASSERT_TRUE(around.has_value());
    EXPECT_LT(horizontal_distance(around->back(), to), 0.01f);
    EXPECT_GT(path_length(*around), 16.0f);
    mesh.set_door_passable(1, false);
    const std::optional<std::vector<glm::vec3>> closed = mesh.find_path(from, to);
    ASSERT_TRUE(closed.has_value());
    EXPECT_GT(horizontal_distance(closed->back(), to), 2.0f);
    mesh.set_door_passable(0, true);
    const std::optional<std::vector<glm::vec3>> through = mesh.find_path(from, to);
    ASSERT_TRUE(through.has_value());
    EXPECT_NEAR(path_length(*through), 6.0f, 0.01f);
    // So after building the tiles of a door again.
    mesh.rebuild(world, {.min = {-5.0f, -1.0f}, .max = {-3.0f, 1.0f}});
    mesh.set_door_passable(0, false);
    mesh.set_door_passable(1, true);
    const std::optional<std::vector<glm::vec3>> rebuilt = mesh.find_path(from, to);
    ASSERT_TRUE(rebuilt.has_value());
    EXPECT_GT(path_length(*rebuilt), 16.0f);
}

TEST(NavMeshTest, SoundGoesThroughClosedDoorsUnlessTheWayAroundIsShort) {
    // A wall along x at y = 0 across the whole level, with doors 2 m wide at x = -4 and 4.
    World world = empty_world();
    for (const float x : {-7.5f, 0.0f, 7.5f}) {
        const float half_length = x == 0.0f ? 3.0f : 2.5f;
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {half_length, 0.2f}, .height = 3.0f});
    }
    for (const float x : {-4.0f, 4.0f}) {
        world.add_door({.base_center = {x, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    }
    NavMesh mesh(world, NavAgent{});
    const std::optional<SoundPath> open = mesh.find_sound_path({-4.0f, -3.0f, 0.0f}, {-4.0f, 3.0f, 0.0f});
    ASSERT_TRUE(open.has_value());
    EXPECT_NEAR(path_length(open->points), 6.0f, 0.01f);
    EXPECT_EQ(open->closed_doors, 0U);
    // Through the closed door, not around through the other one, more than 10 m longer.
    mesh.set_door_passable(0, false);
    const std::optional<SoundPath> through = mesh.find_sound_path({-4.0f, -3.0f, 0.0f}, {-4.0f, 3.0f, 0.0f});
    ASSERT_TRUE(through.has_value());
    EXPECT_NEAR(path_length(through->points), 6.0f, 0.01f);
    EXPECT_EQ(through->closed_doors, 1U);
    // From the middle, the ways through both doors are as long: through the open one.
    const std::optional<SoundPath> middle = mesh.find_sound_path({0.0f, -2.0f, 0.0f}, {0.0f, 2.0f, 0.0f});
    ASSERT_TRUE(middle.has_value());
    EXPECT_GT(middle->points[1].x, 2.0f);
    EXPECT_EQ(middle->closed_doors, 0U);
    // After tiles elsewhere are built again, the closed door is still known, and opens.
    mesh.set_door_passable(1, false);
    mesh.rebuild(world, {.min = {6.0f, -1.0f}, .max = {8.0f, 1.0f}});
    const std::optional<SoundPath> closed = mesh.find_sound_path({0.0f, -2.0f, 0.0f}, {0.0f, 2.0f, 0.0f});
    ASSERT_TRUE(closed.has_value());
    EXPECT_EQ(closed->closed_doors, 1U);
    mesh.set_door_passable(0, true);
    const std::optional<std::vector<glm::vec3>> walked = mesh.find_path({-4.0f, -3.0f, 0.0f}, {-4.0f, 3.0f, 0.0f});
    ASSERT_TRUE(walked.has_value());
    EXPECT_NEAR(path_length(*walked), 6.0f, 0.01f);
}

TEST(NavMeshTest, TheMeshKeepsTheRadiusFromEachSideOfABlock) {
    // A block 2 m wide, whose sides lie on the borders of voxels.
    World world = empty_world();
    world.add_obstacle({.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {1.0f, 1.0f}, .height = 3.0f});
    const NavMesh mesh(world, NavAgent{});
    for (const glm::vec2& direction :
         {glm::vec2(1.0f, 0.0f), glm::vec2(-1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec2(0.0f, -1.0f)}) {
        const float gap = gap_beside(mesh, {0.0f, 0.0f}, direction, 1.0f);
        // Up to a voxel more, and the simplification of the contours.
        EXPECT_GE(gap, NavAgent{}.radius - 0.01f) << direction.x << ", " << direction.y;
        EXPECT_LE(gap, NavAgent{}.radius + 0.15f) << direction.x << ", " << direction.y;
    }
}

TEST(NavMeshTest, ATurnedBlockIsSolidWithAFloorOnTop) {
    World world = empty_world();
    const float yaw = 0.5f;
    world.add_obstacle({.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {2.0f, 1.5f}, .height = 1.0f, .yaw = yaw});
    const NavMesh mesh(world, NavAgent{});
    const glm::vec2 u{std::cos(yaw), std::sin(yaw)};
    const glm::vec2 v{-u.y, u.x};
    for (const auto& [direction, half_size] :
         {std::pair{u, 2.0f}, std::pair{-u, 2.0f}, std::pair{v, 1.5f}, std::pair{-v, 1.5f}}) {
        const float gap = gap_beside(mesh, {0.0f, 0.0f}, direction, half_size);
        EXPECT_GE(gap, NavAgent{}.radius - 0.01f) << direction.x << ", " << direction.y;
        EXPECT_LE(gap, NavAgent{}.radius + 0.2f) << direction.x << ", " << direction.y;
    }
    // Its top is a floor, and inside it there is none.
    const std::optional<glm::vec3> top = mesh.nearest_point({0.5f, 0.5f, 1.0f}, {0.01f, 0.01f, 0.1f});
    ASSERT_TRUE(top.has_value());
    EXPECT_LT(horizontal_distance(*top, {0.5f, 0.5f, 0.0f}), 0.01f);
    EXPECT_NEAR(top->z, 1.0f, 0.1f);
    const std::optional<glm::vec3> inside = mesh.nearest_point({0.5f, 0.5f, 0.0f}, {0.01f, 0.01f, 0.1f});
    EXPECT_TRUE(!inside.has_value() || horizontal_distance(*inside, {0.5f, 0.5f, 0.0f}) > 0.5f);
}

TEST(NavMeshTest, RebuildingFollowsAChangeOfTheGeometry) {
    World divided = empty_world();
    add_dividing_wall(divided);
    NavMesh mesh(divided, NavAgent{});
    const glm::vec3 from{-5.0f, 0.0f, 0.0f};
    const glm::vec3 to{5.0f, 0.0f, 0.0f};
    ASSERT_GT(horizontal_distance(mesh.find_path(from, to)->back(), to), 4.0f);

    // The wall disappears. Rebuilding elsewhere changes nothing.
    const World open = empty_world();
    mesh.rebuild(open, {.min = {6.0f, 6.0f}, .max = {9.0f, 9.0f}});
    EXPECT_GT(horizontal_distance(mesh.find_path(from, to)->back(), to), 4.0f);
    mesh.rebuild(open, {.min = {-0.2f, -10.0f}, .max = {0.2f, 10.0f}});
    const std::optional<std::vector<glm::vec3>> path = mesh.find_path(from, to);
    ASSERT_TRUE(path.has_value());
    EXPECT_NEAR(path_length(*path), 10.0f, 0.01f);
    EXPECT_EQ(mesh.tile_count(), 16U);
}

TEST(NavMeshTest, OnlyAWorldOfTheSameBoundsAndDoorsCanRebuildTheMesh) {
    NavMesh mesh(empty_world(), NavAgent{});
    const World larger({.x_min = -20.0f, .x_max = 20.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 10.0f});
    EXPECT_THROW(mesh.rebuild(larger, {.min = glm::vec2(0.0f), .max = glm::vec2(1.0f)}), std::invalid_argument);
    World with_door = empty_world();
    with_door.add_door({.base_center = {0.0f, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    EXPECT_THROW(mesh.rebuild(with_door, {.min = glm::vec2(0.0f), .max = glm::vec2(1.0f)}), std::invalid_argument);
}

}  // namespace
}  // namespace manifold
