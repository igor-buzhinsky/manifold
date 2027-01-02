#include "physics/raycast.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "door_level.hpp"
#include "level/level.hpp"
#include "util/random.hpp"
#include "world/chest.hpp"
#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/obstacle.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

// A 2 x 2 x 2 m block with its bottom at z = 1, centered on (5, 0).
constexpr Obstacle kBlock{.base_center = {5.0f, 0.0f, 1.0f}, .half_size = {1.0f, 1.0f}, .height = 2.0f};

TEST(RaycastTest, HitsTheNearFaceOfABlock) {
    const std::optional<float> hit =
        cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = {1.0f, 0.0f, 0.0f}}, kBlock, 10.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_FLOAT_EQ(*hit, 4.0f);
}

TEST(RaycastTest, MissesBesideAboveAndBeyondReach) {
    const glm::vec3 ahead{1.0f, 0.0f, 0.0f};
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 1.5f, 2.0f}, .direction = ahead}, kBlock, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 3.5f}, .direction = ahead}, kBlock, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = -ahead}, kBlock, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = ahead}, kBlock, 3.9f));
}

TEST(RaycastTest, StartsInsideAtDistanceZero) {
    const std::optional<float> hit =
        cast_ray({.origin = {5.0f, 0.5f, 2.0f}, .direction = {0.0f, 1.0f, 0.0f}}, kBlock, 1.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_FLOAT_EQ(*hit, 0.0f);
}

// An upright cylinder of radius 0.5 m and 2 m high, standing on (5, 0, 1).
constexpr VerticalCylinder kCylinder{.base = {5.0f, 0.0f, 1.0f}, .radius = 0.5f, .height = 2.0f};

TEST(RaycastTest, HitsTheRoundSideOfACylinder) {
    const glm::vec3 ahead{1.0f, 0.0f, 0.0f};
    const std::optional<float> hit = cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = ahead}, kCylinder, 10.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_FLOAT_EQ(*hit, 4.5f);
    // Off its axis by 0.3 m, the side is sqrt(0.5^2 - 0.3^2) = 0.4 m before it.
    const std::optional<float> aside = cast_ray({.origin = {0.0f, 0.3f, 2.0f}, .direction = ahead}, kCylinder, 10.0f);
    ASSERT_TRUE(aside.has_value());
    EXPECT_NEAR(*aside, 4.6f, 1e-5f);
}

TEST(RaycastTest, HitsTheTopAndBottomOfACylinder) {
    const std::optional<float> down =
        cast_ray({.origin = {5.2f, 0.0f, 4.0f}, .direction = {0.0f, 0.0f, -1.0f}}, kCylinder, 10.0f);
    ASSERT_TRUE(down.has_value());
    EXPECT_FLOAT_EQ(*down, 1.0f);
    const std::optional<float> up =
        cast_ray({.origin = {5.0f, 0.2f, 0.0f}, .direction = {0.0f, 0.0f, 1.0f}}, kCylinder, 10.0f);
    ASSERT_TRUE(up.has_value());
    EXPECT_FLOAT_EQ(*up, 1.0f);
    // Down at 45 degrees onto the top, which it meets 0.5 m before the axis.
    const float diagonal = std::numbers::sqrt2_v<float> / 2.0f;
    const std::optional<float> slanted =
        cast_ray({.origin = {3.5f, 0.0f, 4.0f}, .direction = {diagonal, 0.0f, -diagonal}}, kCylinder, 10.0f);
    ASSERT_TRUE(slanted.has_value());
    EXPECT_NEAR(*slanted, std::numbers::sqrt2_v<float>, 1e-5f);
}

TEST(RaycastTest, MissesACylinderBesideAboveBehindAndBeyondReach) {
    const glm::vec3 ahead{1.0f, 0.0f, 0.0f};
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.6f, 2.0f}, .direction = ahead}, kCylinder, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 3.5f}, .direction = ahead}, kCylinder, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 0.5f}, .direction = ahead}, kCylinder, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = -ahead}, kCylinder, 10.0f));
    EXPECT_FALSE(cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = ahead}, kCylinder, 4.4f));
    EXPECT_FALSE(cast_ray({.origin = {5.6f, 0.0f, 0.0f}, .direction = {0.0f, 0.0f, 1.0f}}, kCylinder, 10.0f));
}

