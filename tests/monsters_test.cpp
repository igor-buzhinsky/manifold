#include "nav/monsters.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "door_level.hpp"
#include "game.hpp"
#include "level/level.hpp"
#include "physics/collision.hpp"
#include "save/saved_game.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/obstacle.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

constexpr float kFrame = 0.02f;

World empty_world() {
    return World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 10.0f});
}

/// A wall along y at x = 0 across the whole level, which splits it into two halves.
Obstacle dividing_wall() { return {.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {0.2f, 10.0f}, .height = 3.0f}; }

/// The player's body, standing at `feet`.
VerticalCylinder player_at(const glm::vec3& feet) { return {.base = feet, .radius = 0.6f, .height = 1.8f}; }

/// The horizontal gap between the bodies of a monster and the player.
float gap(const Monster& monster, const VerticalCylinder& player) {
    return glm::distance(glm::vec2(monster.position), glm::vec2(player.base)) - monster.radius - player.radius;
}

/// Moves the monsters towards `player` for `seconds`, in frames of kFrame, and calls `check` after each frame.
void run(
    Monsters& monsters, const VerticalCylinder& player, float seconds, const std::function<void()>& check = [] {}) {
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds / kFrame)); ++frame) {
        monsters.update(kFrame, player);
        check();
    }
}

TEST(MonstersTest, MonstersStartAtTheirSpawnsWithFullHitPoints) {
    const MonsterConfig config;
    const std::vector<MonsterSpawn> spawns{{.position = {5.0f, 5.0f, 0.0f}}, {.position = {-5.0f, 2.0f, 0.0f}}};
    const Monsters monsters(empty_world(), config, spawns);
    ASSERT_EQ(monsters.monsters().size(), 2U);
    for (std::size_t i = 0; i < spawns.size(); ++i) {
        const Monster& monster = monsters.monsters()[i];
        EXPECT_LT(glm::distance(monster.position, spawns[i].position), 0.1f);
        EXPECT_EQ(monster.hp, config.max_hp);
        EXPECT_EQ(monster.max_hp, config.max_hp);
        EXPECT_EQ(monster.radius, config.radius);
        EXPECT_EQ(monster.height, config.height);
        EXPECT_EQ(monster.velocity, glm::vec3(0.0f));
    }
}

