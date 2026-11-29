#include "level/level.hpp"

#include <algorithm>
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
        const std::optional<float> water = choose_water_level(config, 5.0f, seed);
        EXPECT_EQ(water, choose_water_level(config, 5.0f, seed));
        if (water) {
            ++with_water;
            lowest = std::min(lowest, *water);
            highest = std::max(highest, *water);
        }
    }
    EXPECT_NEAR(with_water / 10000.0, 0.3, 0.02);
    EXPECT_GE(lowest, 0.0f);
    EXPECT_LT(lowest, 0.05f);
    EXPECT_LE(highest, 4.0f);
    EXPECT_GT(highest, 3.95f);
}

TEST(LevelTest, NoWaterWithoutItsChanceOrRoomBelowTheEyes) {
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        EXPECT_FALSE(choose_water_level({.chance = 0.0, .min_depth_below_eyes = 1.0f}, 5.0f, seed));
        EXPECT_FALSE(choose_water_level({.chance = 1.0, .min_depth_below_eyes = 1.0f}, 0.9f, seed));
        EXPECT_TRUE(choose_water_level({.chance = 1.0, .min_depth_below_eyes = 1.0f}, 1.68f, seed));
    }
}

}  // namespace
}  // namespace manifold