TEST(RaycastTest, StartsInsideACylinderAtDistanceZero) {
    const std::optional<float> hit =
        cast_ray({.origin = {5.1f, 0.0f, 2.0f}, .direction = {0.0f, 1.0f, 0.0f}}, kCylinder, 1.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_FLOAT_EQ(*hit, 0.0f);
}

TEST(RaycastTest, HitsTopFromAboveAndRotatedBlocks) {
    const std::optional<float> top =
        cast_ray({.origin = {5.0f, 0.0f, 10.0f}, .direction = {0.0f, 0.0f, -1.0f}}, kBlock, 10.0f);
    ASSERT_TRUE(top.has_value());
    EXPECT_FLOAT_EQ(*top, 7.0f);

    // Turned by 45 degrees, the corner of the block points at the origin, sqrt(2) closer than its center.
    Obstacle turned = kBlock;
    turned.yaw = std::numbers::pi_v<float> / 4.0f;
    const std::optional<float> corner =
        cast_ray({.origin = {0.0f, 0.0f, 2.0f}, .direction = {1.0f, 0.0f, 0.0f}}, turned, 10.0f);
    ASSERT_TRUE(corner.has_value());
    EXPECT_NEAR(*corner, 5.0f - std::sqrt(2.0f), 1e-5f);
}

/// A ray from `origin` at eye height towards `target`, in the level of make_door_level().
Ray ray_towards(const glm::vec2& origin, const glm::vec2& target) {
    return {.origin = {origin, 1.5f}, .direction = glm::vec3(glm::normalize(target - origin), 0.0f)};
}

TEST(RaycastTest, FindsClosedDoorsAndFrames) {
    const Level level = make_door_level();
    const std::array<DoorState, 1> closed{};
    const std::optional<RayHit> door = cast_ray(level.world, closed, ray_towards({0.0f, -3.0f}, {0.0f, 0.0f}), 5.0f);
    ASSERT_TRUE(door.has_value());
    EXPECT_EQ(door->target, RayTarget::kDoor);
    EXPECT_EQ(door->door, 0U);
    EXPECT_FLOAT_EQ(door->distance, 3.0f - (Door::kThickness / 2.0f));

    // Frames are obstacles of the world too, but count as frames.
    const std::optional<RayHit> frame = cast_ray(level.world, closed, ray_towards({0.9f, -3.0f}, {0.9f, 0.0f}), 5.0f);
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->target, RayTarget::kDoorFrame);
    EXPECT_FLOAT_EQ(frame->distance, 3.0f - (Door::kFrameDepth / 2.0f));

    const std::optional<RayHit> wall = cast_ray(level.world, closed, ray_towards({2.0f, -3.0f}, {2.0f, 0.0f}), 5.0f);
    ASSERT_TRUE(wall.has_value());
    EXPECT_EQ(wall->target, RayTarget::kWorld);
}

TEST(RaycastTest, PassableDoorsLetRaysThroughAndMissingStatesCountAsClosed) {
    const Level level = make_door_level();
    const std::array<DoorState, 1> open{DoorState{.openness = 1.0f, .target = 1.0f}};
    const Ray through = ray_towards({0.0f, -3.0f}, {0.0f, 0.0f});
    EXPECT_FALSE(cast_ray(level.world, open, through, 5.0f).has_value());
    const std::optional<RayHit> hit = cast_ray(level.world, std::span<const DoorState>(), through, 5.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->target, RayTarget::kDoor);
}

TEST(RaycastTest, NearerObstaclesHideDoors) {
    Level level = make_door_level();
    level.world.add_obstacle({.base_center = {0.0f, -1.5f, 0.0f}, .half_size = {0.2f, 0.2f}, .height = 3.0f});
    const std::array<DoorState, 1> closed{};
    const std::optional<RayHit> hit = cast_ray(level.world, closed, ray_towards({0.0f, -3.0f}, {0.0f, 0.0f}), 5.0f);
    ASSERT_TRUE(hit.has_value());
    EXPECT_EQ(hit->target, RayTarget::kWorld);
    EXPECT_FLOAT_EQ(hit->distance, 1.3f);
}