TEST(MonstersTest, MonstersApproachThePlayerAndStopNearThem) {
    const MonsterConfig config;
    Monsters monsters(empty_world(), config,
                      std::vector<MonsterSpawn>{{.position = {8.0f, 0.0f, 0.0f}}, {.position = {-7.0f, 6.0f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    float fastest = 0.0f;
    run(monsters, player, 10.0f, [&] {
        for (const Monster& monster : monsters.monsters()) {
            fastest = std::max(fastest, glm::length(monster.velocity));
        }
    });
    EXPECT_LE(fastest, config.speed + 1e-3f);
    EXPECT_GT(fastest, config.speed / 2.0f);
    for (const Monster& monster : monsters.monsters()) {
        // A monster stops within its approach distance, and slows down over a little more.
        EXPECT_LE(gap(monster, player), config.approach_distance + 0.05f);
        EXPECT_GE(gap(monster, player), 0.0f);
        EXPECT_LT(glm::length(monster.velocity), 0.05f);
    }
}

TEST(MonstersTest, AMonsterFollowsAPlayerWhoStepsBack) {
    const MonsterConfig config;
    Monsters monsters(empty_world(), config, std::vector<MonsterSpawn>{{.position = {6.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({0.0f, 0.0f, 0.0f}), 6.0f);
    const glm::vec3 stopped = monsters.monsters()[0].position;
    // A little away, less than kMonsterResumeGap: the monster stays.
    run(monsters, player_at({-0.03f, 0.0f, 0.0f}), 1.0f);
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, stopped), 0.01f);
    // A step back: the monster comes up to the player again.
    for (const float x : {-0.15f, -0.5f, -3.0f}) {
        const VerticalCylinder player = player_at({x, 0.0f, 0.0f});
        run(monsters, player, 2.0f, [&] { EXPECT_GE(gap(monsters.monsters()[0], player), -1e-3f); });
        EXPECT_LE(gap(monsters.monsters()[0], player), config.approach_distance + 0.01f) << x;
        EXPECT_LT(glm::length(monsters.monsters()[0].velocity), 0.05f) << x;
    }
}

TEST(MonstersTest, MonstersFromAllSidesComeUpToThePlayer) {
    const MonsterConfig config;
    Monsters monsters(empty_world(), config,
                      std::vector<MonsterSpawn>{{.position = {6.0f, 1.0f, 0.0f}},
                                                {.position = {-5.0f, -2.0f, 0.0f}},
                                                {.position = {1.0f, 7.0f, 0.0f}},
                                                {.position = {-1.0f, -6.0f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    run(monsters, player, 10.0f, [&] {
        for (const Monster& monster : monsters.monsters()) {
            EXPECT_GE(gap(monster, player), -1e-3f);
        }
    });
    for (const Monster& monster : monsters.monsters()) {
        EXPECT_LE(gap(monster, player), 0.1f);
    }
}

TEST(MonstersTest, AMonsterNearThePlayerBehindAWallComesAroundIt) {
    // A wall 3 m long between the player and a monster 1.6 m away: the point beside the player is on the player's
    // side, not where the way from the player to the monster meets the wall.
    World world = empty_world();
    world.add_obstacle({.base_center = {1.0f, 0.0f, 0.0f}, .half_size = {0.1f, 1.5f}, .height = 3.0f});
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {1.6f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    run(monsters, player, 8.0f);
    EXPECT_LT(monsters.monsters()[0].position.x, 0.9f);
    EXPECT_LE(gap(monsters.monsters()[0], player), 0.1f);
}

TEST(MonstersTest, MonstersGatherUnderAPlayerHighAboveTheFloor) {
    // Like a player who swims in deep water or levitates.
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {8.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({0.0f, 0.0f, 8.0f}), 8.0f);
    EXPECT_LT(glm::length(glm::vec2(monsters.monsters()[0].position)), 1.0f);
    EXPECT_LT(glm::length(monsters.monsters()[0].velocity), 0.05f);
}

TEST(MonstersTest, MonstersKeepApartAndClearOfObstacles) {
    World world = empty_world();
    world.add_obstacle({.base_center = {4.0f, 0.0f, 0.0f}, .half_size = {0.5f, 3.0f}, .height = 3.0f});
    std::vector<MonsterSpawn> spawns;
    spawns.reserve(6);
    for (int i = 0; i < 6; ++i) {
        spawns.push_back({.position = {8.0f, -5.0f + (2.0f * static_cast<float>(i)), 0.0f}});
    }
    const MonsterConfig config;
    Monsters monsters(world, config, spawns);
    // The mesh is made of voxels of 0.1 m, so a monster may come that much closer to an obstacle.
    const float tolerance = 0.1f;
    run(monsters, player_at({0.0f, 0.0f, 0.0f}), 10.0f, [&] {
        for (const Monster& monster : monsters.monsters()) {
            VerticalCylinder body = monster.body();
            body.radius -= tolerance;
            body.base.z += tolerance;
            EXPECT_FALSE(find_contact(body, world.obstacles()[0]).has_value());
        }
    });
    const std::span<const Monster> all = monsters.monsters();
    for (std::size_t i = 0; i < all.size(); ++i) {
        EXPECT_LT(gap(all[i], player_at({0.0f, 0.0f, 0.0f})), 2.0f);
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            EXPECT_GT(glm::distance(all[i].position, all[j].position), all[i].radius + all[j].radius - tolerance);
        }
    }
}

TEST(MonstersTest, AMonsterGoesAsNearAsItCanToAPlayerItCantReach) {
    World world = empty_world();
    world.add_obstacle(dividing_wall());
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 3.0f, 0.0f}}});
    const VerticalCylinder player = player_at({-2.0f, 0.0f, 0.0f});
    run(monsters, player, 6.0f);
    // At the wall, near the player on the other side: Detour ends a path that can't reach its end at the polygon
    // nearest to it, which is only about the nearest point.
    const glm::vec3 position = monsters.monsters()[0].position;
    EXPECT_GT(position.x, 0.0f);
    EXPECT_LT(position.x, 1.0f);
    EXPECT_LT(glm::distance(position, player.base), 4.0f);
}

TEST(MonstersTest, MonstersFollowTheGeometryWhenItChanges) {
    World divided = empty_world();
    divided.add_obstacle(dividing_wall());
    Monsters monsters(divided, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({-5.0f, 0.0f, 0.0f});
    run(monsters, player, 4.0f);
    EXPECT_GT(monsters.monsters()[0].position.x, 0.0f);
    // The wall disappears.
    monsters.geometry_changed(empty_world(), {.min = {-0.2f, -10.0f}, .max = {0.2f, 10.0f}});
    run(monsters, player, 6.0f);
    EXPECT_LT(gap(monsters.monsters()[0], player), MonsterConfig{}.approach_distance + 0.05f);
}

/// A level with a wall along x at y = 0 across the whole level, with a door 2 m wide in the middle.
World world_with_door() {
    World world = empty_world();
    for (const float x : {-5.5f, 5.5f}) {
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {4.5f, 0.2f}, .height = 3.0f});
    }
    world.add_door({.base_center = {0.0f, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    return world;
}

TEST(MonstersTest, AMonsterOnAnObstacleThatDisappearsLandsOnTheFloorBelow) {
    World world = empty_world();
    world.add_obstacle({.base_center = {5.0f, 0.0f, 0.0f}, .half_size = {2.0f, 2.0f}, .height = 3.0f});
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 3.0f}}});
    const VerticalCylinder player = player_at({-5.0f, 0.0f, 0.0f});
    run(monsters, player, 1.0f);
    ASSERT_NEAR(monsters.monsters()[0].position.z, 3.0f, 0.1f);
    monsters.geometry_changed(empty_world(), {.min = {3.0f, -2.0f}, .max = {7.0f, 2.0f}});
    EXPECT_NEAR(monsters.monsters()[0].position.z, 0.0f, 0.1f);
    run(monsters, player, 8.0f);
    EXPECT_LT(gap(monsters.monsters()[0], player), MonsterConfig{}.approach_distance + 0.05f);
}

TEST(MonstersTest, AMonsterAwayFromTheMeshWalksOnceTheMeshReachesIt) {
    World world = empty_world();
    world.add_obstacle({.base_center = {5.0f, 0.0f, 0.0f}, .half_size = {4.0f, 4.0f}, .height = 3.0f});
    // Inside the block, far from its top and sides.
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({-5.0f, 0.0f, 0.0f});
    monsters.geometry_changed(empty_world(), {.min = {1.0f, -4.0f}, .max = {9.0f, 4.0f}});
    run(monsters, player, 10.0f);
    EXPECT_LT(gap(monsters.monsters()[0], player), MonsterConfig{}.approach_distance + 0.05f);
}

TEST(MonstersTest, MonstersDontWalkThroughADoorThatIsntPassable) {
    Monsters monsters(world_with_door(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {3.0f, -5.0f, 0.0f}}});
    monsters.set_door_passable(0, false);
    EXPECT_FALSE(monsters.nav_mesh().door_passable(0));
    const VerticalCylinder player = player_at({0.0f, 5.0f, 0.0f});
    run(monsters, player, 8.0f);
    const Monster& monster = monsters.monsters()[0];
    EXPECT_LT(monster.position.y, 0.0f);
    EXPECT_FALSE(monsters.nav_mesh().in_door_zone(0, monster.position));
    monsters.set_door_passable(0, true);
    run(monsters, player, 8.0f);
    EXPECT_LT(gap(monsters.monsters()[0], player), MonsterConfig{}.approach_distance + 0.05f);
}

TEST(MonstersTest, AMonsterInADoorwayStandsOnTheDoor) {
    const Monsters monsters(
        world_with_door(), MonsterConfig{},
        std::vector<MonsterSpawn>{{.position = {0.0f, 0.0f, 0.0f}}, {.position = {3.0f, -5.0f, 0.0f}}});
    EXPECT_TRUE(monsters.stands_on_door(0, 0));
    EXPECT_FALSE(monsters.stands_on_door(1, 0));
    EXPECT_FALSE(monsters.stands_on_door(0, 1));
    EXPECT_THROW(static_cast<void>(monsters.stands_on_door(2, 0)), std::out_of_range);
}

TEST(MonstersTest, APlacedMonsterStandsStillWithItsHitPoints) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({-5.0f, 0.0f, 0.0f}), 1.0f);
    monsters.place(0, {2.0f, 7.0f, 0.0f}, 40, 0.0f);
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, glm::vec3(2.0f, 7.0f, 0.0f)), 0.1f);
    EXPECT_EQ(monsters.monsters()[0].velocity, glm::vec3(0.0f));
    EXPECT_EQ(monsters.monsters()[0].hp, 40);
    monsters.place(0, {2.0f, 7.0f, 0.0f}, 1000, 0.0f);
    EXPECT_EQ(monsters.monsters()[0].hp, MonsterConfig{}.max_hp);
    monsters.place(0, {2.0f, 7.0f, 0.0f}, -5, 0.0f);
    EXPECT_EQ(monsters.monsters()[0].hp, 0);
    EXPECT_THROW(monsters.place(1, {0.0f, 0.0f, 0.0f}, 10, 0.0f), std::out_of_range);
}

