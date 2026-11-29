#include "party/drowning.hpp"

#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "party/party.hpp"

namespace manifold {
namespace {

TEST(DrowningTest, DamageGrowsWithTheSquareOfTheTimeWithoutAir) {
    const DrowningConfig config;
    EXPECT_FLOAT_EQ(drowning_damage(config, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(drowning_damage(config, -1.0f), 0.0f);
    EXPECT_FLOAT_EQ(drowning_damage(config, config.full_damage_time), kFullDrowningDamage);
    EXPECT_FLOAT_EQ(drowning_damage(config, config.full_damage_time / 2.0f), kFullDrowningDamage / 4.0f);
}

TEST(DrowningTest, BreathLastsBeforeDrowningHurts) {
    const DrowningConfig config{.breath = 60.0f, .full_damage_time = 120.0f, .recovery = 10.0f};
    Breath breath = Breath::full(config);
    int damage = 0;
    for (int i = 0; i < 59; ++i) {
        damage += advance_breath(breath, config, true, 1.0f);
    }
    EXPECT_EQ(damage, 0);
    EXPECT_FLOAT_EQ(breath.air, 1.0f);
    // The rest of the breath, then half a second without air.
    damage += advance_breath(breath, config, true, 1.5f);
    EXPECT_FLOAT_EQ(breath.air, 0.0f);
    EXPECT_FLOAT_EQ(breath.drowning_time, 0.5f);
    EXPECT_EQ(damage, 0);
}

TEST(DrowningTest, DamageOfAllFramesIsThatOfTheWholeTime) {
    const DrowningConfig config{.breath = 0.0f, .full_damage_time = 120.0f, .recovery = 10.0f};
    for (const float dt : {1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 7.0f, 1.0f}) {
        Breath breath = Breath::full(config);
        int damage = 0;
        // An ordinary person drowns in full_damage_time, the last minute taking three quarters of it.
        const int frames = static_cast<int>(60.0f / dt);
        for (int i = 0; i < frames; ++i) {
            damage += advance_breath(breath, config, true, dt);
        }
        EXPECT_NEAR(damage, 25, 1) << "dt " << dt;
        for (int i = 0; i < frames; ++i) {
            damage += advance_breath(breath, config, true, dt);
        }
        EXPECT_NEAR(damage, 100, 1) << "dt " << dt;
    }
}

TEST(DrowningTest, AirStopsTheDamageAndBringsTheBreathBack) {
    const DrowningConfig config{.breath = 60.0f, .full_damage_time = 120.0f, .recovery = 10.0f};
    Breath breath{.air = 0.0f, .drowning_time = 100.0f};
    EXPECT_EQ(advance_breath(breath, config, false, 1.0f), 0);
    EXPECT_FLOAT_EQ(breath.drowning_time, 0.0f);
    EXPECT_FLOAT_EQ(breath.air, 10.0f);
    EXPECT_EQ(advance_breath(breath, config, false, 10.0f), 0);
    EXPECT_EQ(breath, Breath::full(config));
    // Back under water, the breath lasts its whole time again.
    EXPECT_EQ(advance_breath(breath, config, true, 60.0f), 0);
    EXPECT_GT(advance_breath(breath, config, true, 20.0f), 0);
}

TEST(DrowningTest, NoTimePassingChangesNothing) {
    const DrowningConfig config;
    Breath breath{.air = 0.0f, .drowning_time = 50.0f};
    EXPECT_EQ(advance_breath(breath, config, true, 0.0f), 0);
    EXPECT_EQ(advance_breath(breath, config, false, 0.0f), 0);
    EXPECT_EQ(breath, (Breath{.air = 0.0f, .drowning_time = 50.0f}));
}

TEST(DrowningTest, DamageHurtsOnlyTheLivingDownToZero) {
    std::vector<Character> party{{.portrait = std::nullopt, .hp = 10, .max_hp = 100},
                                 {.portrait = std::nullopt, .hp = 3, .max_hp = 100},
                                 {.portrait = std::nullopt, .hp = 0, .max_hp = 100}};
    apply_drowning_damage(party, 5);
    EXPECT_EQ(party[0].hp, 5);
    EXPECT_EQ(party[1].hp, 0);
    EXPECT_EQ(party[2].hp, 0);
    apply_drowning_damage(party, 0);
    EXPECT_EQ(party[0].hp, 5);
}

}  // namespace
}  // namespace manifold