TEST(RaycastTest, FindsChestsByTheirBodiesAndLidsAndTheNearestHidesTheOthers) {
    Level level = make_door_level();
    // A chest in front of the door, its front towards -y.
    level.world.add_chest({.base_center = {0.0f, -1.0f, 0.0f}, .yaw = -std::numbers::pi_v<float> / 2.0f});
    const std::array<DoorState, 1> closed{};
    const glm::vec3 along_y{0.0f, 1.0f, 0.0f};
    const std::optional<RayHit> body =
        cast_ray(level.world, closed, {.origin = {0.0f, -3.0f, 0.1f}, .direction = along_y}, 5.0f);
    ASSERT_TRUE(body.has_value());
    EXPECT_EQ(body->target, RayTarget::kChest);
    EXPECT_EQ(body->chest, 0U);
    EXPECT_FLOAT_EQ(body->distance, 2.0f - (Chest::kDepth / 2.0f));
    // The lid reaches out over the body.
    const std::optional<RayHit> lid =
        cast_ray(level.world, closed, {.origin = {0.0f, -3.0f, Chest::kHeight - 0.01f}, .direction = along_y}, 5.0f);
    ASSERT_TRUE(lid.has_value());
    EXPECT_EQ(lid->target, RayTarget::kChest);
    EXPECT_FLOAT_EQ(lid->distance, 2.0f - (Chest::kDepth / 2.0f) - Chest::kLidOverhang);
    // Above the chest, the door is hit.
    const std::optional<RayHit> above =
        cast_ray(level.world, closed, {.origin = {0.0f, -3.0f, 1.0f}, .direction = along_y}, 5.0f);
    ASSERT_TRUE(above.has_value());
    EXPECT_EQ(above->target, RayTarget::kDoor);
    // A block in front of the chest hides it.
    level.world.add_obstacle({.base_center = {0.0f, -2.0f, 0.0f}, .half_size = {0.1f, 0.1f}, .height = 0.2f});
    const std::optional<RayHit> hidden =
        cast_ray(level.world, closed, {.origin = {0.0f, -3.0f, 0.1f}, .direction = along_y}, 5.0f);
    ASSERT_TRUE(hidden.has_value());
    EXPECT_EQ(hidden->target, RayTarget::kWorld);
    // Beyond reach, it isn't hit.
    EXPECT_FALSE(cast_ray(level.world, closed, {.origin = {0.0f, -3.0f, 0.3f}, .direction = along_y}, 1.0f));
}

/// The first hit of a ray, found by testing all obstacles, doors and chests of a world: cast_ray() as it was before the
/// grid.
std::optional<RayHit> cast_ray_testing_all(const World& world, std::span<const DoorState> doors, const Ray& ray,
                                           float max_distance) {
    constexpr float kTieTolerance = 1e-4f;  // As in raycast.cpp.
    std::optional<RayHit> nearest;
    const auto keep_nearest = [&nearest](const RayHit& hit) {
        if (!nearest || hit.distance < nearest->distance) {
            nearest = hit;
        }
    };
    for (std::size_t i = 0; i < world.doors().size(); ++i) {
        const Door& door = world.doors()[i];
        if (i >= doors.size() || !doors[i].passable()) {
            if (const std::optional<float> distance = cast_ray(ray, door.blocker(), max_distance)) {
                keep_nearest({.distance = *distance, .target = RayTarget::kDoor, .door = i});
            }
        }
        for (const DoorSide side : {DoorSide::kNegative, DoorSide::kPositive}) {
            if (const std::optional<float> distance = cast_ray(ray, door.frame(side), max_distance)) {
                keep_nearest({.distance = *distance, .target = RayTarget::kDoorFrame, .door = i});
            }
        }
    }
    const auto keep_chest = [&](std::size_t chest, const Obstacle& part) {
        if (const std::optional<float> distance = cast_ray(ray, part, max_distance)) {
            keep_nearest({.distance = *distance, .target = RayTarget::kChest, .chest = chest});
        }
    };
    for (std::size_t i = 0; i < world.chests().size(); ++i) {
        keep_chest(i, world.chests()[i].body());
        keep_chest(i, world.chests()[i].lid());
    }
    for (const Obstacle& obstacle : world.obstacles()) {
        const float limit = nearest ? nearest->distance - kTieTolerance : max_distance;
        if (const std::optional<float> distance = cast_ray(ray, obstacle, limit)) {
            nearest = RayHit{.distance = *distance, .target = RayTarget::kWorld};
        }
    }
    return nearest;
}

/// A random unit direction. Some are exactly along x, y or z, some horizontal, the others anywhere.
glm::vec3 random_direction(Rng& random) {
    static constexpr std::array<glm::vec3, 6> kAxes{glm::vec3(1, 0, 0),  glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0),
                                                    glm::vec3(0, -1, 0), glm::vec3(0, 0, 1),  glm::vec3(0, 0, -1)};
    const auto coordinate = [&random] { return random_float(random, -1.0f, 1.0f); };
    const int chosen = random_int(random, 0, 9);
    if (chosen < 3) {
        return kAxes.at(random_index(random, kAxes.size()));
    }
    const glm::vec3 direction{coordinate(), coordinate(), chosen < 5 ? 0.0f : coordinate() / 2.0f};
    return glm::normalize(direction);
}