TEST(MonstersTest, AMonsterAwayFromTheMeshStaysWhereItIs) {
    World world = empty_world();
    world.add_obstacle({.base_center = {5.0f, 0.0f, 0.0f}, .half_size = {4.0f, 4.0f}, .height = 3.0f});
    // Inside the block, far below its top and from its sides.
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({-5.0f, 0.0f, 0.0f}), 2.0f);
    EXPECT_EQ(monsters.monsters()[0].position, glm::vec3(5.0f, 0.0f, 0.0f));
}

TEST(MonstersTest, AMonsterInThePlayersBodyIsMovedOutOfIt) {
    // Under a player who jumped, say: the monster doesn't come so near itself.
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.5f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.3f});
    monsters.update(kFrame, player);
    ASSERT_LT(gap(monsters.monsters()[0], player), -0.4f);
    monsters.move_out_of(player);
    EXPECT_GE(gap(monsters.monsters()[0], player), -1e-3f);
    EXPECT_LT(gap(monsters.monsters()[0], player), 0.1f);
}

TEST(MonstersTest, AMonsterAtTheEdgeOfTheMeshIsMovedAllTheWayOutOfThePlayer) {
    // A passage 1.4 m wide, whose mesh is about 0.4 m wide: the way out of the player goes partly into its edge, so
    // the monster slides along it.
    const World passage({.x_min = -10.0f, .x_max = 10.0f, .y_min = -0.7f, .y_max = 0.7f, .height = 5.0f});
    Monsters monsters(passage, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.9f, 0.3f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, -0.1f, 0.0f});
    ASSERT_LT(gap(monsters.monsters()[0], player), -0.02f);
    monsters.move_out_of(player);
    EXPECT_GE(gap(monsters.monsters()[0], player), -1e-4f);
}

