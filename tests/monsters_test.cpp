#include "nav/monsters.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "door_level.hpp"
#include "game.hpp"
#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/level.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "physics/collision.hpp"
#include "save/saved_game.hpp"
#include "test_items.hpp"
#include "util/message_queue.hpp"
#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/obstacle.hpp"
#include "world/player.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

constexpr float kFrame = 0.02f;

World empty_world() {
    return World({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 10.0f});
}

/// A wall along y at x = 0 across the whole level, which splits it into two halves.
Obstacle dividing_wall() { return {.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {0.2f, 10.0f}, .height = 3.0f}; }

/// Sight through everything, so that monsters within MonsterConfig::sight_distance of the player wake at once, for
/// tests of how awake monsters move.
bool sees_all(const glm::vec3& /*from*/, const glm::vec3& /*to*/) { return true; }
const SightTest kSeesAll = sees_all;

/// Sight that nothing reaches, so that monsters wake only by hearing, alerts and hurts.
bool sees_nothing(const glm::vec3& /*from*/, const glm::vec3& /*to*/) { return false; }
const SightTest kSeesNothing = sees_nothing;

/// The player's body, standing at `feet`.
VerticalCylinder player_at(const glm::vec3& feet) { return {.base = feet, .radius = 0.6f, .height = 1.8f}; }

/// Where the eyes of a player with the body `player` are, see Player::eye_position().
glm::vec3 eyes_of(const VerticalCylinder& player) {
    return player.base + glm::vec3(0.0f, 0.0f, player.height - PlayerParams{}.eye_depth);
}

/// The horizontal gap between the bodies of a monster and the player.
float gap(const Monster& monster, const VerticalCylinder& player) {
    return glm::distance(glm::vec2(monster.position), glm::vec2(player.base)) - monster.radius - player.radius;
}

/// Moves the monsters towards `player` for `seconds`, in frames of kFrame, and calls `check` after each frame.
void run(
    Monsters& monsters, const VerticalCylinder& player, float seconds, const std::function<void()>& check = [] {}) {
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds / kFrame)); ++frame) {
        monsters.update(kFrame, player, eyes_of(player), kSeesAll);
        check();
    }
}

TEST(MonstersTest, MonstersStartAtTheirSpawnsWithFullHitPoints) {
    const MonsterConfig config;
    const std::vector<MonsterSpawn> spawns{{.position = {5.0f, 5.0f, 0.0f}},
                                           {.type = MonsterType::kZombie, .position = {-5.0f, 2.0f, 0.0f}}};
    const Monsters monsters(empty_world(), config, spawns);
    ASSERT_EQ(monsters.monsters().size(), 2U);
    for (std::size_t i = 0; i < spawns.size(); ++i) {
        const Monster& monster = monsters.monsters()[i];
        EXPECT_LT(glm::distance(monster.position, spawns[i].position), 0.1f);
        EXPECT_EQ(monster.type, spawns[i].type);
        EXPECT_EQ(monster.hp, config.stats(spawns[i].type).max_hp);
        EXPECT_EQ(monster.max_hp, config.stats(spawns[i].type).max_hp);
        EXPECT_EQ(monster.radius, config.radius);
        EXPECT_EQ(monster.height, config.stats(spawns[i].type).height);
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
    const float speed = config.stats(MonsterType::kSkeleton).speed;
    EXPECT_LE(fastest, speed + 1e-3f);
    EXPECT_GT(fastest, speed / 2.0f);
    for (const Monster& monster : monsters.monsters()) {
        // A monster stops within its approach distance, and slows down over a little more.
        EXPECT_LE(gap(monster, player), config.approach_distance + 0.05f);
        EXPECT_GE(gap(monster, player), 0.0f);
        EXPECT_LT(glm::length(monster.velocity), 0.05f);
    }
}

/// The fastest horizontal speed of a monster of `config` and type `type` while it walks for 3 s towards a player 8 m
/// away, at the origin, in water that slows walking down to half at half the height, `depth` metres deep at its feet,
/// or without water.
float fastest_in_water(const MonsterConfig& config, std::optional<float> depth,
                       MonsterType type = MonsterType::kSkeleton) {
    Monsters monsters(empty_world(), config, std::vector<MonsterSpawn>{{.type = type, .position = {8.0f, 0.0f, 0.0f}}});
    // The mesh is a little above the floor.
    const float feet = monsters.monsters()[0].position.z;
    monsters.set_water(depth ? std::optional(feet + *depth) : std::nullopt, {.full_depth = 0.5f, .slowest = 0.5f});
    float fastest = 0.0f;
    run(monsters, player_at({0.0f, 0.0f, 0.0f}), 3.0f,
        [&] { fastest = std::max(fastest, glm::length(glm::vec2(monsters.monsters()[0].velocity))); });
    return fastest;
}

TEST(MonstersTest, WaterSlowsMonstersDownWithItsDepth) {
    MonsterConfig config;
    config.stats(MonsterType::kSkeleton).speed = 2.0f;
    config.stats(MonsterType::kSkeleton).height = 1.6f;
    EXPECT_NEAR(fastest_in_water(config, std::nullopt), 2.0f, 0.01f);
    EXPECT_NEAR(fastest_in_water(config, -1.0f), 2.0f, 0.01f);  // Below the feet.
    EXPECT_NEAR(fastest_in_water(config, 0.4f), 1.5f, 0.01f);   // A quarter of the height: half the slowdown.
    EXPECT_NEAR(fastest_in_water(config, 0.8f), 1.0f, 0.01f);   // Half the height: the full slowdown.
    EXPECT_NEAR(fastest_in_water(config, 3.0f), 1.0f, 0.01f);   // Over the head: no slower.
}

TEST(MonstersTest, WaterSlowsMonstersDownInProportionToTheirSpeed) {
    MonsterConfig config;
    config.stats(MonsterType::kSkeleton).speed = 3.0f;
    config.stats(MonsterType::kSkeleton).height = 1.6f;
    EXPECT_NEAR(fastest_in_water(config, 0.4f), 2.25f, 0.01f);
    EXPECT_NEAR(fastest_in_water(config, 3.0f), 1.5f, 0.01f);
}

TEST(MonstersTest, EachTypeWalksAtItsOwnSpeedAndIsSlowedDownByTheWaterAtItsOwnHeight) {
    const MonsterConfig config;
    ASSERT_LT(config.stats(MonsterType::kZombie).speed, config.stats(MonsterType::kSkeleton).speed);
    ASSERT_LT(config.stats(MonsterType::kZombie).height, config.stats(MonsterType::kSkeleton).height);
    for (const MonsterType type : kMonsterTypes) {
        const MonsterStats& stats = config.stats(type);
        EXPECT_NEAR(fastest_in_water(config, std::nullopt, type), stats.speed, 0.01f) << monster_type_name(type);
        // Half its height: the full slowdown.
        EXPECT_NEAR(fastest_in_water(config, 0.5f * stats.height, type), stats.speed / 2.0f, 0.01f)
            << monster_type_name(type);
        // A quarter of its height: half the slowdown.
        EXPECT_NEAR(fastest_in_water(config, 0.25f * stats.height, type), 0.75f * stats.speed, 0.01f)
            << monster_type_name(type);
    }
}

TEST(MonstersTest, AMonsterFacesTheWayItWalksAndThenThePlayer) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.0f, 8.0f, 0.0f}}});
    const Monster& monster = monsters.monsters()[0];
    EXPECT_FALSE(monster.walking);
    // Far from the player, it stands as it was put.
    monsters.animate(1.0f, player_at({0.0f, 0.0f, 0.0f}));
    EXPECT_EQ(monster.facing, 0.0f);
    EXPECT_FLOAT_EQ(monster.animation_time, 1.0f);
    // It walks towards -y, and its walk starts when it has sped up.
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    run(monsters, player, 1.0f);
    EXPECT_TRUE(monster.walking);
    EXPECT_NEAR(monster.facing, -std::numbers::pi_v<float> / 2.0f, 0.05f);
    EXPECT_GT(monster.animation_time, 0.5f);
    EXPECT_LT(monster.animation_time, 1.0f);
    // It stops at the player, and stands from then on. A player who steps around it, slowly enough for the monster not
    // to follow, is faced.
    run(monsters, player, 9.0f);
    EXPECT_FALSE(monster.walking);
    EXPECT_GT(monster.animation_time, 1.0f);
    EXPECT_NEAR(monster.facing, -std::numbers::pi_v<float> / 2.0f, 0.05f);
    const VerticalCylinder beside = player_at(monster.position + glm::vec3(1.0f, 0.0f, 0.0f));
    monsters.animate(kFrame, beside);
    EXPECT_NEAR(monster.facing, 0.0f, 1e-4f);
    // Not a player high above it, though.
    monsters.animate(kFrame, player_at(monster.position + glm::vec3(0.0f, 1.0f, 3.0f)));
    EXPECT_NEAR(monster.facing, 0.0f, 1e-4f);
    // A dead monster no longer turns.
    monsters.hurt(0, {.amount = 1000});
    monsters.animate(kFrame, player_at(monster.position + glm::vec3(0.0f, 1.0f, 0.0f)));
    EXPECT_NEAR(monster.facing, 0.0f, 1e-4f);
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