TEST(RaycastTest, FindsTheSameHitsAsTestingEverything) {
    // Random rotated blocks and doors, partly outside the bounds, some doors open, and random rays, some exactly along
    // an axis, some unlimited.
    World world({.x_min = -20.0f, .x_max = 20.0f, .y_min = -20.0f, .y_max = 20.0f, .height = 3.0f});
    Rng random(11);
    const auto position = [&random] { return random_float(random, -24.0f, 24.0f); };
    const auto size = [&random] { return random_float(random, 0.05f, 1.0f); };
    const auto angle = [&random] { return random_float(random, 0.0f, 2.0f * std::numbers::pi_v<float>); };
    const auto height = [&random] { return random_float(random, 0.0f, 3.0f); };
    std::vector<DoorState> doors;
    for (int i = 0; i < 150; ++i) {
        world.add_obstacle({.base_center = {position(), position(), 0.0f},
                            .half_size = {size(), size()},
                            .height = height(),
                            .yaw = angle()});
        world.add_door({.base_center = {position(), position(), 0.0f},
                        .width = 2.0f * size(),
                        .height = 2.5f,
                        .yaw = angle(),
                        .sounds = {}});
        // The last doors have no state, so they count as closed.
        if (i < 140) {
            doors.push_back(i % 3 == 0 ? DoorState{.openness = 1.0f, .target = 1.0f} : DoorState{});
        }
    }
    for (int i = 0; i < 100; ++i) {
        world.add_chest({.base_center = {position(), position(), 0.0f}, .yaw = angle()});
    }

    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    int hits = 0;
    int door_hits = 0;
    int chest_hits = 0;
    for (int i = 0; i < 3000; ++i) {
        const Ray ray{.origin = {position(), position(), height()}, .direction = random_direction(random)};
        const float max_distance = (i % 7 == 0) ? kInfinity : 2.0f * height();
        const std::optional<RayHit> hit = cast_ray(world, doors, ray, max_distance);
        const std::optional<RayHit> expected = cast_ray_testing_all(world, doors, ray, max_distance);
        ASSERT_EQ(hit.has_value(), expected.has_value()) << "ray " << i;
        if (hit) {
            ++hits;
            door_hits += hit->target == RayTarget::kDoor || hit->target == RayTarget::kDoorFrame ? 1 : 0;
            chest_hits += hit->target == RayTarget::kChest ? 1 : 0;
            EXPECT_EQ(hit->distance, expected->distance) << "ray " << i;
            EXPECT_EQ(hit->target, expected->target) << "ray " << i;
            EXPECT_EQ(hit->door, expected->door) << "ray " << i;
            EXPECT_EQ(hit->chest, expected->chest) << "ray " << i;
        }
    }
    EXPECT_GT(hits, 500);
    EXPECT_GT(chest_hits, 10);
    EXPECT_GT(door_hits, 100);
}

TEST(RaycastTest, AMonsterIsHitOnlyAtThePixelsThatShowIt) {
    // A picture of 3 x 2 pixels, each 0.5 m large, for a body 1 m high: the top left, top middle and bottom right ones
    // show the monster.
    const MonsterShape shape{.sprites = placeholder_monster_sprites(2),
                             .width = 3,
                             .height = 2,
                             .pictures = {{true, true, false, false, false, true}}};
    const Monster monster{.position = {4.0f, 0.0f, 1.0f}, .height = 1.0f, .hp = 1, .max_hp = 1};
    // The viewer looks along +x, so the left of the picture is towards +y.
    const glm::vec3 eyes{0.0f, 0.0f, 1.5f};
    const auto hit = [&](float y, float z, float max_distance = 10.0f) {
        return cast_ray({.origin = eyes, .direction = glm::normalize(glm::vec3(4.0f, y, z) - eyes)}, monster, shape,
                        max_distance);
    };
    for (const auto& [y, z] : {std::pair(0.7f, 1.95f), std::pair(0.3f, 1.55f), std::pair(0.0f, 1.75f),
                               std::pair(-0.7f, 1.05f), std::pair(-0.3f, 1.45f)}) {
        const std::optional<float> distance = hit(y, z);
        ASSERT_TRUE(distance.has_value()) << y << " " << z;
        EXPECT_NEAR(*distance, glm::distance(eyes, glm::vec3(4.0f, y, z)), 1e-4f);
    }
    // Transparent pixels, and beyond each edge of the picture.
    for (const auto& [y, z] :
         {std::pair(-0.5f, 1.75f), std::pair(0.5f, 1.25f), std::pair(0.0f, 1.25f), std::pair(0.8f, 1.75f),
          std::pair(-0.8f, 1.25f), std::pair(0.0f, 2.05f), std::pair(-0.5f, 0.95f)}) {
        EXPECT_FALSE(hit(y, z).has_value()) << y << " " << z;
    }
    EXPECT_TRUE(hit(0.0f, 1.6f, 4.01f).has_value());
    EXPECT_FALSE(hit(0.0f, 1.6f, 3.99f).has_value());
    // Away from it, from right above it, and once it is gone.
    EXPECT_FALSE(cast_ray({.origin = eyes, .direction = {-1.0f, 0.0f, 0.0f}}, monster, shape, 10.0f).has_value());
    EXPECT_FALSE(
        cast_ray({.origin = {4.0f, 0.0f, 3.0f}, .direction = {0.0f, 0.0f, -1.0f}}, monster, shape, 10.0f).has_value());
    Monster dead = monster;
    dead.hp = 0;
    EXPECT_FALSE(cast_ray({.origin = eyes, .direction = {1.0f, 0.0f, 0.0f}}, dead, placeholder_monster_shape(), 10.0f)
                     .has_value());
}