TEST(MonstersTest, AMonsterNearAMovingPlayerBehindAWallComesAroundIt) {
    // A wall 16 m long between the player and a monster 1.6 m away, and pillars beyond it that make the mesh large, so
    // that the path around the wall takes Detour longer to find than its quick search of a new target. The player sways
    // to and fro, so that the point beside them moves further than kMonsterNearRetargetDistance in most frames.
    World world = empty_world();
    world.add_obstacle({.base_center = {1.0f, 0.0f, 0.0f}, .half_size = {0.1f, 8.0f}, .height = 3.0f});
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            world.add_obstacle(
                {.base_center = {3.0f + (1.3f * static_cast<float>(i)), -6.0f + (1.3f * static_cast<float>(j)), 0.0f},
                 .half_size = {0.1f, 0.1f},
                 .height = 3.0f});
        }
    }
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {1.8f, 0.0f, 0.0f}}});
    float time = 0.0f;
    float nearest = 100.0f;
    for (int frame = 0; frame < static_cast<int>(std::lround(20.0f / kFrame)); ++frame) {
        time += kFrame;
        // At up to 3 m/s: 6 cm per frame.
        const VerticalCylinder player = player_at({0.0f, 0.3f * std::sin(time * 10.0f), 0.0f});
        monsters.update(kFrame, player);
        monsters.move_out_of(player);
        nearest = std::min(nearest, gap(monsters.monsters()[0], player));
    }
    EXPECT_LT(monsters.monsters()[0].position.x, 1.0f);  // On the player's side of the wall.
    EXPECT_LE(nearest, 0.1f);
}

TEST(MonstersTest, AMonsterHighBelowThePlayerIsntMoved) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.5f, 0.0f, 0.0f}}});
    // Not quite above it: the monster walks under the player, as they don't overlap.
    run(monsters, player_at({0.0f, 0.0f, 1.7f}), 2.0f, [&] { monsters.move_out_of(player_at({0.0f, 0.0f, 1.7f})); });
    EXPECT_LT(gap(monsters.monsters()[0], player_at({0.0f, 0.0f, 1.7f})), 0.0f);
}