TEST(MonstersTest, MonstersWalkFarFromTheOrigin) {
    // As on a room level, which reaches 80 m from the origin. DetourCrowd hashes the cells of positions there with
    // products that overflow an int, which the build with sanitizers checks.
    const World world({.x_min = -100.0f, .x_max = -60.0f, .y_min = -100.0f, .y_max = -60.0f, .height = 10.0f});
    Monsters monsters(
        world, MonsterConfig{},
        std::vector<MonsterSpawn>{{.position = {-90.0f, -90.0f, 0.0f}}, {.position = {-70.0f, -90.0f, 0.0f}}});
    const VerticalCylinder player = player_at({-80.0f, -80.0f, 0.0f});
    run(monsters, player, 12.0f);
    for (const Monster& monster : monsters.monsters()) {
        EXPECT_LT(gap(monster, player), MonsterConfig{}.approach_distance + 0.05f);
    }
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
    const Monster& monster = monsters.monsters()[0];
    ASSERT_NEAR(monster.position.z, 3.0f, 0.1f);
    // It was just hurt, and attacks someone beside it.
    monsters.hurt(0, {.amount = 10});
    ASSERT_EQ(monsters.attack(kFrame, player_at(monster.position + glm::vec3(1.05f, 0.0f, 0.0f))).size(), 1U);
    const float facing = monster.facing;
    monsters.geometry_changed(empty_world(), {.min = {3.0f, -2.0f}, .max = {7.0f, 2.0f}});
    EXPECT_NEAR(monster.position.z, 0.0f, 0.1f);
    // It still flashes white and swings, facing as before, with the hit points it had.
    EXPECT_EQ(monster.hit_flash, kMonsterHitFlash);
    EXPECT_EQ(monster.attack_time, 0.0f);
    EXPECT_EQ(monster.facing, facing);
    EXPECT_EQ(monster.hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp - 10);
    EXPECT_FALSE(monster.walking);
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
    monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = 40, .facing = 1.5f});
    EXPECT_EQ(monsters.monsters()[0].facing, 1.5f);
    // A facing within a half turn stays as it is, to the last bit, so that saving and loading doesn't change it.
    for (const float facing : {-std::numbers::pi_v<float>, -3.0f, -0.1f, 0.7f, 2.9f, std::numbers::pi_v<float>}) {
        monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = 40, .facing = facing});
        EXPECT_EQ(monsters.monsters()[0].facing, facing);
    }
    // A facing beyond a half turn, as a save may have, is the same angle within it.
    monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = 40, .facing = 1.5f + (4.0f * std::numbers::pi_v<float>)});
    EXPECT_NEAR(monsters.monsters()[0].facing, 1.5f, 1e-4f);
    EXPECT_FALSE(monsters.monsters()[0].walking);
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, glm::vec3(2.0f, 7.0f, 0.0f)), 0.1f);
    EXPECT_EQ(monsters.monsters()[0].velocity, glm::vec3(0.0f));
    EXPECT_EQ(monsters.monsters()[0].hp, 40);
    monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = 1000, .facing = 0.0f});
    EXPECT_EQ(monsters.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = -5, .facing = 0.0f});
    EXPECT_EQ(monsters.monsters()[0].hp, 0);
    EXPECT_THROW(monsters.place(1, {.position = {0.0f, 0.0f, 0.0f}, .hp = 10, .facing = 0.0f}), std::out_of_range);
}

TEST(MonstersTest, AHurtMonsterLosesHitPointsAndShowsWhiteForAWhile) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    EXPECT_FALSE(monsters.hurt(0, {.amount = 35}));
    const Monster& monster = monsters.monsters()[0];
    EXPECT_EQ(monster.hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp - 35);
    EXPECT_TRUE(monster.alive());
    EXPECT_FLOAT_EQ(monster.hit_flash, kMonsterHitFlash);
    const VerticalCylinder player = player_at({-5.0f, 0.0f, 0.0f});
    monsters.update(0.1f, player, eyes_of(player), kSeesAll);
    EXPECT_NEAR(monster.hit_flash, kMonsterHitFlash - 0.1f, 1e-6f);
    monsters.update(0.15f, player, eyes_of(player), kSeesAll);
    EXPECT_EQ(monster.hit_flash, 0.0f);
    EXPECT_THROW(monsters.hurt(1, {.amount = 1}), std::out_of_range);
}

TEST(MonstersTest, AMonsterWithoutHitPointsIsGone) {
    Monsters monsters(empty_world(), MonsterConfig{},
                      std::vector<MonsterSpawn>{{.position = {3.0f, 0.0f, 0.0f}}, {.position = {-3.0f, 0.0f, 0.0f}}});
    // Walking, when it dies.
    run(monsters, player_at({8.0f, 0.0f, 0.0f}), 0.5f);
    ASSERT_GT(glm::length(monsters.monsters()[0].velocity), 0.1f);
    EXPECT_TRUE(monsters.hurt(0, {.amount = 1000}));
    const Monster& dead = monsters.monsters()[0];
    EXPECT_EQ(dead.velocity, glm::vec3(0.0f));
    EXPECT_EQ(dead.hp, 0);
    // Still drawn white until the flash ends.
    EXPECT_TRUE(dead.shown());
    EXPECT_FLOAT_EQ(dead.hit_flash, kMonsterHitFlash);
    EXPECT_FALSE(dead.alive());
    EXPECT_FALSE(monsters.hurt(0, {.amount = 10}));
    EXPECT_EQ(monsters.living(), std::vector<std::size_t>{1});
    ASSERT_EQ(monsters.bodies().size(), 1U);
    EXPECT_EQ(monsters.bodies()[0].base, monsters.monsters()[1].position);
    // It doesn't move, nor attack, nor is it pushed or moved out of the player, while the other monster comes up.
    const glm::vec3 where = dead.position;
    const VerticalCylinder player = player_at({2.0f, 0.0f, 0.0f});
    run(monsters, player, 3.0f);
    monsters.move_out_of(player);
    monsters.push(player, {1.0f, 0.0f}, 1.0f);
    monsters.move_by(0, {1.0f, 0.0f});
    EXPECT_EQ(dead.position, where);
    EXPECT_FALSE(dead.shown());
    EXPECT_LT(gap(monsters.monsters()[1], player), 0.2f);
    EXPECT_EQ(monsters.attack(kFrame, player_at(where)), std::vector<std::size_t>{});
}

TEST(MonstersTest, AMonsterPlacedWithoutHitPointsIsGone) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {5.0f, 0.0f, 0.0f}}});
    monsters.place(0, {.position = {2.0f, 7.0f, 0.0f}, .hp = 0, .facing = 0.0f});
    EXPECT_FALSE(monsters.monsters()[0].alive());
    EXPECT_FALSE(monsters.monsters()[0].shown());
    EXPECT_EQ(monsters.monsters()[0].position, glm::vec3(2.0f, 7.0f, 0.0f));
    EXPECT_TRUE(monsters.bodies().empty());
    run(monsters, player_at({-5.0f, 0.0f, 0.0f}), 1.0f);
    EXPECT_EQ(monsters.monsters()[0].position, glm::vec3(2.0f, 7.0f, 0.0f));
    // A level whose geometry changes doesn't bring it back.
    const World world = empty_world();
    monsters.geometry_changed(world, {.min = {-10.0f, -10.0f}, .max = {10.0f, 10.0f}});
    EXPECT_FALSE(monsters.monsters()[0].alive());
    EXPECT_TRUE(monsters.living().empty());
}

TEST(MonstersTest, StoppedMonstersStandStillUntilTheNextUpdate) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {6.0f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({-6.0f, 0.0f, 0.0f});
    run(monsters, player, 1.0f);
    ASSERT_GT(glm::length(monsters.monsters()[0].velocity), 1.0f);
    monsters.stop();
    EXPECT_EQ(monsters.monsters()[0].velocity, glm::vec3(0.0f));
    const glm::vec3 stopped = monsters.monsters()[0].position;
    // It starts again from rest: after a frame it walks much slower than before, which it would go on at otherwise.
    monsters.update(kFrame, player, eyes_of(player), kSeesAll);
    EXPECT_LT(glm::length(monsters.monsters()[0].velocity), 0.5f);
    run(monsters, player, 1.0f);
    EXPECT_LT(monsters.monsters()[0].position.x, stopped.x - 1.0f);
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
    monsters.update(kFrame, player, eyes_of(player), kSeesAll);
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

TEST(MonstersTest, AMonsterPressedIntoThePlayerAtAWallGoesBackWhereItStood) {
    // A wall along x at y = 0, whose mesh ends 0.6 m from its middle, and a monster at that edge.
    World world = empty_world();
    world.add_obstacle({.base_center = {0.0f, 0.0f, 0.0f}, .half_size = {10.0f, 0.2f}, .height = 3.0f});
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {-1.5f, 0.6f, 0.0f}}});
    const VerticalCylinder away = player_at({0.0f, 5.0f, 0.0f});
    monsters.update(kFrame, away, eyes_of(away), kSeesNothing);
    const glm::vec3 stood = monsters.monsters()[0].position;
    // Moved under a player beside the wall, as the crowd may move it, it can't get out away from the player, into the
    // wall.
    monsters.move_by(0, {1.5f, 0.0f});
    const VerticalCylinder player = player_at({0.0f, monsters.monsters()[0].position.y + 0.95f, 0.0f});
    ASSERT_TRUE(find_contact(monsters.monsters()[0].body(), player).has_value());
    monsters.move_out_of(player);
    EXPECT_FALSE(find_contact(monsters.monsters()[0].body(), player).has_value());
    EXPECT_LT(glm::distance(monsters.monsters()[0].position, stood), 0.01f);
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
        monsters.update(kFrame, player, eyes_of(player), kSeesAll);
        monsters.move_out_of(player);
        nearest = std::min(nearest, gap(monsters.monsters()[0], player));
    }
    EXPECT_LT(monsters.monsters()[0].position.x, 1.0f);  // On the player's side of the wall.
    EXPECT_LE(nearest, 0.1f);
}

TEST(MonstersTest, AMonsterHighBelowThePlayerIsntMoved) {
    Monsters monsters(empty_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.5f, 0.0f, 0.0f}}});
    // Not quite above it: the monster walks under the player, as they don't overlap.
    const VerticalCylinder player = player_at({0.0f, 0.0f, MonsterConfig{}.height + 0.1f});
    run(monsters, player, 2.0f, [&] { monsters.move_out_of(player); });
    EXPECT_LT(gap(monsters.monsters()[0], player), 0.0f);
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
/// A level 80 x 80 m and 10 m high, centered on the origin, for monsters that hear and see far.
World large_world() {
    return World({.x_min = -40.0f, .x_max = 40.0f, .y_min = -40.0f, .y_max = 40.0f, .height = 10.0f});
}

/// Runs `monsters` for `seconds` with `sees`, see run().
void run_seeing(Monsters& monsters, const VerticalCylinder& player, float seconds, const SightTest& sees) {
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds / kFrame)); ++frame) {
        monsters.update(kFrame, player, eyes_of(player), sees);
    }
}