TEST(RaycastTest, AMonsterTurnsToTheViewerFromEverySide) {
    // Its picture shows only its left half, as the viewer sees it.
    const MonsterShape shape{
        .sprites = placeholder_monster_sprites(1), .width = 2, .height = 1, .pictures = {{true, false}}};
    const Monster monster{.position = {1.0f, 2.0f, 0.0f}, .height = 1.7f, .hp = 1, .max_hp = 1};
    for (int i = 0; i < 12; ++i) {
        const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / 6.0f;
        const glm::vec3 ahead{std::cos(angle), std::sin(angle), 0.0f};
        const glm::vec3 left{-ahead.y, ahead.x, 0.0f};
        const glm::vec3 eyes = monster.position - (ahead * 2.0f) + glm::vec3(0.0f, 0.0f, 1.0f);
        const Ray to_left{.origin = eyes, .direction = glm::normalize((ahead * 2.0f) + left)};
        const Ray to_right{.origin = eyes, .direction = glm::normalize((ahead * 2.0f) - left)};
        EXPECT_TRUE(cast_ray(to_left, monster, shape, 5.0f).has_value()) << i;
        EXPECT_FALSE(cast_ray(to_right, monster, shape, 5.0f).has_value()) << i;
    }
}

TEST(RaycastTest, ABagIsHitWhereItsSquareIsDrawn) {
    const BagView bag{.bottom = {2.0f, 0.0f, 0.0f}, .size = 1.0f, .size_index = 0};
    // From its height, the square is upright at its bottom, rather than half its size before it as bag_box().
    const Ray level{.origin = {0.0f, 0.3f, 0.0f}, .direction = glm::normalize(glm::vec3(2.0f, -0.3f, 0.5f))};
    const std::optional<float> distance = cast_ray(level, bag, 5.0f);
    ASSERT_TRUE(distance.has_value());
    EXPECT_NEAR(*distance, glm::length(glm::vec3(2.0f, -0.3f, 0.5f)), 1e-4f);
    EXPECT_FALSE(cast_ray(level, bag, *distance - 0.01f).has_value());
    // From 45 degrees above or more, it leans back by 45 degrees, so its middle is at (2.35, 0, 0.35).
    const glm::vec3 eyes{0.0f, 0.0f, 2.0f};
    const auto hit = [&](const glm::vec3& point) {
        return cast_ray({.origin = eyes, .direction = glm::normalize(point - eyes)}, bag, 5.0f);
    };
    const glm::vec3 middle{2.35355f, 0.0f, 0.35355f};
    ASSERT_TRUE(hit(middle).has_value());
    EXPECT_NEAR(*hit(middle), glm::distance(eyes, middle), 1e-3f);
    EXPECT_TRUE(hit(middle + glm::vec3(0.34f, 0.48f, 0.34f)).has_value());
    EXPECT_FALSE(hit(middle + glm::vec3(0.0f, 0.52f, 0.0f)).has_value());
    EXPECT_FALSE(hit(middle + glm::vec3(0.37f, 0.0f, 0.37f)).has_value());
    EXPECT_FALSE(hit(middle - glm::vec3(0.37f, 0.0f, 0.37f)).has_value());
    EXPECT_FALSE(cast_ray({.origin = eyes, .direction = {-1.0f, 0.0f, 0.0f}}, bag, 5.0f).has_value());
}

}  // namespace
}  // namespace manifold