TEST(MonstersTest, ThePlayerPushesAMonsterTheyTouchAwayFromThem) {
    const MonsterConfig config;
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    const float touching = player.radius + config.radius;
    Monsters monsters(empty_world(), config, std::vector<MonsterSpawn>{{.position = {touching, 0.0f, 0.0f}}});
    const glm::vec3 start = monsters.monsters()[0].position;
    // Straight ahead, then at 60 degrees, half as far.
    monsters.push(player, {1.0f, 0.0f}, 0.1f);
    EXPECT_NEAR(monsters.monsters()[0].position.x, start.x + 0.1f, 1e-3f);
    const VerticalCylinder followed = player_at({0.1f, 0.0f, 0.0f});
    monsters.push(followed, {0.5f, std::numbers::sqrt3_v<float> / 2.0f}, 0.1f);
    EXPECT_NEAR(monsters.monsters()[0].position.x, start.x + 0.15f, 1e-3f);
    EXPECT_NEAR(monsters.monsters()[0].position.y, start.y, 1e-3f);
    // Sideways or away from it, or apart from it, nothing.
    const glm::vec3 pushed = monsters.monsters()[0].position;
    monsters.push(player_at({0.15f, 0.0f, 0.0f}), {0.0f, 1.0f}, 0.1f);
    monsters.push(player_at({0.15f, 0.0f, 0.0f}), {-1.0f, 0.0f}, 0.1f);
    monsters.push(player, {1.0f, 0.0f}, 0.1f);
    EXPECT_EQ(monsters.monsters()[0].position, pushed);
}

TEST(MonstersTest, APushedMonsterStaysOnTheMesh) {
    World world = empty_world();
    world.add_obstacle(dividing_wall());
    const MonsterConfig config;
    const VerticalCylinder player = player_at({-2.0f, 0.0f, 0.0f});
    const float touching = player.radius + config.radius;
    Monsters monsters(world, config, std::vector<MonsterSpawn>{{.position = {-2.0f + touching, 0.0f, 0.0f}}});
    monsters.push(player, {1.0f, 0.0f}, 1.0f);
    // The mesh keeps the radius of a monster, and voxels of 0.1 m, from the wall.
    EXPECT_LT(monsters.monsters()[0].position.x, -0.2f - config.radius + 0.1f);
    EXPECT_GT(monsters.monsters()[0].position.x, -0.2f - config.radius - 0.1f);
}

// Most tests of Game use a level without monsters.
GameConfig config_with_monsters(int count) {
    GameConfig config;
    config.level.debug.monster_count = count;
    return config;
}

TEST(GameMonstersTest, TheDebugLayoutHasMonstersThatApproachThePlayer) {
    Game game(config_with_monsters(3), 1, LayoutKind::kDebug);
    ASSERT_EQ(game.monsters().size(), 3U);
    ASSERT_NE(game.nav_mesh(), nullptr);
    float start = 0.0f;
    for (const Monster& monster : game.monsters()) {
        start += glm::distance(monster.position, game.player().position());
    }
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    float now = 0.0f;
    for (const Monster& monster : game.monsters()) {
        now += glm::distance(monster.position, game.player().position());
    }
    EXPECT_LT(now, start - 3.0f);
}

TEST(GameMonstersTest, ALevelWithoutMonstersHasNoNavigationMesh) {
    Game game(GameConfig{}, 1, LayoutKind::kDebug);
    EXPECT_TRUE(game.monsters().empty());
    EXPECT_EQ(game.nav_mesh(), nullptr);
    game.update({}, kFrame);
}

TEST(GameMonstersTest, ASaveKeepsWhereTheMonstersAre) {
    Game game(config_with_monsters(2), 1, LayoutKind::kDebug);
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    const SavedGame save = game.progress_save();
    ASSERT_EQ(save.progress->monsters.size(), 2U);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_EQ(save.progress->monsters[i].position, game.monsters()[i].position);
        EXPECT_EQ(save.progress->monsters[i].hp, game.monsters()[i].hp);
    }
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);

    Game loaded(config_with_monsters(2), 1, LayoutKind::kDebug);
    loaded.load(save);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_LT(glm::distance(loaded.monsters()[i].position, game.monsters()[i].position), 0.01f);
    }
}

TEST(GameMonstersTest, MonstersOfASaveWithoutThemStartAtTheirSpawns) {
    Game game(config_with_monsters(2), 1, LayoutKind::kDebug);
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    SavedGame save = game.progress_save();
    save.progress->monsters.clear();
    game.load(save);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_LT(glm::distance(game.monsters()[i].position, game.level().monsters[i].position), 0.1f);
    }
}

