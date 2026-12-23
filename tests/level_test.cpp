#include "level/level.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "level/texture_kind.hpp"
#include "world/torch.hpp"

namespace manifold {
namespace {

TEST(LevelTest, TorchFlamesHaveConfiguredChances) {
    LevelRng rng(7);
    constexpr int kDraws = 4000;
    std::map<TorchFlame, int> counts;
    for (int i = 0; i < kDraws; ++i) {
        ++counts[choose_torch_flame(rng)];
    }
    EXPECT_NEAR(counts[TorchFlame::kOrange] / static_cast<double>(kDraws), 0.5, 0.03);
    EXPECT_NEAR(counts[TorchFlame::kBlue] / static_cast<double>(kDraws), 0.25, 0.03);
    EXPECT_NEAR(counts[TorchFlame::kGreen] / static_cast<double>(kDraws), 0.25, 0.03);
}

TEST(LevelTest, TextureKindsHaveTheNamesOfTheirDirectories) {
    std::set<std::string> names;
    for (const TextureKind kind : kTextureKinds) {
        names.insert(texture_kind_name(kind));
    }
    EXPECT_EQ(names, (std::set<std::string>{"grass", "wood", "metal", "stone"}));
    EXPECT_STREQ(texture_kind_name(TextureKind::kWood), "wood");
}

TEST(LevelTest, WaterHasItsChanceAndStaysAMetreBelowTheEyes) {
    const LevelWaterConfig config{.chance = 0.3, .min_depth_below_eyes = 1.0f};
    int with_water = 0;
    float lowest = 10.0f;
    float highest = 0.0f;
    for (std::uint64_t seed = 0; seed < 10000; ++seed) {
        const std::optional<float> water = choose_water_level(config, {}, 5.0f, seed);
        EXPECT_EQ(water, choose_water_level(config, {}, 5.0f, seed));
        if (water) {
            ++with_water;
            lowest = std::min(lowest, *water);
            highest = std::max(highest, *water);
        }
    }
    EXPECT_NEAR(with_water / 10000.0, 0.3, 0.02);
    EXPECT_GE(lowest, 0.1f);
    EXPECT_LT(lowest, 0.15f);
    EXPECT_LE(highest, 4.0f);
    EXPECT_GT(highest, 3.95f);
}

TEST(LevelTest, WaterKeepsAwayFromEveryFloorAndCeiling) {
    const LevelWaterConfig config{.chance = 1.0};
    for (const int layers : {1, 2, 3, 6}) {
        LevelSurfaces surfaces{.floors = {}, .ceilings = {}};
        for (int layer = 0; layer < layers; ++layer) {
            surfaces.floors.push_back(static_cast<float>(layer) * 3.3f);
            surfaces.ceilings.push_back(surfaces.floors.back() + 3.0f);
        }
        // The player starts on the top floor.
        const float eyes = surfaces.floors.back() + 1.58f;
        // How many water surfaces are in each half of the allowed heights above each floor but the top one.
        int in_lower_half = 0;
        int in_upper_half = 0;
        for (std::uint64_t seed = 0; seed < 10000; ++seed) {
            const std::optional<float> water = choose_water_level(config, surfaces, eyes, seed);
            ASSERT_TRUE(water);
            EXPECT_GE(*water, 0.0f);
            EXPECT_LE(*water, eyes - config.min_depth_below_eyes);
            for (const float floor : surfaces.floors) {
                EXPECT_TRUE(*water < floor - 0.0099f || *water > floor + 0.0999f)
                    << *water << " is near the floor at " << floor << ", seed " << seed;
                if (floor < surfaces.floors.back() && *water > floor && *water < floor + 3.29f) {
                    ++(*water < floor + 1.695f ? in_lower_half : in_upper_half);
                }
            }
            for (const float ceiling : surfaces.ceilings) {
                EXPECT_GT(std::abs(*water - ceiling), 0.0099f) << "seed " << seed;
            }
        }
        // Spread evenly, not gathered at the ends of the forbidden heights. The upper half has 2 cm less at its
        // ceiling.
        if (layers > 1) {
            EXPECT_NEAR(in_lower_half / static_cast<double>(in_lower_half + in_upper_half), 0.503, 0.02);
        }
    }
}

TEST(LevelTest, ForbiddenWaterLevelsMayOverlapOrLeaveNothing) {
    LevelWaterConfig config{.chance = 1.0};
    // The forbidden heights around the slab from 1 m to 1.015 m overlap, and the surfaces aren't sorted.
    const LevelSurfaces thin{.floors = {1.015f, 0.0f}, .ceilings = {1.0f}};
    for (std::uint64_t seed = 0; seed < 1000; ++seed) {
        const std::optional<float> water = choose_water_level(config, thin, 2.3f, seed);
        ASSERT_TRUE(water);
        EXPECT_TRUE((*water > 0.0999f && *water < 0.9901f) || (*water > 1.1149f && *water <= 1.3f)) << *water;
    }
    config.min_depth_on_floors = 0.6f;
    EXPECT_FALSE(choose_water_level(config, {}, 1.58f, 1));
}

TEST(LevelTest, TorchesBurnUnderWaterWithTheChanceOfTheirFlame) {
    const LevelWaterConfig config;
    std::array<int, 3> burning{};
    for (std::uint64_t seed = 0; seed < 10000; ++seed) {
        const std::array<bool, 3> burn = choose_torches_burn_under_water(config, seed);
        EXPECT_EQ(burn, choose_torches_burn_under_water(config, seed));
        for (std::size_t i = 0; i < burn.size(); ++i) {
            burning.at(i) += burn.at(i) ? 1 : 0;
        }
    }
    EXPECT_NEAR(burning[0] / 10000.0, 0.1, 0.015);
    EXPECT_NEAR(burning[1] / 10000.0, 0.5, 0.02);
    EXPECT_NEAR(burning[2] / 10000.0, 0.4, 0.02);
    const LevelWaterConfig never{.burning_torches = {0.0, 0.0, 0.0}};
    EXPECT_EQ(choose_torches_burn_under_water(never, 3), (std::array<bool, 3>{false, false, false}));
}

TEST(LevelTest, NoWaterWithoutItsChanceOrRoomBelowTheEyes) {
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        EXPECT_FALSE(choose_water_level({.chance = 0.0, .min_depth_below_eyes = 1.0f}, {}, 5.0f, seed));
        EXPECT_FALSE(choose_water_level({.chance = 1.0, .min_depth_below_eyes = 1.0f}, {}, 0.9f, seed));
        EXPECT_TRUE(choose_water_level({.chance = 1.0, .min_depth_below_eyes = 1.0f}, {}, 1.58f, seed));
    }
}

}  // namespace
}  // namespace manifold