TEST(MonstersTest, ADormantMonsterStandsUntilItSeesThePlayer) {
    Monsters monsters(large_world(), MonsterConfig{},
                      std::vector<MonsterSpawn>{{.position = {20.0f, 0.0f, 0.0f}, .facing = 1.0f}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    const float height = MonsterConfig{}.stats(MonsterType::kSkeleton).height;
    ASSERT_FALSE(monsters.monsters()[0].awake);
    EXPECT_EQ(monsters.monsters()[0].facing, 1.0f);
    const glm::vec3 start = monsters.monsters()[0].position;
    run_seeing(monsters, player, 2.0f, kSeesNothing);
    EXPECT_FALSE(monsters.monsters()[0].awake);
    EXPECT_EQ(monsters.monsters()[0].position, start);
    EXPECT_EQ(monsters.monsters()[0].facing, 1.0f);
    // It looks from its eyes to the player's.
    std::vector<std::pair<glm::vec3, glm::vec3>> looks;
    run_seeing(monsters, player, 1.0f, [&looks](const glm::vec3& from, const glm::vec3& to) {
        looks.emplace_back(from, to);
        return true;
    });
    ASSERT_EQ(looks.size(), 1U);
    EXPECT_EQ(looks[0].first, start + glm::vec3(0.0f, 0.0f, kMonsterEyeHeight * height));
    EXPECT_EQ(looks[0].second, eyes_of(player));
    EXPECT_TRUE(monsters.monsters()[0].awake);
    EXPECT_LT(monsters.monsters()[0].position.x, 19.0f);
}

TEST(MonstersTest, AMonsterLooksFromTheEyesOfItsOwnHeight) {
    const MonsterConfig config;
    const float height = config.stats(MonsterType::kZombie).height;
    ASSERT_LT(height, config.height);
    Monsters monsters(large_world(), config,
                      std::vector<MonsterSpawn>{{.type = MonsterType::kZombie, .position = {20.0f, 0.0f, 0.0f}}});
    EXPECT_EQ(monsters.monsters()[0].height, height);
    const glm::vec3 start = monsters.monsters()[0].position;
    std::vector<glm::vec3> eyes;
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 1.0f, [&eyes](const glm::vec3& from, const glm::vec3&) {
        eyes.push_back(from);
        return false;
    });
    ASSERT_FALSE(eyes.empty());
    EXPECT_EQ(eyes.front(), start + glm::vec3(0.0f, 0.0f, kMonsterEyeHeight * height));
}

TEST(MonstersTest, DormantMonstersLookOutOnlyNowAndThen) {
    Monsters monsters(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {20.0f, 0.0f, 0.0f}}});
    int looks = 0;
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 1.0f, [&looks](const glm::vec3&, const glm::vec3&) {
        ++looks;
        return false;
    });
    EXPECT_EQ(looks, static_cast<int>(std::lround(1.0f / kMonsterSenseInterval)));
}

TEST(MonstersTest, AMonsterSeesOnlyWithinItsSightDistance) {
    for (const float x : {36.0f, 38.0f}) {
        Monsters monsters(large_world(), MonsterConfig{},
                          std::vector<MonsterSpawn>{{.position = {x, 0.0f, 0.0f}}, {.position = {-x, 0.0f, 0.0f}}});
        // The player 5 m from the middle: one monster within 40 m, the other beyond.
        run_seeing(monsters, player_at({5.0f, 0.0f, 0.0f}), 0.1f, kSeesAll);
        EXPECT_TRUE(monsters.monsters()[0].awake) << x;
        EXPECT_FALSE(monsters.monsters()[1].awake) << x;
    }
}

TEST(MonstersTest, AMonsterHearsThePlayerNearbyIfTheWayIsntTooLong) {
    // Through the door in the middle of the wall at y = 0, 8 m away from both: about 16.5 m, more than twice 6 m and
    // less than twice 12 m, though the player is only 4 m away in a straight line.
    for (const float hear_distance : {12.0f, 6.0f}) {
        MonsterConfig config;
        config.hear_distance = hear_distance;
        Monsters monsters(world_with_door(), config, std::vector<MonsterSpawn>{{.position = {8.0f, -2.0f, 0.0f}}});
        run_seeing(monsters, player_at({8.0f, 2.0f, 0.0f}), 0.1f, kSeesNothing);
        EXPECT_EQ(monsters.monsters()[0].awake, hear_distance == 12.0f) << hear_distance;
    }
    // Nor through a closed door that keeps out all sound, nor beyond the distance.
    MonsterConfig deafening;
    deafening.closed_door_muffling = 1.0f;
    Monsters behind_door(world_with_door(), deafening, std::vector<MonsterSpawn>{{.position = {0.0f, -2.0f, 0.0f}}});
    behind_door.set_door_passable(0, false);
    run_seeing(behind_door, player_at({0.0f, 2.0f, 0.0f}), 0.1f, kSeesNothing);
    EXPECT_FALSE(behind_door.monsters()[0].awake);
    Monsters far(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {13.0f, 0.0f, 0.0f}}});
    run_seeing(far, player_at({0.0f, 0.0f, 0.0f}), 0.1f, kSeesNothing);
    EXPECT_FALSE(far.monsters()[0].awake);
    Monsters near(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {11.0f, 0.0f, 0.0f}}});
    run_seeing(near, player_at({0.0f, 0.0f, 0.0f}), 0.1f, kSeesNothing);
    EXPECT_TRUE(near.monsters()[0].awake);
}

TEST(MonstersTest, AClosedDoorMufflesThePlayer) {
    // Through the door in the middle of the wall at y = 0, which halves the reach of 12 m: within 6 m in a straight
    // line, with a path of at most 12 m.
    struct Case {
        glm::vec3 monster;
        glm::vec3 player;
        bool hears_through_closed_door;
    };
    for (const Case& test :
         {Case{.monster = {0.0f, -2.0f, 0.0f}, .player = {0.0f, 2.0f, 0.0f}, .hears_through_closed_door = true},
          // 7 m away.
          Case{.monster = {0.0f, -4.0f, 0.0f}, .player = {0.0f, 3.0f, 0.0f}, .hears_through_closed_door = false},
          // 2 m away, with a path of about 2 * sqrt(5.1^2 + 1^2), 10.4 m, through the door.
          Case{.monster = {5.5f, -1.0f, 0.0f}, .player = {5.5f, 1.0f, 0.0f}, .hears_through_closed_door = true},
          // Of about 2 * sqrt(6.6^2 + 1^2), 13.4 m.
          Case{.monster = {7.0f, -1.0f, 0.0f}, .player = {7.0f, 1.0f, 0.0f}, .hears_through_closed_door = false}}) {
        for (const bool open : {true, false}) {
            Monsters monsters(world_with_door(), MonsterConfig{},
                              std::vector<MonsterSpawn>{{.position = test.monster}});
            monsters.set_door_passable(0, open);
            run_seeing(monsters, player_at(test.player), 0.1f, kSeesNothing);
            EXPECT_EQ(monsters.monsters()[0].awake, open || test.hears_through_closed_door)
                << test.monster.x << " " << test.monster.y << (open ? ", open" : ", closed");
        }
    }
}

TEST(MonstersTest, AMonsterHearsAroundAClosedDoorThroughAnOpenOne) {
    // A wall along x at y = 0 across the level, with doors 2 m wide at x = -4, closed, and x = 4, open.
    World world = empty_world();
    for (const float x : {-7.5f, 0.0f, 7.5f}) {
        const float half_length = x == 0.0f ? 3.0f : 2.5f;
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {half_length, 0.2f}, .height = 3.0f});
    }
    for (const float x : {-4.0f, 4.0f}) {
        world.add_door({.base_center = {x, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    }
    // 7 m away, beyond the 6 m heard through the closed door, which is the shorter way, but with a way of about
    // 2 * sqrt(8^2 + 3.5^2), 17.5 m, through the open door, less than twice 12 m.
    Monsters monsters(world, MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {-4.0f, -3.5f, 0.0f}}});
    monsters.set_door_passable(0, false);
    run_seeing(monsters, player_at({-4.0f, 3.5f, 0.0f}), 0.1f, kSeesNothing);
    EXPECT_TRUE(monsters.monsters()[0].awake);
}

TEST(MonstersTest, AClosedDoorMufflesAlerts) {
    // Alerted within 6 m, and 3 m through the closed door.
    for (const float y : {1.2f, 2.0f}) {
        Monsters monsters(world_with_door(), MonsterConfig{},
                          std::vector<MonsterSpawn>{{.position = {0.0f, -y, 0.0f}}, {.position = {0.0f, y, 0.0f}}});
        monsters.set_door_passable(0, false);
        monsters.wake(0);
        EXPECT_EQ(monsters.monsters()[1].awake, y == 1.2f) << y;
    }
    // Also where an open door elsewhere gives a way around, of about 12.4 m, too long for 6 m, while the way through
    // the closed door at x = 2 is about 4.5 m.
    World world = empty_world();
    for (const auto& [x, half_length] : {std::pair{-8.5f, 1.5f}, std::pair{-2.0f, 3.0f}, std::pair{6.5f, 3.5f}}) {
        world.add_obstacle({.base_center = {x, 0.0f, 0.0f}, .half_size = {half_length, 0.2f}, .height = 3.0f});
    }
    for (const float x : {-6.0f, 2.0f}) {
        world.add_door({.base_center = {x, 0.0f, 0.0f}, .width = 2.0f, .height = 3.0f, .yaw = 0.0f, .sounds = {}});
    }
    Monsters monsters(world, MonsterConfig{},
                      std::vector<MonsterSpawn>{{.position = {0.0f, -1.0f, 0.0f}}, {.position = {0.0f, 1.0f, 0.0f}}});
    monsters.set_door_passable(1, false);
    monsters.wake(0);
    EXPECT_TRUE(monsters.monsters()[1].awake);
}

TEST(MonstersTest, AWakingMonsterAlertsThoseNearItInTurn) {
    // A line of monsters 5 m apart, alerted within 6 m, then one 7 m further, and the player far away.
    Monsters monsters(large_world(), MonsterConfig{},
                      std::vector<MonsterSpawn>{{.position = {-30.0f, 0.0f, 0.0f}},
                                                {.position = {-25.0f, 0.0f, 0.0f}},
                                                {.position = {-20.0f, 0.0f, 0.0f}},
                                                {.position = {-13.0f, 0.0f, 0.0f}}});
    monsters.wake(0);
    EXPECT_TRUE(monsters.monsters()[0].awake);
    EXPECT_TRUE(monsters.monsters()[1].awake);
    EXPECT_TRUE(monsters.monsters()[2].awake);
    EXPECT_FALSE(monsters.monsters()[3].awake);
}