TEST(GameMonstersTest, AnotherNumberOfSavedMonstersPlacesThoseThatTheLevelHas) {
    Game game(config_with_monsters(2), 1, LayoutKind::kDebug);
    SavedGame save = game.progress_save();
    save.progress->monsters = {{.position = {1.0f, 18.0f, 0.0f}, .hp = 30},
                               {.position = {-1.0f, 18.0f, 0.0f}, .hp = 40},
                               {.position = {3.0f, 18.0f, 0.0f}, .hp = 50}};
    game.load(save);
    ASSERT_EQ(game.monsters().size(), 2U);
    EXPECT_LT(glm::distance(game.monsters()[1].position, glm::vec3(-1.0f, 18.0f, 0.0f)), 0.1f);
    EXPECT_EQ(game.monsters()[1].hp, 40);
    save.progress->monsters.resize(1);
    game.load(save);
    EXPECT_EQ(game.monsters()[0].hp, 30);
    EXPECT_LT(glm::distance(game.monsters()[1].position, game.level().monsters[1].position), 0.1f);
}

TEST(GameMonstersTest, ADoorDoesntCloseOnAMonster) {
    Level level = make_door_level();
    // Beyond the door, which it walks through once it opens, and stops in, near the player.
    level.player_start = {0.0f, -1.3f, 0.0f};
    level.monsters = {{.position = {0.0f, 3.0f, 0.0f}}};
    Game game(GameConfig{}, std::move(level));
    ASSERT_TRUE(game.set_door_open(0, true));
    for (int frame = 0; frame < 300; ++frame) {
        game.update({}, kFrame);
    }
    ASSERT_TRUE(game.doors()[0].passable());
    ASSERT_LT(std::abs(game.monsters()[0].position.y), 0.5f);
    EXPECT_FALSE(game.set_door_open(0, false));
    EXPECT_TRUE(game.doors()[0].passable());
}

/// An empty level of 20 x 20 m, 5 m high, with the player at the origin facing +x, and a monster at `monster`. A player
/// who stands on a monster reaches 3.4 m high.
Level open_level(const glm::vec3& monster) {
    return {.layout = LayoutKind::kDebug,
            .world = World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 5.0f}),
            .player_start = {0.0f, 0.0f, 0.0f},
            .player_yaw = 0.0f,
            .info = "An empty level with a monster",
            .monsters = {{.position = monster}}};
}

/// The gap between the bodies of the player and the first monster in `game`, in metres.
float monster_gap(const Game& game) {
    const Monster& monster = game.monsters()[0];
    return glm::distance(glm::vec2(monster.position), glm::vec2(game.player().position())) - monster.radius -
           game.player().radius();
}

/// The deepest overlap of the player with a monster in `game`, in metres, or 0.
float monster_overlap(const Game& game) {
    float deepest = 0.0f;
    for (const Monster& monster : game.monsters()) {
        if (const std::optional<Contact> contact = find_contact(game.player().body(), monster.body())) {
            deepest = std::max(deepest, contact->depth);
        }
    }
    return deepest;
}

TEST(GameMonstersTest, ThePlayerPushesAMonsterSlowly) {
    const GameConfig config;
    Game game(config, open_level({3.0f, 0.0f, 0.0f}));
    // Into the monster, which comes up to the player, and then on, pushing it. Walking into a round body a little off
    // its axis slips around it, so only the first second is measured, while the player is nearly on its axis.
    for (int frame = 0; frame < 150 && monster_gap(game) > 0.01f; ++frame) {
        game.update({.forward = 1.0f}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
    }
    ASSERT_LE(monster_gap(game), 0.01f);
    const float player_start = game.player().position().x;
    const float monster_start = game.monsters()[0].position.x;
    const float seconds = 1.0f;
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds / kFrame)); ++frame) {
        game.update({.forward = 1.0f}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
    }
    const float pushed = config.monsters.push_speed * seconds;
    EXPECT_NEAR(game.player().position().x - player_start, pushed, pushed / 10.0f);
    EXPECT_NEAR(game.monsters()[0].position.x - monster_start, pushed, pushed / 10.0f);
}

