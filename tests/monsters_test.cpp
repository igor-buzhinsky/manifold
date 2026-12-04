#include "nav/monsters.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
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

TEST(MonstersTest, AMonsterWalksOnOnlyOnceThePlayerMovedAwayEnough) {
    const MonsterConfig config;
    Monsters monsters(empty_world(), config, std::vector<MonsterSpawn>{{.position = {6.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({0.0f, 0.0f, 0.0f}), 6.0f);
    const glm::vec3 stopped = monsters.monsters()[0].position;
    // A little away: less than kMonsterResumeGap.
    run(monsters, player_at({-0.2f, 0.0f, 0.0f}), 1.0f);
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, stopped), 0.01f);
    run(monsters, player_at({-3.0f, 0.0f, 0.0f}), 1.0f);
    EXPECT_LT(monsters.monsters()[0].position.x, stopped.x - 0.5f);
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
    monsters.place(0, {2.0f, 7.0f, 0.0f}, 40);
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, glm::vec3(2.0f, 7.0f, 0.0f)), 0.1f);
    EXPECT_EQ(monsters.monsters()[0].velocity, glm::vec3(0.0f));
    EXPECT_EQ(monsters.monsters()[0].hp, 40);
    monsters.place(0, {2.0f, 7.0f, 0.0f}, 1000);
    EXPECT_EQ(monsters.monsters()[0].hp, MonsterConfig{}.max_hp);
    monsters.place(0, {2.0f, 7.0f, 0.0f}, -5);
    EXPECT_EQ(monsters.monsters()[0].hp, 0);
    EXPECT_THROW(monsters.place(1, {0.0f, 0.0f, 0.0f}, 10), std::out_of_range);
}

TEST(MonstersTest, AMonsterAwayFromTheMeshStaysWhereItIs) {
    World world = empty_world();
    world.add_obstacle({.base_center = {5.0f, 0.0f, 0.0f}, .half_size = {4.0f, 4.0f}, .height = 3.0f});
    // Inside the block, far below its top and from its sides.
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    run(monsters, player_at({-5.0f, 0.0f, 0.0f}), 2.0f);
    EXPECT_EQ(monsters.monsters()[0].position, glm::vec3(5.0f, 0.0f, 0.0f));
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

}  // namespace
}  // namespace manifold