TEST(MonstersTest, AHurtMonsterWakesAndAlertsOthers) {
    Monsters monsters(
        large_world(), MonsterConfig{},
        std::vector<MonsterSpawn>{{.position = {-30.0f, 0.0f, 0.0f}}, {.position = {-26.0f, 0.0f, 0.0f}}});
    monsters.hurt(0, {.amount = 10});
    EXPECT_TRUE(monsters.monsters()[0].awake);
    EXPECT_TRUE(monsters.monsters()[1].awake);
    // A dead monster isn't awake.
    monsters.hurt(1, {.amount = 1000});
    EXPECT_FALSE(monsters.monsters()[1].awake);
}

TEST(MonstersTest, ADormantMonsterDoesntAttack) {
    Monsters monsters(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {1.05f, 0.0f, 0.0f}}});
    const VerticalCylinder player = player_at({0.0f, 0.0f, 0.0f});
    EXPECT_TRUE(monsters.attack(kFrame, player).empty());
    monsters.wake(0);
    EXPECT_EQ(monsters.attack(kFrame, player), std::vector<std::size_t>{0});
}

TEST(MonstersTest, AMonsterForgetsAPlayerFarAwayForLong) {
    MonsterConfig config;
    config.forget_distance = 20.0f;
    config.forget_time = 2.0f;
    config.stats(MonsterType::kSkeleton).speed = 0.01f;  // So that it stays far.
    Monsters monsters(large_world(), config,
                      std::vector<MonsterSpawn>{{.position = {-30.0f, 0.0f, 0.0f}, .awake = true}});
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 1.5f, kSeesNothing);
    EXPECT_TRUE(monsters.monsters()[0].awake);
    // Coming nearer for a moment starts the time again.
    run_seeing(monsters, player_at({-15.0f, 0.0f, 0.0f}), 0.1f, kSeesNothing);
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 1.5f, kSeesNothing);
    EXPECT_TRUE(monsters.monsters()[0].awake);
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 0.6f, kSeesNothing);
    EXPECT_FALSE(monsters.monsters()[0].awake);
    // Dormant, it stops.
    run_seeing(monsters, player_at({0.0f, 0.0f, 0.0f}), 1.0f, kSeesNothing);
    EXPECT_EQ(monsters.monsters()[0].velocity, glm::vec3(0.0f));
}

TEST(MonstersTest, MonstersCanBeAddedWhileTheCrowdHasRoom) {
    Monsters monsters(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.0f, 0.0f, 0.0f}}});
    EXPECT_EQ(monsters.spawn_count(), 1U);
    for (std::size_t i = 0; i < kMaxAddedMonsters; ++i) {
        const float x = -35.0f + (2.0f * static_cast<float>(i));
        EXPECT_EQ(monsters.add({.position = {x, 20.0f, 0.0f}, .hp = 100, .facing = 0.5f, .awake = i == 0}), i + 1);
    }
    EXPECT_EQ(monsters.monsters().size(), kMaxAddedMonsters + 1);
    EXPECT_EQ(monsters.spawn_count(), 1U);
    const Monster& added = monsters.monsters()[1];
    EXPECT_LT(glm::distance(added.position, glm::vec3(-35.0f, 20.0f, 0.0f)), 0.1f);
    EXPECT_EQ(added.facing, 0.5f);
    EXPECT_TRUE(added.awake);
    EXPECT_FALSE(monsters.monsters()[2].awake);
    EXPECT_EQ(added.hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    EXPECT_EQ(monsters.add({.position = {0.0f, -20.0f, 0.0f}, .hp = 100}), std::nullopt);
    EXPECT_EQ(monsters.monsters().size(), kMaxAddedMonsters + 1);
    // A dead one needs no room.
    EXPECT_EQ(monsters.add({.position = {0.0f, -25.0f, 0.0f}, .hp = 0}), kMaxAddedMonsters + 1);
    EXPECT_FALSE(monsters.monsters().back().alive());
    // A dead monster leaves room.
    monsters.hurt(0, {.amount = 1000});
    EXPECT_EQ(monsters.add({.position = {0.0f, -20.0f, 0.0f}, .hp = 100}), kMaxAddedMonsters + 2);
}

TEST(MonstersTest, APlacedMonsterIsAwakeAsPlaced) {
    Monsters monsters(large_world(), MonsterConfig{}, std::vector<MonsterSpawn>{{.position = {0.0f, 0.0f, 0.0f}}});
    monsters.place(0, {.position = {5.0f, 0.0f, 0.0f}, .hp = 50, .awake = true});
    EXPECT_TRUE(monsters.monsters()[0].awake);
    monsters.place(0, {.position = {5.0f, 0.0f, 0.0f}, .hp = 50, .awake = false});
    EXPECT_FALSE(monsters.monsters()[0].awake);
    monsters.place(0, {.position = {5.0f, 0.0f, 0.0f}, .hp = 0, .awake = true});
    EXPECT_FALSE(monsters.monsters()[0].awake);
}

/// A config whose debug levels have `skeletons` skeletons and `zombies` zombies.
GameConfig config_with_monsters(int skeletons, int zombies = 0) {
    GameConfig config;
    config.level.debug.monster_counts = {skeletons, zombies};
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

/// Whether a monster 20 m from the player, too far to hear them, wakes within 0.5 s, with a wall `wall_height` metres
/// high 2 m in front of the player, between them.
bool wakes_behind_wall(float wall_height) {
    Level level{.layout = LayoutKind::kDebug,
                .world = large_world(),
                .player_start = {0.0f, 0.0f, 0.0f},
                .player_yaw = 0.0f,
                .info = "A low wall between the player and a monster",
                .monsters = {{.position = {20.0f, 0.0f, 0.0f}}}};
    level.world.add_obstacle({.base_center = {2.0f, 0.0f, 0.0f}, .half_size = {0.1f, 5.0f}, .height = wall_height});
    Game game(GameConfig{}, std::move(level));
    for (int frame = 0; frame < 25; ++frame) {
        game.update({}, kFrame);
    }
    return game.monsters()[0].awake;
}

TEST(GameMonstersTest, AMonsterLooksForThePlayersEyes) {
    const GameConfig config;
    ASSERT_NEAR(config.player.height - config.player.eye_depth, 1.58f, 1e-6f);
    // The sight from the monster's eyes, at about 1.58 m on the mesh, to the player's, at 1.58 m, is about 1.58 m high
    // at the wall: over a wall of 1.55 m, which hides lower eyes, such as at 90% of the height (1.53 m), but not over
    // one of 1.6 m, which hides the eyes but not, e.g., the top of the head.
    EXPECT_TRUE(wakes_behind_wall(1.55f));
    EXPECT_FALSE(wakes_behind_wall(1.6f));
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
        EXPECT_EQ(save.progress->monsters[i].facing, game.monsters()[i].facing);
        EXPECT_NE(game.monsters()[i].facing, 0.0f);
    }
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);

    Game loaded(config_with_monsters(2), 1, LayoutKind::kDebug);
    loaded.load(save);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_LT(glm::distance(loaded.monsters()[i].position, game.monsters()[i].position), 0.01f);
        EXPECT_EQ(loaded.monsters()[i].facing, game.monsters()[i].facing);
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