TEST(GameMonstersTest, AMonsterAtAWallBlocksThePlayer) {
    // In a passage 1.4 m wide, too narrow to get around the monster.
    Level level = open_level({2.0f, 0.0f, 0.0f});
    level.world = World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -0.7f, .y_max = 0.7f, .height = 5.0f});
    level.world.add_obstacle({.base_center = {3.5f, 0.0f, 0.0f}, .half_size = {0.5f, 0.7f}, .height = 3.0f});
    Game game(GameConfig{}, std::move(level));
    for (int frame = 0; frame < 300; ++frame) {
        game.update({.forward = 1.0f}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
    }
    const Monster& monster = game.monsters()[0];
    // The mesh is made of voxels of 0.1 m, so a monster may come that much closer to the wall.
    EXPECT_LT(monster.position.x, 3.0f - monster.radius + 0.1f);
    // In front of the monster: the player's axis is at most 0.1 m from the middle of the passage, and the monster's at
    // most 0.2 m, the edge of its mesh, so the axes are at least sqrt(1 - 0.3²) > 0.95 m apart along it.
    EXPECT_LT(game.player().position().x, monster.position.x - 0.95f);
}

TEST(GameMonstersTest, ANoclipPlayerFliesThroughMonstersWithoutMovingThem) {
    Game game(GameConfig{}, open_level({2.0f, 0.0f, 0.0f}));
    game.set_noclip(true);
    for (int frame = 0; frame < 100; ++frame) {
        game.update({.forward = 1.0f}, kFrame);
    }
    EXPECT_GT(game.player().position().x, 4.0f);
    // Moved out of the player's body, the monster would have gone ahead of them.
    EXPECT_LT(game.monsters()[0].position.x, 4.0f);
}

/// Lets the player of `game` fall onto the monster under them and slide off it, and checks that they land on it and
/// slide off no faster than MonsterConfig::slide_off_speed, onto the floor beside it.
void fall_and_slide_off(Game& game) {
    const float slide_speed = MonsterConfig{}.slide_off_speed;
    bool stood = false;
    for (int frame = 0; frame < 300; ++frame) {
        const glm::vec3 before = game.player().position();
        game.update({}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
        const Monster& monster = game.monsters()[0];
        stood = stood || std::abs(game.player().position().z - (monster.position.z + monster.height)) < 1e-3f;
        ASSERT_LE(glm::distance(glm::vec2(game.player().position()), glm::vec2(before)), (slide_speed * kFrame) + 1e-4f)
            << frame;
    }
    EXPECT_TRUE(stood);
    EXPECT_TRUE(game.player().on_ground());
    EXPECT_NEAR(game.player().position().z, 0.0f, 1e-3f);
    const Monster& monster = game.monsters()[0];
    EXPECT_LT(glm::distance(glm::vec2(game.player().position()), glm::vec2(monster.position)),
              game.player().radius() + monster.radius + 0.1f);
    EXPECT_EQ(game.player().horizontal_velocity(), glm::vec2(0.0f));
}

TEST(GameMonstersTest, APlayerWhoFallsOntoAMonsterLandsOnItAndSlidesOff) {
    Level level = open_level({0.0f, 0.0f, 0.0f});
    level.player_start = {0.2f, 0.0f, 2.5f};
    Game game(GameConfig{}, std::move(level));
    fall_and_slide_off(game);
    // Off the side away from the monster's axis, while the monster made way the other way, rather than walk after them.
    EXPECT_GT(game.player().position().x, 0.5f);
    EXPECT_LT(game.monsters()[0].position.x, 0.0f);
    EXPECT_NEAR(game.monsters()[0].position.y, 0.0f, 0.05f);
}

TEST(GameMonstersTest, APlayerCantStayOnAMonsterByWalkingOrJumping) {
    Level level = open_level({0.0f, 0.0f, 0.0f});
    level.player_start = {0.2f, 0.0f, 2.5f};
    level.player_yaw = std::numbers::pi_v<float>;  // Towards the monster's axis.
    Game game(GameConfig{}, std::move(level));
    const Monster& monster = game.monsters()[0];
    // Until the player lands on the monster's head.
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
        if (game.player().on_ground() && game.player().position().z > 1.0f) {
            break;
        }
    }
    ASSERT_TRUE(game.player().on_ground());
    ASSERT_GT(game.player().position().z, monster.position.z + monster.height - 0.01f);
    // Jumping every other frame, and walking back towards the axis whenever the slide moved the player away from it.
    // Off within (0.6 m + 0.4 m) / 1 m/s all the same, and then on the floor.
    for (int frame = 0; frame < static_cast<int>(std::lround(1.5f / kFrame)); ++frame) {
        const float forward = game.player().position().x > 0.3f ? 1.0f : 0.0f;
        game.update({.forward = forward, .rise = frame % 2 == 0 ? 1.0f : 0.0f}, kFrame);
    }
    EXPECT_LT(game.player().position().z, 1.0f);
}

