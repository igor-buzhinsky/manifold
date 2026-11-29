#include "world/item_pile.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "items/inventory.hpp"
#include "physics/raycast.hpp"
#include "world/obstacle.hpp"

namespace manifold {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kRadius = 0.6f;
constexpr float kSameFloor = 0.5f;
/// The default settings, whose bags are 0.4 m from the centers of their piles, the smallest 0.3 m large.
const ItemPileConfig kConfig;

/// A pile with one item at `center`.
ItemPile pile_at(const glm::vec3& center) { return {.center = center, .items = Inventory({0})}; }

TEST(ItemPileTest, DropFarFromPilesMakesANewOne) {
    const ItemPiles piles{pile_at({0.0f, 0.0f, 0.0f})};
    // The circles of the two piles would just touch.
    EXPECT_FALSE(pile_for_drop(piles, {1.2f, 0.0f, 0.0f}, kRadius, kSameFloor).has_value());
    EXPECT_FALSE(pile_for_drop({}, {0.0f, 0.0f, 0.0f}, kRadius, kSameFloor).has_value());
}

TEST(ItemPileTest, DropJoinsThePileItOverlapsMost) {
    const ItemPiles piles{pile_at({0.0f, 0.0f, 0.0f}), pile_at({2.0f, 0.0f, 0.0f}), pile_at({1.0f, 1.0f, 0.0f})};
    EXPECT_EQ(pile_for_drop(piles, {1.1f, 0.0f, 0.0f}, kRadius, kSameFloor), 1U);
    EXPECT_EQ(pile_for_drop(piles, {0.9f, 0.0f, 0.0f}, kRadius, kSameFloor), 0U);
    EXPECT_EQ(pile_for_drop(piles, {1.0f, 0.5f, 0.0f}, kRadius, kSameFloor), 2U);
}

TEST(ItemPileTest, DropJoinsOnlyPilesOnTheSameFloor) {
    ItemPiles piles{pile_at({0.0f, 0.0f, 3.0f}), pile_at({0.5f, 0.0f, 0.2f})};
    // The nearest pile is a layer above, but a little higher floor, e.g. up a ramp, is the same.
    EXPECT_EQ(pile_for_drop(piles, {0.0f, 0.0f, 0.0f}, kRadius, kSameFloor), 1U);
    piles[1].center.z = 0.5f;
    EXPECT_FALSE(pile_for_drop(piles, {0.0f, 0.0f, 0.0f}, kRadius, kSameFloor).has_value());
    // A pile without items, just made for a drop, is joined too.
    piles.push_back({.center = {0.0f, 0.1f, 0.0f}, .items = {}});
    EXPECT_EQ(pile_for_drop(piles, {0.0f, 0.0f, 0.0f}, kRadius, kSameFloor), 2U);
}

TEST(ItemPileTest, BagHasTheLargestSizeWhoseWeightTheItemsReach) {
    const ItemPileConfig config;
    EXPECT_EQ(bag_size_index(0, config), 0U);
    EXPECT_EQ(bag_size_index(10, config), 0U);  // A few gems.
    EXPECT_EQ(bag_size_index(4999, config), 0U);
    EXPECT_EQ(bag_size_index(5000, config), 1U);
    EXPECT_EQ(bag_size_index(40000, config), 2U);
    EXPECT_EQ(bag_size_index(60000, config), 3U);
    EXPECT_EQ(bag_size_index(1000000, config), 3U);
    // A threshold that a float holds only nearly is reached by its weight in grams.
    ItemPileConfig tenth = config;
    tenth.bags[1].min_weight = 0.1f;
    EXPECT_EQ(bag_size_index(99, tenth), 0U);
    EXPECT_EQ(bag_size_index(100, tenth), 1U);
    // Each size is larger than the one before.
    for (std::size_t i = 1; i < kBagSizeCount; ++i) {
        EXPECT_GT(config.bags.at(i).size, config.bags.at(i - 1).size);
    }
}

TEST(ItemPileTest, BagIsBehindTheCenterSeenFromAfar) {
    const glm::vec3 center{5.0f, 0.0f, 0.0f};
    // Whichever way the viewer faces.
    for (const float yaw : {0.0f, 1.0f, kPi}) {
        const BagView bag = bag_view(center, kRadius, {0.0f, 0.0f, 1.7f}, yaw, 0, kConfig);
        EXPECT_NEAR(bag.bottom.x, 5.4f, 1e-5f);
        EXPECT_NEAR(bag.bottom.y, 0.0f, 1e-5f);
        EXPECT_FLOAT_EQ(bag.bottom.z, 0.0f);
        EXPECT_FLOAT_EQ(bag.size, 0.3f);
        EXPECT_EQ(bag.size_index, 0U);
    }
}

TEST(ItemPileTest, BagIsInFrontOfAViewerAtTheCenter) {
    const glm::vec3 center{1.0f, 2.0f, 0.0f};
    for (const float yaw : {0.0f, kPi / 2.0f, 4.0f}) {
        const BagView bag = bag_view(center, kRadius, center + glm::vec3(0.0f, 0.0f, 1.7f), yaw, 0, kConfig);
        EXPECT_NEAR(bag.bottom.x, 1.0f + (0.4f * std::cos(yaw)), 1e-5f);
        EXPECT_NEAR(bag.bottom.y, 2.0f + (0.4f * std::sin(yaw)), 1e-5f);
    }
}

TEST(ItemPileTest, BagMovesSmoothlyAsTheViewerWalksOverThePile) {
    // Walking along x over the pile and facing +y, the bag turns from behind the center (+x) to in front of the viewer
    // (+y) and back to behind the center (-x), without jumps.
    const glm::vec3 center{0.0f, 0.0f, 0.0f};
    glm::vec3 previous = bag_view(center, kRadius, {-1.0f, 0.0f, 1.7f}, kPi / 2.0f, 0, kConfig).bottom;
    EXPECT_NEAR(previous.x, 0.4f, 1e-5f);
    for (int step = 1; step <= 200; ++step) {
        const float x = -1.0f + (0.01f * static_cast<float>(step));
        const glm::vec3 bottom = bag_view(center, kRadius, {x, 0.0f, 1.7f}, kPi / 2.0f, 0, kConfig).bottom;
        EXPECT_LT(glm::length(bottom - previous), 0.03f) << x;
        EXPECT_NEAR(glm::length(glm::vec2(bottom)), 0.4f, 1e-5f);
        previous = bottom;
    }
    EXPECT_NEAR(previous.x, -0.4f, 1e-5f);
}

TEST(ItemPileTest, PlayerStandsOnThePileWhoseCircleHoldsThemAndHasItems) {
    ItemPiles piles{pile_at({0.0f, 0.0f, 0.0f}), pile_at({0.5f, 0.0f, 0.0f}), pile_at({0.2f, 0.0f, 3.0f})};
    EXPECT_EQ(pile_under(piles, {0.3f, 0.0f, 0.0f}, kRadius, kSameFloor), 1U);
    EXPECT_EQ(pile_under(piles, {0.2f, 0.0f, 0.0f}, kRadius, kSameFloor), 0U);
    EXPECT_FALSE(pile_under(piles, {1.2f, 0.0f, 0.0f}, kRadius, kSameFloor).has_value());
    piles[0].items = Inventory();
    EXPECT_EQ(pile_under(piles, {0.2f, 0.0f, 0.0f}, kRadius, kSameFloor), 1U);
    piles[1].items = Inventory();
    EXPECT_FALSE(pile_under(piles, {0.2f, 0.0f, 0.0f}, kRadius, kSameFloor).has_value());
}

TEST(ItemPileTest, BoxOfABagFacesTheViewerAndHoldsItsLeaningPicture) {
    const BagView bag{.bottom = {1.0f, 0.0f, 0.0f}, .size = 0.4f};
    const glm::vec3 viewer{0.0f, 0.0f, 1.7f};
    const Obstacle box = bag_box(bag, viewer);
    // From 0.2 m in front of the bottom to 0.4 m behind it.
    EXPECT_NEAR(box.base_center.x, 1.1f, 1e-6f);
    EXPECT_NEAR(box.base_center.y, 0.0f, 1e-6f);
    EXPECT_FLOAT_EQ(box.base_center.z, 0.0f);
    EXPECT_NEAR(box.half_size.x, 0.3f, 1e-6f);
    EXPECT_FLOAT_EQ(box.half_size.y, 0.2f);
    EXPECT_FLOAT_EQ(box.height, 0.4f);
    EXPECT_NEAR(std::remainder(box.yaw - kPi, 2.0f * kPi), 0.0f, 1e-5f);
    // A ray from the viewer down to the middle of the bag enters it through its top, at 0.4 m, which it reaches after
    // 1.3 m of its 1.5 m of descent.
    const glm::vec3 target{1.0f, 0.0f, 0.2f};
    const Ray ray{.origin = viewer, .direction = glm::normalize(target - viewer)};
    const std::optional<float> distance = cast_ray(ray, box, 5.0f);
    ASSERT_TRUE(distance.has_value());
    EXPECT_NEAR(*distance, glm::length(target - viewer) * 1.3f / 1.5f, 1e-4f);
    // A ray beside it misses.
    const Ray beside{.origin = viewer, .direction = glm::normalize(glm::vec3(1.0f, 0.3f, 0.2f) - viewer)};
    EXPECT_FALSE(cast_ray(beside, box, 5.0f).has_value());
}

}  // namespace
}  // namespace manifold