TEST(GameMonstersTest, TheWaterOfTheLevelSlowsMonstersDownAsItSlowsThePlayer) {
    const GameConfig config;
    Game game(config, open_level({8.0f, 0.0f, 0.0f}));
    // Half the height of the monster deep at its feet, which are a little above the floor, on the mesh. Walking slows
    // down to the swimming speed at WaterMovementConfig::swim_depth, so here by a part of that.
    const float depth = 0.5f;
    game.set_water_level(game.monsters()[0].position.z +
                         (depth * config.monsters.stats(MonsterType::kSkeleton).height));
    const float slowest = config.water.swim_speed / config.walk_speed;
    const float expected = config.monsters.stats(MonsterType::kSkeleton).speed *
                           (1.0f + ((slowest - 1.0f) * depth / config.water.swim_depth));
    float fastest = 0.0f;
    for (int frame = 0; frame < 150; ++frame) {
        game.update({}, kFrame);
        fastest = std::max(fastest, glm::length(glm::vec2(game.monsters()[0].velocity)));
    }
    EXPECT_NEAR(fastest, expected, 0.01f);
    EXPECT_LT(expected, config.monsters.stats(MonsterType::kSkeleton).speed - 0.4f);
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
    for (int frame = 0; frame < 125; ++frame) {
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
    // Off within about 2 s (2.04 s with monsters of 1.7 m).
    for (int frame = 0; frame < static_cast<int>(std::lround(2.5f / kFrame)); ++frame) {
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

/// Turns the view of the player of `game` by `pitch` radians, positive up, without moving anything.
void look(Game& game, float pitch) { game.update({.mouse_rotation = {0.0f, pitch}}, 0.0f); }

/// A game in open_level() with the monster 1.5 m in front of the player, who looks down at it, and knows Burning Hands.
Game game_with_monster_in_front() {
    Game game(GameConfig{}, open_level({1.5f, 0.0f, 0.0f}));
    look(game, -0.3f);
    EXPECT_TRUE(game.learn(Spell::kBurningHands));
    return game;
}

TEST(GameBurningHandsTest, ANewPartyDoesntKnowBurningHands) {
    Game game(GameConfig{}, open_level({1.5f, 0.0f, 0.0f}));
    look(game, -0.3f);
    EXPECT_FALSE(game.party()[0].knows(Spell::kBurningHands));
    EXPECT_FALSE(game.cast(Spell::kBurningHands));
    EXPECT_EQ(game.magic().mana, game.magic().max_mana);
    EXPECT_EQ(game.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    EXPECT_TRUE(game.take_casts().empty());
    EXPECT_TRUE(game.learn(Spell::kBurningHands));
    EXPECT_FALSE(game.learn(Spell::kBurningHands));
    EXPECT_TRUE(game.party()[0].knows(Spell::kBurningHands));
}

TEST(GameBurningHandsTest, HurtsTheMonsterInFrontWithinTouch) {
    Game game = game_with_monster_in_front();
    const MagicConfig& config = game.magic_config();
    ASSERT_EQ(game.touched_monster(), std::optional<std::size_t>(0));
    ASSERT_TRUE(game.cast(Spell::kBurningHands));
    EXPECT_EQ(game.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp -
                                         config.spell(Spell::kBurningHands).effect_strength);
    EXPECT_FLOAT_EQ(game.monsters()[0].hit_flash, kMonsterHitFlash);
    EXPECT_FLOAT_EQ(game.magic().mana, game.magic().max_mana - config.spell(Spell::kBurningHands).cost);
    EXPECT_EQ(game.take_casts(), std::vector<Spell>{Spell::kBurningHands});
    EXPECT_EQ(game.take_monster_hurts(), std::vector<std::size_t>{0});
    EXPECT_TRUE(game.take_monster_hurts().empty());
    // White for kMonsterHitFlash of game time.
    game.update({}, 0.1f);
    EXPECT_GT(game.monsters()[0].hit_flash, 0.0f);
    game.update({}, 0.12f);
    EXPECT_EQ(game.monsters()[0].hit_flash, 0.0f);
}

TEST(GameBurningHandsTest, ListsEachHurtUntilTheMonsterDies) {
    Game game = game_with_monster_in_front();
    const int damage = game.magic_config().spell(Spell::kBurningHands).effect_strength;
    const int casts = (MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp + damage - 1) / damage;
    for (int cast = 0; cast < casts; ++cast) {
        ASSERT_TRUE(game.cast(Spell::kBurningHands));
    }
    EXPECT_FALSE(game.monsters()[0].alive());
    EXPECT_EQ(game.take_monster_hurts(), std::vector<std::size_t>(static_cast<std::size_t>(casts), 0));
    // Burning Hands is still cast, once a character can act again, but hurts nothing.
    game.update({}, game.party_config().action_cooldown);
    ASSERT_TRUE(game.cast(Spell::kBurningHands));
    EXPECT_TRUE(game.take_monster_hurts().empty());
}

TEST(GameBurningHandsTest, TheNextLevelDropsTheAttacksAndHurtsOfTheLevelBefore) {
    // A monster close enough to attack at once, which Burning Hands hurts.
    Game game(GameConfig{}, open_level({1.05f, 0.0f, 0.0f}));
    look(game, -0.3f);
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    ASSERT_TRUE(game.cast(Spell::kBurningHands));
    ASSERT_LT(game.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    game.next_level();
    EXPECT_TRUE(game.take_monster_attacks().empty());
    EXPECT_TRUE(game.take_monster_hurts().empty());
}

/// A game in an empty level whose player stands at the origin facing +x, with monsters at `monsters`.
Game game_with_monsters_at(const std::vector<glm::vec3>& monsters) {
    Level level = open_level(monsters.at(0));
    level.monsters.clear();
    for (const glm::vec3& monster : monsters) {
        level.monsters.push_back({.position = monster});
    }
    return {GameConfig{}, std::move(level)};
}

/// The point `distance` metres from the origin on the floor, `degrees` to the left of +x.
glm::vec3 on_floor(float distance, float degrees) {
    const float angle = degrees * std::numbers::pi_v<float> / 180.0f;
    return {distance * std::cos(angle), distance * std::sin(angle), 0.0f};
}

TEST(GameBurningHandsTest, HitsAMonsterNearTheCenterOfTheView) {
    // Looking straight ahead, at its head, which is about as high as the eyes.
    EXPECT_EQ(game_with_monsters_at({{1.5f, 0.0f, 0.0f}}).touched_monster(), std::optional<std::size_t>(0));
    // Looking up a little, just over its head: the view passes 0.11 m above its top (1.75 m on the mesh) at the front.
    Game over = game_with_monsters_at({{1.5f, 0.0f, 0.0f}});
    look(over, 0.25f);
    EXPECT_EQ(over.touched_monster(), std::optional<std::size_t>(0));
    // Beside the view, which passes beside its body: 1.5 m away, its radius takes up 15.4 degrees seen from the eyes,
    // so with Game::kTouchAimAngle of 15 degrees, its axis may be up to 30.4 degrees off.
    EXPECT_EQ(game_with_monsters_at({on_floor(1.5f, 25.0f)}).touched_monster(), std::optional<std::size_t>(0));
    EXPECT_EQ(game_with_monsters_at({on_floor(1.5f, -25.0f)}).touched_monster(), std::optional<std::size_t>(0));
    EXPECT_FALSE(game_with_monsters_at({on_floor(1.5f, 35.0f)}).touched_monster().has_value());
    EXPECT_FALSE(game_with_monsters_at({on_floor(1.5f, -35.0f)}).touched_monster().has_value());
    EXPECT_FALSE(game_with_monsters_at({on_floor(1.5f, 180.0f)}).touched_monster().has_value());
    // Looking up, high over it: 40 degrees, more than its radius and the aim angle (30.4 degrees) above its top, which
    // is a little above the eyes.
    Game up = game_with_monsters_at({{1.5f, 0.0f, 0.0f}});
    look(up, 0.7f);
    EXPECT_FALSE(up.touched_monster().has_value());
}

TEST(GameBurningHandsTest, HitsTheClosestMonsterNearTheCenterOfTheView) {
    // One at the center, the other nearer, 30 degrees aside, which the view passes, in either order.
    EXPECT_EQ(game_with_monsters_at({on_floor(1.0f, 30.0f), {1.8f, 0.0f, 0.0f}}).touched_monster(),
              std::optional<std::size_t>(0));
    Game game = game_with_monsters_at({{1.8f, 0.0f, 0.0f}, on_floor(1.0f, 30.0f)});
    EXPECT_EQ(game.touched_monster(), std::optional<std::size_t>(1));
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    ASSERT_TRUE(game.cast(Spell::kBurningHands));
    EXPECT_EQ(game.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    EXPECT_LT(game.monsters()[1].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
}

TEST(GameBurningHandsTest, HitsAMonsterThatTheViewMeetsBesideADoorJamb) {
    // A jamb hides the monster's axis, but not the part of its body that the center of the view meets.
    Level level = open_level({1.5f, 0.35f, 0.0f});
    level.world.add_obstacle({.base_center = {0.8f, 1.6f, 0.0f}, .half_size = {0.05f, 1.5f}, .height = 3.0f});
    Game game(GameConfig{}, std::move(level));
    look(game, -0.3f);
    EXPECT_EQ(game.touched_monster(), std::optional<std::size_t>(0));
}

TEST(GameBurningHandsTest, MissesAMonsterThatIsntWithinTouchOrIsHidden) {
    // Beyond reach: its body begins 2.6 m ahead.
    Game far = game_with_monsters_at({{3.0f, 0.0f, 0.0f}});
    look(far, -0.1f);
    ASSERT_TRUE(far.learn(Spell::kBurningHands));
    EXPECT_FALSE(far.touched_monster().has_value());
    // The spell is cast all the same, and costs its mana.
    ASSERT_TRUE(far.cast(Spell::kBurningHands));
    EXPECT_EQ(far.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp);
    EXPECT_LT(far.magic().mana, far.magic().max_mana);
    EXPECT_EQ(far.monsters()[0].hit_flash, 0.0f);
    // Behind a wall, at the center of the view and beside it.
    for (const glm::vec3& monster : {glm::vec3(1.5f, 0.0f, 0.0f), on_floor(1.5f, 10.0f)}) {
        Level level = open_level(monster);
        level.world.add_obstacle({.base_center = {0.8f, 0.0f, 0.0f}, .half_size = {0.05f, 3.0f}, .height = 3.0f});
        Game walled(GameConfig{}, std::move(level));
        look(walled, -0.3f);
        EXPECT_FALSE(walled.touched_monster().has_value());
    }
}

TEST(GameBurningHandsTest, AKilledMonsterIsGoneAndStaysGoneInASave) {
    Game game = game_with_monster_in_front();
    const int strength = game.magic_config().spell(Spell::kBurningHands).effect_strength;
    const int casts = (MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp + strength - 1) / strength;
    for (int i = 0; i < casts; ++i) {
        ASSERT_TRUE(game.cast(Spell::kBurningHands));
    }
    EXPECT_FALSE(game.monsters()[0].alive());
    EXPECT_FALSE(game.touched_monster().has_value());
    // The player walks through where it stood, and it doesn't attack.
    const glm::vec3 where = game.monsters()[0].position;
    for (int frame = 0; frame < 150; ++frame) {
        game.update({.forward = 1.0f}, kFrame);
    }
    EXPECT_GT(game.player().position().x, where.x + 1.0f);
    EXPECT_EQ(game.monsters()[0].position, where);
    EXPECT_FALSE(game.last_monster_attack().has_value());

    const SavedGame save = game.progress_save();
    EXPECT_EQ(save.progress->monsters[0].hp, 0);
    EXPECT_TRUE(save.progress->party[0].knows(Spell::kBurningHands));
}

TEST(GameBurningHandsTest, ALoadedGameKeepsDeadMonstersDeadAndTheLearnedSpells) {
    // A level given to the game can't be loaded, since loading generates the level from its seed.
    Game game(config_with_monsters(2), 1, LayoutKind::kDebug);
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    SavedGame save = game.progress_save();
    save.progress->monsters[0].hp = 0;
    Game loaded(config_with_monsters(2), 1, LayoutKind::kDebug);
    ASSERT_FALSE(loaded.party()[0].knows(Spell::kBurningHands));
    loaded.load(parse_saved_game(save_to_json(save)));
    EXPECT_FALSE(loaded.monsters()[0].alive());
    EXPECT_TRUE(loaded.monsters()[1].alive());
    EXPECT_TRUE(loaded.party()[0].knows(Spell::kBurningHands));
    const glm::vec3 where = loaded.monsters()[0].position;
    for (int frame = 0; frame < 50; ++frame) {
        loaded.update({}, kFrame);
    }
    EXPECT_EQ(loaded.monsters()[0].position, where);
}

TEST(GameBurningHandsTest, AKilledMonsterFlashesWhiteWithoutAttackingAndThenIsGone) {
    // Touching the player, ready to attack.
    Game game = game_with_monsters_at({{1.05f, 0.0f, 0.0f}});
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    while (game.monsters()[0].alive()) {
        ASSERT_TRUE(game.cast(Spell::kBurningHands));
    }
    const glm::vec3 where = game.monsters()[0].position;
    EXPECT_TRUE(game.monsters()[0].shown());
    game.update({}, 0.1f);
    EXPECT_TRUE(game.monsters()[0].shown());
    EXPECT_EQ(game.monsters()[0].position, where);
    game.update({}, 0.12f);
    EXPECT_FALSE(game.monsters()[0].shown());
    EXPECT_FALSE(game.last_monster_attack().has_value());
    EXPECT_EQ(game.party()[0].hp, game.party()[0].max_hp);
}

TEST(GameMonstersTest, WithoutMonsterAIMonstersStandStillAndDontAttack) {
    Game game(config_with_monsters(3), 1, LayoutKind::kDebug);
    EXPECT_TRUE(game.monster_ai());
    for (int frame = 0; frame < 20; ++frame) {
        game.update({}, kFrame);
    }
    game.set_monster_ai(false);
    EXPECT_FALSE(game.monster_ai());
    std::vector<glm::vec3> before;
    for (const Monster& monster : game.monsters()) {
        EXPECT_EQ(monster.velocity, glm::vec3(0.0f));
        before.push_back(monster.position);
    }
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    for (std::size_t i = 0; i < before.size(); ++i) {
        EXPECT_EQ(game.monsters()[i].position, before[i]) << i;
    }
    game.set_monster_ai(true);
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    float moved = 0.0f;
    for (std::size_t i = 0; i < before.size(); ++i) {
        moved += glm::distance(game.monsters()[i].position, before[i]);
    }
    EXPECT_GT(moved, 3.0f);
}

TEST(GameMonstersTest, WithoutMonsterAIAMonsterTouchingThePlayerDoesntAttackButStillFlashes) {
    Game game = game_with_monsters_at({{1.05f, 0.0f, 0.0f}});
    game.set_monster_ai(false);
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    ASSERT_TRUE(game.cast(Spell::kBurningHands));
    for (int frame = 0; frame < 100; ++frame) {
        game.update({}, kFrame);
    }
    EXPECT_FALSE(game.last_monster_attack().has_value());
    EXPECT_EQ(game.monsters()[0].hit_flash, 0.0f);
}

TEST(GameMonstersTest, InGodModeAttacksHurtNoOneButAreKept) {
    Game game = game_with_monsters_at({{1.05f, 0.0f, 0.0f}});
    game.set_god_mode(true);
    Game mortal = game_with_monsters_at({{1.05f, 0.0f, 0.0f}});
    for (int frame = 0; frame < 300; ++frame) {
        game.update({}, kFrame);
        mortal.update({}, kFrame);
    }
    for (const Character& character : game.party()) {
        EXPECT_EQ(character.hp, character.max_hp);
    }
    // The same attacks as without god mode, which flash red and sound.
    ASSERT_TRUE(game.last_monster_attack().has_value());
    ASSERT_TRUE(mortal.last_monster_attack().has_value());
    EXPECT_EQ(game.last_monster_attack()->hit, mortal.last_monster_attack()->hit);
    const std::vector<std::size_t> attacks = game.take_monster_attacks();
    EXPECT_FALSE(attacks.empty());
    EXPECT_EQ(attacks, mortal.take_monster_attacks());
}

TEST(GameMonstersTest, WithoutMonsterAITheTimeBetweenAttacksDoesntPass) {
    Game game = game_with_monsters_at({{1.05f, 0.0f, 0.0f}});
    game.update({}, kFrame);
    ASSERT_TRUE(game.last_monster_attack().has_value());
    const double first = game.last_monster_attack()->time;
    // Off for longer than the time between attacks.
    game.set_monster_ai(false);
    for (int frame = 0; frame < 150; ++frame) {
        game.update({}, kFrame);
    }
    game.set_monster_ai(true);
    const float interval = MonsterConfig{}.stats(MonsterType::kSkeleton).attack_interval;
    for (int frame = 0; frame < static_cast<int>(std::lround(interval / kFrame)) - 5; ++frame) {
        game.update({}, kFrame);
        ASSERT_EQ(game.last_monster_attack()->time, first) << frame;
    }
    for (int frame = 0; frame < 10; ++frame) {
        game.update({}, kFrame);
    }
    EXPECT_GT(game.last_monster_attack()->time, first);
}

TEST(GameBurningHandsTest, ADoorThatIsntOpenStopsIt) {
    // The player in front of the closed door, looking at it, down. Behind it, within reach, one monster is where the
    // center of the view would meet its body, and the other 20 degrees aside, where only the cone would find it.
    for (const glm::vec3& monster : {glm::vec3(0.0f, 0.7f, 0.0f), glm::vec3(0.55f, 0.7f, 0.0f)}) {
        Level level = make_door_level();
        level.player_start = {0.0f, -0.8f, 0.0f};
        level.monsters = {{.position = monster}};
        Game game(GameConfig{}, std::move(level));
        game.set_monster_ai(false);
        look(game, -0.3f);
        ASSERT_TRUE(game.learn(Spell::kBurningHands));
        EXPECT_FALSE(game.touched_monster().has_value()) << monster.x;
        ASSERT_TRUE(game.cast(Spell::kBurningHands));
        EXPECT_EQ(game.monsters()[0].hp, MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp) << monster.x;
        // Nor while the door opens.
        ASSERT_TRUE(game.set_door_open(0, true));
        game.update({}, Door::kMoveTime / 2.0f);
        ASSERT_FALSE(game.doors()[0].passable());
        EXPECT_FALSE(game.touched_monster().has_value()) << monster.x;
        // Once it is open, the spell goes through the doorway.
        game.update({}, Door::kMoveTime);
        ASSERT_TRUE(game.doors()[0].passable());
        EXPECT_EQ(game.touched_monster(), std::optional<std::size_t>(0)) << monster.x;
        // And not once it closes again.
        ASSERT_TRUE(game.set_door_open(0, false));
        game.update({}, Door::kMoveTime * 1.5f);
        EXPECT_FALSE(game.touched_monster().has_value()) << monster.x;
    }
}

TEST(GameBurningHandsTest, ADoorClosesWhereAKilledMonsterStood) {
    Level level = make_door_level();
    level.player_start = {0.0f, -1.3f, 0.0f};
    level.monsters = {{.position = {0.0f, 3.0f, 0.0f}}};
    Game game(GameConfig{}, std::move(level));
    ASSERT_TRUE(game.set_door_open(0, true));
    for (int frame = 0; frame < 300; ++frame) {
        game.update({}, kFrame);
    }
    ASSERT_TRUE(game.doors()[0].passable());
    ASSERT_FALSE(game.set_door_open(0, false));
    // The monster stands in the doorway, in front of the player, who looks down at it.
    ASSERT_TRUE(game.learn(Spell::kBurningHands));
    look(game, -0.3f);
    while (game.monsters()[0].alive()) {
        ASSERT_EQ(game.touched_monster(), std::optional<std::size_t>(0));
        ASSERT_TRUE(game.cast(Spell::kBurningHands));
    }
    EXPECT_TRUE(game.set_door_open(0, false));
}

/// The settings of a game whose characters each have the sword of make_equippable_items() equipped, and carry its axe.
GameConfig config_with_swords() {
    GameConfig config;
    config.level.items = make_equippable_items();
    config.party.starting_items = {"sword", "axe"};
    return config;
}

/// A game with swords, see config_with_swords(), in an empty level with a monster at `monster`, which stands still and
/// doesn't attack, and the player at the origin facing +x.
Game game_with_swords(const glm::vec3& monster) {
    Game game(config_with_swords(), open_level(monster));
    game.set_monster_ai(false);
    return game;
}

constexpr WeaponStats kSwordStats{.min_damage = 4, .max_damage = 7, .cooldown = 1.0f};

TEST(GameStrikeTest, EachCharacterStrikesInTurnAndWaitsForTheCooldownOfTheWeapon) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    ASSERT_EQ(game.items().at(kSword).weapon, kSwordStats);
    ASSERT_EQ(game.party().size(), 3U);
    game.set_god_mode(true);  // Which doesn't change cooldowns.
    for (std::size_t character = 0; character < 3; ++character) {
        EXPECT_EQ(game.active_character(), character);
        const int before = game.monsters()[0].hp;
        EXPECT_EQ(game.activate(), Activation::kStruck);
        const int damage = before - game.monsters()[0].hp;
        EXPECT_GE(damage, kSwordStats.min_damage);
        EXPECT_LE(damage, kSwordStats.max_damage);
        EXPECT_FLOAT_EQ(game.party()[character].cooldown, kSwordStats.cooldown);
    }
    EXPECT_FLOAT_EQ(game.monsters()[0].hit_flash, kMonsterHitFlash);
    EXPECT_EQ(game.take_strikes(), 3);
    EXPECT_EQ(game.take_strikes(), 0);
    EXPECT_EQ(game.take_monster_hurts(), std::vector<std::size_t>(3, 0));
    // No one can act.
    const int hp = game.monsters()[0].hp;
    EXPECT_EQ(game.activate(), Activation::kNotReady);
    EXPECT_EQ(game.monsters()[0].hp, hp);
    EXPECT_EQ(game.take_strikes(), 0);
    game.update({}, kSwordStats.cooldown);
    EXPECT_EQ(game.activate(), Activation::kStruck);
}

TEST(GameStrikeTest, TheKeyAndBothKindsOfClicksStrike) {
    for (const PlayerInput& input : {PlayerInput{.activate = true}, PlayerInput{.click = glm::vec3(1.0f, 0.0f, 0.0f)},
                                     PlayerInput{.center_click = true}}) {
        Game game = game_with_swords({1.5f, 0.0f, 0.0f});
        game.update(input, kFrame);
        EXPECT_EQ(game.take_strikes(), 1);
        // Holding the key doesn't strike again.
        game.update({.activate = input.activate}, kFrame);
        EXPECT_EQ(game.take_strikes(), 0);
    }
}

TEST(GameStrikeTest, AClickStrikesInItsDirection) {
    // A monster 60 degrees to the left, which a click there points at, but not the center of the view.
    Game game = game_with_swords(on_floor(1.5f, 60.0f));
    EXPECT_EQ(game.activate(), Activation::kNothing);
    EXPECT_FALSE(game.pointed_monster().has_value());
    const glm::vec3 left = glm::normalize(on_floor(1.0f, 60.0f));
    EXPECT_EQ(game.pointed_monster(left), std::optional<std::size_t>(0));
    EXPECT_EQ(game.activate(left), Activation::kStruck);
    // And a click away from the monster in the center doesn't.
    Game other = game_with_swords({1.5f, 0.0f, 0.0f});
    EXPECT_EQ(other.activate(left), Activation::kNothing);
    EXPECT_EQ(other.take_strikes(), 0);
}

/// config_with_swords() with monsters whose pictures are all a strip, as high as their bodies and a quarter as wide.
GameConfig config_with_narrow_monsters() {
    GameConfig config = config_with_swords();
    config.monster_shapes.fill(
        {.sprites = placeholder_monster_sprites(4), .width = 1, .height = 4, .pictures = {{true, true, true, true}}});
    return config;
}

TEST(GameStrikeTest, UnlikeBurningHandsAStrikeMustPointAtTheMonsterAsItIsDrawn) {
    // The strip is 0.43 m wide, so 1.5 m away, it ends 8 degrees beside the middle, and the body 15 degrees.
    for (const float degrees : {-7.0f, 0.0f, 7.0f}) {
        const Game game(config_with_narrow_monsters(), open_level(on_floor(1.5f, degrees)));
        EXPECT_EQ(game.pointed_monster(), std::optional<std::size_t>(0)) << degrees;
    }
    for (const float degrees : {-12.0f, 10.0f, 25.0f}) {
        Game game(config_with_narrow_monsters(), open_level(on_floor(1.5f, degrees)));
        EXPECT_TRUE(game.touched_monster().has_value()) << degrees;
        EXPECT_FALSE(game.pointed_monster().has_value()) << degrees;
        EXPECT_EQ(game.activate(), Activation::kNothing) << degrees;
    }
    // Over its head.
    Game over(config_with_narrow_monsters(), open_level({1.5f, 0.0f, 0.0f}));
    look(over, 0.25f);
    EXPECT_TRUE(over.touched_monster().has_value());
    EXPECT_FALSE(over.pointed_monster().has_value());
}

TEST(GameStrikeTest, TheNearestMonsterPointedAtIsStruckAlsoPastOneBesideTheView) {
    Level level = open_level({1.9f, 0.0f, 0.0f});
    level.monsters.push_back({.position = on_floor(1.1f, 30.0f)});
    const Game past(config_with_narrow_monsters(), level);
    EXPECT_EQ(past.touched_monster(), std::optional<std::size_t>(1));
    EXPECT_EQ(past.pointed_monster(), std::optional<std::size_t>(0));
    // With pictures as wide as they are high, the nearer one covers the other.
    const Game covered(config_with_swords(), level);
    EXPECT_EQ(covered.pointed_monster(), std::optional<std::size_t>(1));
}

TEST(GameStrikeTest, AMonsterOutOfTouchOrBehindAWallIsntStruck) {
    Game far = game_with_swords({3.0f, 0.0f, 0.0f});
    EXPECT_EQ(far.activate(), Activation::kNothing);
    Level level = open_level({1.5f, 0.0f, 0.0f});
    level.world.add_obstacle({.base_center = {0.8f, 0.0f, 0.0f}, .half_size = {0.05f, 3.0f}, .height = 3.0f});
    Game walled(config_with_swords(), std::move(level));
    EXPECT_EQ(walled.activate(), Activation::kNothing);
    EXPECT_TRUE(walled.party()[0].ready());
    EXPECT_EQ(walled.active_character(), 0U);
}

TEST(GameStrikeTest, StrikesUntilTheMonsterDiesAndTheNextLevelDropsThem) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    int strikes = 0;
    while (game.monsters()[0].alive() && strikes < 100) {
        ASSERT_EQ(game.activate(), Activation::kStruck);
        ++strikes;
        game.update({}, kSwordStats.cooldown);
    }
    const int max_hp = MonsterConfig{}.stats(MonsterType::kSkeleton).max_hp;
    EXPECT_GE(strikes * kSwordStats.max_damage, max_hp);
    EXPECT_LE((strikes - 1) * kSwordStats.min_damage, max_hp);
    EXPECT_EQ(game.activate(), Activation::kNothing);
    game.next_level();
    EXPECT_EQ(game.take_strikes(), 0);
}

/// Takes the weapon of character `index` off.
void take_off_weapon(Game& game, std::size_t index) {
    Inventory& items = game.character_inventory(index);
    items.set_equipped(*equipped_in(items, game.items(), EquipmentSlot::kWeapon), false);
}

TEST(GameStrikeTest, AStrikeTakesStaminaFromTheCharacterWhoStrikes) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    take_off_weapon(game, 1);
    ASSERT_TRUE(
        equip_in_free_slot(game.character_inventory(1), 1, game.items(), 50000));  // The axe, whose cooldown is 3.5 s.
    ASSERT_EQ(game.activate(), Activation::kStruck);
    ASSERT_EQ(game.activate(), Activation::kStruck);
    EXPECT_FLOAT_EQ(game.party()[0].stamina, 98.75f);
    EXPECT_FLOAT_EQ(game.party()[1].stamina, 95.625f);
    EXPECT_FLOAT_EQ(game.party()[2].stamina, 100.0f);
    EXPECT_TRUE(game.messages().empty());
}

TEST(GameStrikeTest, ATiredCharacterCantStrikeAndAMessageSaysSo) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    const int hp = game.monsters()[0].hp;
    game.set_stamina(0, 1.2f);
    EXPECT_EQ(game.activate(), Activation::kTooTired);
    EXPECT_EQ(game.activate(), Activation::kTooTired);
    EXPECT_EQ(game.monsters()[0].hp, hp);
    EXPECT_EQ(game.take_strikes(), 0);
    EXPECT_FLOAT_EQ(game.party()[0].stamina, 1.2f);
    EXPECT_TRUE(game.party()[0].ready());
    EXPECT_EQ(game.active_character(), 0U);
    ASSERT_EQ(game.messages().size(), 1U);
    EXPECT_EQ(game.messages()[0].text, game.party()[0].name + " is too tired to strike: needs 1.25 stamina");
    // Another character still can, and so can the tired one in god mode, at no cost.
    ASSERT_TRUE(game.select_character(1));
    EXPECT_EQ(game.activate(), Activation::kStruck);
    ASSERT_TRUE(game.select_character(0));
    game.set_god_mode(true);
    EXPECT_EQ(game.activate(), Activation::kStruck);
    EXPECT_FLOAT_EQ(game.party()[0].stamina, 1.2f);
    // Exactly enough is enough.
    game.set_god_mode(false);
    game.set_stamina(2, 1.25f);
    ASSERT_TRUE(game.select_character(2));
    EXPECT_EQ(game.activate(), Activation::kStruck);
    EXPECT_EQ(game.party()[2].stamina, 0.0f);
}

TEST(GameStrikeTest, TheMessageOfATiredCharacterGoesWhenTheyDie) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    game.set_stamina(0, 0.0f);
    ASSERT_EQ(game.activate(), Activation::kTooTired);
    game.set_hp(0, 0);
    ASSERT_EQ(game.messages().size(), 1U);
    EXPECT_EQ(game.messages()[0].key, (MessageKey{.kind = MessageKind::kCharacterDied, .character = 0}));
}

TEST(GameStrikeTest, AMessageSaysThatACharacterHasNoWeaponUntilOneIsEquipped) {
    Game game = game_with_swords({1.5f, 0.0f, 0.0f});
    // It replaces the message that the character is too tired to strike with the weapon.
    game.set_stamina(0, 0.0f);
    ASSERT_EQ(game.activate(), Activation::kTooTired);
    take_off_weapon(game, 0);
    EXPECT_EQ(game.activate(), Activation::kNoWeapon);
    EXPECT_EQ(game.activate(), Activation::kNoWeapon);
    EXPECT_EQ(game.take_strikes(), 0);
    EXPECT_EQ(game.active_character(), 0U);
    game.update({}, 0.1f);
    ASSERT_EQ(game.messages().size(), 1U);
    EXPECT_EQ(game.messages()[0].text, game.party()[0].name + " has no weapon equipped and cannot strike");
    // Each character has a message of their own.
    take_off_weapon(game, 1);
    ASSERT_TRUE(game.select_character(1));
    EXPECT_EQ(game.activate(), Activation::kNoWeapon);
    EXPECT_EQ(game.messages().size(), 2U);
    ASSERT_TRUE(equip_in_free_slot(game.character_inventory(0), 0, game.items(), 50000));
    game.update({}, 0.1f);
    ASSERT_EQ(game.messages().size(), 1U);
    EXPECT_EQ(game.messages()[0].key, (MessageKey{.kind = MessageKind::kNoWeapon, .character = 1}));
    // The death of the character replaces it.
    game.set_hp(1, 0);
    ASSERT_EQ(game.messages().size(), 1U);
    EXPECT_EQ(game.messages()[0].key, (MessageKey{.kind = MessageKind::kCharacterDied, .character = 1}));
}

TEST(GameStrikeTest, WithoutAMonsterThereIsNoMessageAboutTheMissingWeapon) {
    Game game = game_with_swords({3.0f, 0.0f, 0.0f});  // Out of reach.
    take_off_weapon(game, 0);
    EXPECT_EQ(game.activate(), Activation::kNothing);
    EXPECT_TRUE(game.messages().empty());
}

/// What a press at the axis of a monster `monster` metres ahead, `height` metres above the floor, does with a bag of a
/// sword `bag` metres ahead.
Activation activate_near_bag(float monster, float bag, float height) {
    const GameConfig config = config_with_swords();
    Level level = open_level({monster, 0.0f, 0.0f});
    level.player_start = {bag - config.item_piles.drop_distance, 0.0f, 0.0f};
    Game game(config, std::move(level));
    game.pile_inventory(game.drop_pile().value()).add(kSword);
    game.teleport({0.0f, 0.0f, 0.0f});
    return game.activate(glm::normalize(glm::vec3(monster, 0.0f, height) - game.player().eye_position()));
}

TEST(GameStrikeTest, ABagHidesAMonsterOnlyWhereItIsDrawnInFrontAndWithinReach) {
    // The bag of a sword is 0.3 m large, and its box begins 0.15 m before it.
    EXPECT_EQ(activate_near_bag(1.5f, 1.4f, 0.1f), Activation::kPile);
    EXPECT_EQ(activate_near_bag(1.5f, 1.4f, 0.8f), Activation::kStruck);
    // Behind the monster, also closer than the box reaches.
    EXPECT_EQ(activate_near_bag(1.5f, 1.6f, 0.1f), Activation::kStruck);
    EXPECT_EQ(activate_near_bag(1.5f, 1.55f, 0.1f), Activation::kStruck);
    // In front, but too far away to be opened.
    EXPECT_EQ(activate_near_bag(2.35f, 2.25f, 0.1f), Activation::kStruck);
}

/// A game with swords in make_door_level(), with a narrow monster, see config_with_narrow_monsters(), in front of the
/// closed door, and a player 1 m from it who looks `degrees` to the right of it, at the door.
Game game_with_monster_before_door(float degrees) {
    Level level = make_door_level();
    level.monsters = {{.position = {0.0f, -0.7f, 0.0f}}};
    Game game(config_with_narrow_monsters(), std::move(level));
    game.set_monster_ai(false);
    game.teleport({0.0f, -1.7f, 0.0f}, (90.0f - degrees) * std::numbers::pi_v<float> / 180.0f);
    return game;
}

TEST(GameStrikeTest, ADoorOpensBesideAMonsterButNotBehindIt) {
    Game game = game_with_monster_before_door(0.0f);
    for (int strike = 0; strike < 3; ++strike) {
        EXPECT_EQ(game.activate(), Activation::kStruck);
    }
    // Too early, which doesn't open the door either.
    EXPECT_EQ(game.activate(), Activation::kNotReady);
    EXPECT_FLOAT_EQ(game.doors()[0].target, 0.0f);
    // The missing weapon counts before the cooldown.
    take_off_weapon(game, game.active_character());
    EXPECT_EQ(game.activate(), Activation::kNoWeapon);
    EXPECT_FLOAT_EQ(game.doors()[0].target, 0.0f);

    Game beside = game_with_monster_before_door(20.0f);
    EXPECT_TRUE(beside.touched_monster().has_value());
    EXPECT_EQ(beside.activate(), Activation::kOpened);
    EXPECT_EQ(beside.take_strikes(), 0);

    Game unarmed = game_with_monster_before_door(0.0f);
    take_off_weapon(unarmed, 0);
    EXPECT_EQ(unarmed.activate(), Activation::kNoWeapon);
    unarmed.set_god_mode(true);
    EXPECT_EQ(unarmed.activate(), Activation::kNoWeapon);
    EXPECT_FLOAT_EQ(unarmed.doors()[0].target, 0.0f);
    EXPECT_EQ(unarmed.take_strikes(), 0);
    EXPECT_TRUE(unarmed.party()[0].ready());
}

TEST(GameStrikeTest, ALoadedCooldownIsCutToTheLongestOfAnAction) {
    Game game(config_with_swords(), 1, LayoutKind::kDebug);
    SavedGame save = game.progress_save();
    save.progress->party[0].cooldown = 2.5f;
    save.progress->party[1].cooldown = 9.0f;
    game.load(save);
    // That of the axe, 3.5 s, is longer than that of a spell.
    EXPECT_FLOAT_EQ(game.party()[0].cooldown, 2.5f);
    EXPECT_FLOAT_EQ(game.party()[1].cooldown, 3.5f);
}

TEST(GameMonstersTest, AClosedDoorHidesThePlayerFromAMonster) {
    // Behind the door, beyond hearing, in sight once the door opens.
    Level level = make_door_level();
    level.monsters = {{.position = {0.0f, 6.0f, 0.0f}}};
    GameConfig config;
    config.monsters.hear_distance = 2.0f;
    Game game(config, std::move(level));
    game.update({}, 0.5f);
    EXPECT_FALSE(game.monsters()[0].awake);
    ASSERT_TRUE(game.set_door_open(0, true));
    game.update({}, Door::kMoveTime / 2.0f);
    EXPECT_FALSE(game.monsters()[0].awake);
    game.update({}, Door::kMoveTime);
    game.update({}, kMonsterSenseInterval);
    EXPECT_TRUE(game.monsters()[0].awake);
}

TEST(GameMonstersTest, AddedMonstersAreSavedAndLoaded) {
    // A level without monsters builds its mesh for the first one.
    Game game(GameConfig{}, 1, LayoutKind::kDebug);
    ASSERT_EQ(game.nav_mesh(), nullptr);
    const glm::vec3 start = game.player().position();
    EXPECT_FALSE(game.spawn_monster(MonsterType::kSkeleton, start + glm::vec3(0.0f, 0.0f, 50.0f), false).has_value());
    const std::optional<std::size_t> first =
        game.spawn_monster(MonsterType::kSkeleton, start + glm::vec3(10.0f, 0.0f, 0.0f), false);
    ASSERT_EQ(first, std::optional<std::size_t>(0));
    ASSERT_NE(game.nav_mesh(), nullptr);
    EXPECT_EQ(game.spawn_monster(MonsterType::kZombie, start + glm::vec3(-10.0f, 0.0f, 0.0f), true),
              std::optional<std::size_t>(1));
    EXPECT_EQ(game.monsters()[0].type, MonsterType::kSkeleton);
    EXPECT_EQ(game.monsters()[1].type, MonsterType::kZombie);
    EXPECT_EQ(game.monsters()[1].hp, MonsterConfig{}.stats(MonsterType::kZombie).max_hp);
    // It faces the player.
    const glm::vec2 to_player = glm::vec2(start) - glm::vec2(game.monsters()[0].position);
    EXPECT_NEAR(game.monsters()[0].facing, std::atan2(to_player.y, to_player.x), 1e-4f);
    EXPECT_FALSE(game.monsters()[0].awake);
    EXPECT_TRUE(game.monsters()[1].awake);

    const SavedGame save = game.progress_save();
    EXPECT_TRUE(save.progress->monsters.empty());
    ASSERT_EQ(save.progress->added_monsters.size(), 2U);
    EXPECT_FALSE(save.progress->added_monsters[0].awake);
    EXPECT_TRUE(save.progress->added_monsters[1].awake);
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);
    Game loaded(GameConfig{}, 2, LayoutKind::kDebug);
    loaded.load(save);
    ASSERT_EQ(loaded.monsters().size(), 2U);
    for (std::size_t i = 0; i < 2; ++i) {
        EXPECT_LT(glm::distance(loaded.monsters()[i].position, game.monsters()[i].position), 0.01f);
        EXPECT_EQ(loaded.monsters()[i].facing, game.monsters()[i].facing);
        EXPECT_EQ(loaded.monsters()[i].awake, game.monsters()[i].awake);
        EXPECT_EQ(loaded.monsters()[i].type, game.monsters()[i].type);
        EXPECT_EQ(loaded.monsters()[i].max_hp, game.monsters()[i].max_hp);
    }
}

TEST(GameMonstersTest, MonstersOfASaveHaveTheirSavedTypes) {
    // A skeleton and a zombie of the level, and an added zombie.
    Game game(config_with_monsters(1, 1), 1, LayoutKind::kDebug);
    ASSERT_EQ(game.monsters().size(), 2U);
    ASSERT_EQ(game.monsters()[1].type, MonsterType::kZombie);
    ASSERT_TRUE(game.spawn_monster(MonsterType::kZombie, game.player().position() + glm::vec3(3.0f, 0.0f, 0.0f), false)
                    .has_value());
    SavedGame save = game.progress_save();
    ASSERT_EQ(save.progress->monsters.size(), 2U);
    ASSERT_EQ(save.progress->added_monsters.size(), 1U);
    EXPECT_EQ(save.progress->monsters[1].type, MonsterType::kZombie);
    EXPECT_EQ(save.progress->added_monsters[0].type, MonsterType::kZombie);
    // The type of the save wins over that of the spawn.
    save.progress->monsters[0].type = MonsterType::kZombie;
    Game loaded(config_with_monsters(1, 1), 1, LayoutKind::kDebug);
    loaded.load(save);
    ASSERT_EQ(loaded.monsters().size(), 3U);
    EXPECT_EQ(loaded.monsters()[0].type, MonsterType::kZombie);
    EXPECT_EQ(loaded.monsters()[0].max_hp, MonsterConfig{}.stats(MonsterType::kZombie).max_hp);
    EXPECT_EQ(loaded.monsters()[0].height, MonsterConfig{}.stats(MonsterType::kZombie).height);
    EXPECT_EQ(loaded.monsters()[1].type, MonsterType::kZombie);
    EXPECT_EQ(loaded.monsters()[2].type, MonsterType::kZombie);
}

TEST(GameMonstersTest, LoadingKeepsTheDeadAddedMonstersAndAsManyLivingOnesAsTheCrowdHasRoomFor) {
    Game game(GameConfig{}, 1, LayoutKind::kDebug);
    SavedGame save = game.progress_save();
    for (std::size_t i = 0; i < kMaxAddedMonsters + 2; ++i) {
        const float x = -17.0f + static_cast<float>(i);
        save.progress->added_monsters.push_back({.position = {x, 18.0f, 0.0f}, .hp = 50});
    }
    save.progress->added_monsters.push_back({.position = {0.0f, -18.0f, 0.0f}, .hp = 0});
    testing::internal::CaptureStderr();
    game.load(save);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("The save has 2 living added monsters more than the level has room for"), std::string::npos)
        << log;
    ASSERT_EQ(game.monsters().size(), kMaxAddedMonsters + 1);
    EXPECT_EQ(game.monsters()[0].hp, 50);
    EXPECT_FALSE(game.monsters().back().alive());
}

TEST(GameMonstersTest, AddedMonstersComeAfterThoseOfTheLevel) {
    Game game(config_with_monsters(2), 1, LayoutKind::kDebug);
    const std::optional<std::size_t> added =
        game.spawn_monster(MonsterType::kSkeleton, game.player().position() + glm::vec3(0.0f, -3.0f, 0.0f), false);
    ASSERT_EQ(added, std::optional<std::size_t>(2));
    game.update({}, kFrame);
    SavedGame save = game.progress_save();
    ASSERT_EQ(save.progress->monsters.size(), 2U);
    ASSERT_EQ(save.progress->added_monsters.size(), 1U);
    save.progress->added_monsters[0].hp = 25;
    game.load(save);
    ASSERT_EQ(game.monsters().size(), 3U);
    EXPECT_EQ(game.monsters()[2].hp, 25);
}

}  // namespace
}  // namespace manifold