TEST(GameMonstersTest, ASwimmerDoesntClimbOntoAMonster) {
    // Water 2 m deep, in which the top of a monster is low enough to climb onto, as onto a ledge.
    Level level = open_level({1.8f, 0.0f, 0.0f});
    level.water_level = 2.0f;
    Game game(GameConfig{}, std::move(level));
    float highest = 0.0f;
    for (int frame = 0; frame < static_cast<int>(std::lround(3.0f / kFrame)); ++frame) {
        game.update({.forward = 1.0f, .rise = 1.0f}, kFrame);
        highest = std::max(highest, game.player().position().z);
    }
    EXPECT_LT(highest, 1.0f);
}

TEST(GameMonstersTest, APlayerWhoLandsOnAGroupOfMonstersDropsBetweenThem) {
    // Four monsters 0.9 m apart, with gaps of 0.1 m between their bodies, far narrower than the player.
    Level level = open_level({0.45f, 0.45f, 0.0f});
    level.monsters.push_back({.position = {-0.45f, 0.45f, 0.0f}});
    level.monsters.push_back({.position = {-0.45f, -0.45f, 0.0f}});
    level.monsters.push_back({.position = {0.45f, -0.45f, 0.0f}});
    level.player_start = {0.05f, 0.0f, 2.5f};
    Game game(GameConfig{}, std::move(level));
    for (int frame = 0; frame < 60; ++frame) {
        game.update({}, kFrame);
    }
    ASSERT_GT(game.player().position().z, 1.0f);  // On their heads.
    // Off one monster within (0.6 m + 0.4 m) / (1 m/s + 1 m/s), as the monsters make way, and the player slides too,
    // and off a group within about a second less the fall of about 0.6 s to the floor.
    for (int frame = 0; frame < static_cast<int>(std::lround(1.0f / kFrame)); ++frame) {
        game.update({}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
    }
    EXPECT_LT(game.player().position().z, 0.1f);
    EXPECT_TRUE(game.player().on_ground());
}

TEST(GameMonstersTest, APlayerWhoLandsOnMonstersInANarrowPassageDropsBetweenThem) {
    // A passage 1.4 m wide, where monsters can move only 0.2 m sideways, full of monsters 0.9 m apart along it, which
    // would walk in from both sides to stay under the player.
    Level level = open_level({0.0f, 0.0f, 0.0f});
    level.world = World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -0.7f, .y_max = 0.7f, .height = 5.0f});
    level.monsters.clear();
    for (int i = -5; i <= 5; ++i) {
        level.monsters.push_back({.position = {0.45f + (0.9f * static_cast<float>(i)), 0.0f, 0.0f}});
    }
    level.player_start = {0.05f, 0.0f, 2.5f};
    Game game(GameConfig{}, std::move(level));
    for (int frame = 0; frame < 60; ++frame) {
        game.update({}, kFrame);
    }
    ASSERT_GT(game.player().position().z, 1.0f);  // On their heads.
    // Off within about 2 s.
    for (int frame = 0; frame < static_cast<int>(std::lround(2.0f / kFrame)); ++frame) {
        game.update({}, kFrame);
        ASSERT_LT(monster_overlap(game), 1e-3f) << frame;
    }
    EXPECT_LT(game.player().position().z, 0.1f);
    EXPECT_TRUE(game.player().on_ground());
}

TEST(GameMonstersTest, AMonsterMakesWayForAPlayerWhoCantSlideOff) {
    // The player just above the monster, beside its axis on the side of a wall, where sliding off goes along +x, into
    // the wall. The monster, 5 cm above the floor on its mesh, stops before it can walk from under the player.
    Level level = open_level({0.2f, 0.0f, 0.0f});
    level.world.add_obstacle({.base_center = {1.5f, 0.0f, 0.0f}, .half_size = {0.5f, 10.0f}, .height = 5.0f});
    level.player_start = {0.4f, 0.0f, 1.66f};
    Game game(GameConfig{}, std::move(level));
    fall_and_slide_off(game);
    EXPECT_NEAR(game.player().position().x, 0.4f, 0.05f);
    EXPECT_LT(game.monsters()[0].position.x, -0.5f);
}

}  // namespace
}  // namespace manifold
