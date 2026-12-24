#include "party/drowning.hpp"

#include <cmath>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "party/party.hpp"

namespace manifold {
namespace {

TEST(DrowningTest, DamageIsAtLeastOneHitPointPerSecondThenQuadratic) {
    const DrowningConfig config;
    EXPECT_FLOAT_EQ(drowning_damage(config, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(drowning_damage(config, -1.0f), 0.0f);
    // 1 HP per second until the quadratic damage grows faster, at 72 s.
    EXPECT_FLOAT_EQ(drowning_damage(config, 36.0f), 36.0f);
    EXPECT_FLOAT_EQ(drowning_damage(config, 72.0f), 72.0f);
    // Then as the quadratic damage grows: an ordinary person is dead at 96 s.
    EXPECT_NEAR(drowning_damage(config, 96.0f), kFullDrowningDamage, 1e-3f);
    EXPECT_NEAR(drowning_damage(config, 120.0f), 136.0f, 1e-3f);
    // The damage per second doesn't jump at the turn.
    EXPECT_NEAR(drowning_damage(config, 72.01f) - drowning_damage(config, 72.0f), 0.01f, 1e-4f);
}

TEST(DrowningTest, WithoutALeastRateTheDamageIsQuadratic) {
    const DrowningConfig config{
        .breath = 60.0f, .min_damage_per_second = 0.0f, .full_damage_time = 120.0f, .recovery = 10.0f};
    EXPECT_FLOAT_EQ(drowning_damage(config, config.full_damage_time), kFullDrowningDamage);
    EXPECT_FLOAT_EQ(drowning_damage(config, config.full_damage_time / 2.0f), kFullDrowningDamage / 4.0f);
}

TEST(DrowningTest, BreathLastsBeforeDrowningHurts) {
    const DrowningConfig config;
    Breath breath = Breath::full(config);
    int damage = 0;
    for (int i = 0; i < 59; ++i) {
        damage += advance_breath(breath, config, true, 1.0f);
    }
    EXPECT_EQ(damage, 0);
    EXPECT_FLOAT_EQ(breath.air, 1.0f);
    // The rest of the breath, then half a second without air, whose damage is rounded up to a hit point.
    damage += advance_breath(breath, config, true, 1.5f);
    EXPECT_FLOAT_EQ(breath.air, 0.0f);
    EXPECT_FLOAT_EQ(breath.drowning_time, 0.5f);
    EXPECT_EQ(damage, 1);
}

TEST(DrowningTest, DamageOfAllFramesIsThatOfTheWholeTimeRoundedUp) {
    const DrowningConfig config{
        .breath = 0.0f, .min_damage_per_second = 1.0f, .full_damage_time = 120.0f, .recovery = 10.0f};
    for (const float dt : {1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 7.0f, 1.0f}) {
        Breath breath = Breath::full(config);
        // The first frame without air already takes a hit point.
        int damage = advance_breath(breath, config, true, dt);
        EXPECT_EQ(damage, 1) << "dt " << dt;
        for (int i = 1; i < static_cast<int>(std::lround(60.0f / dt)); ++i) {
            damage += advance_breath(breath, config, true, dt);
        }
        EXPECT_NEAR(damage, 60, 1) << "dt " << dt;
        for (int i = 0; i < static_cast<int>(std::lround(36.0f / dt)); ++i) {
            damage += advance_breath(breath, config, true, dt);
        }
        EXPECT_NEAR(damage, 100, 1) << "dt " << dt;
    }
}

TEST(DrowningTest, AirStopsTheDamageAndBringsTheBreathBack) {
    const DrowningConfig config;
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

TEST(DrowningTest, WaterBreathingUnderWaterStopsDrowningAndLeavesNoBreath) {
    const DrowningConfig config;
    Breath breath{.air = 0.0f, .drowning_time = 50.0f};
    EXPECT_EQ(advance_breath(breath, config, true, 100.0f, true), 0);
    EXPECT_EQ(breath, (Breath{.air = 0.0f, .drowning_time = 0.0f}));
    // With a full breath, the breath is gone too, so without the spell, drowning starts at once.
    breath = Breath::full(config);
    EXPECT_EQ(advance_breath(breath, config, true, 0.01f, true), 0);
    EXPECT_FLOAT_EQ(breath.air, 0.0f);
    EXPECT_EQ(advance_breath(breath, config, true, 1.0f), 1);
    EXPECT_FLOAT_EQ(breath.drowning_time, 1.0f);
    // Above water, the spell changes nothing: the breath comes back.
    EXPECT_EQ(advance_breath(breath, config, false, 1.0f, true), 0);
    EXPECT_EQ(breath, (Breath{.air = 10.0f, .drowning_time = 0.0f}));
}

TEST(DrowningTest, NoTimePassingChangesNothing) {
    const DrowningConfig config;
    Breath breath{.air = 0.0f, .drowning_time = 50.0f};
    EXPECT_EQ(advance_breath(breath, config, true, 0.0f), 0);
    EXPECT_EQ(advance_breath(breath, config, false, 0.0f), 0);
    EXPECT_EQ(breath, (Breath{.air = 0.0f, .drowning_time = 50.0f}));
}

TEST(DrowningTest, DamageHurtsOnlyTheLivingDownToZero) {
    std::vector<Character> party{
        {.portrait = std::nullopt, .hp = 10, .max_hp = 100, .stamina = 20.5f, .max_stamina = 100.0f},
        {.portrait = std::nullopt, .hp = 3, .max_hp = 100, .stamina = 1.5f, .max_stamina = 100.0f},
        {.portrait = std::nullopt, .hp = 0, .max_hp = 100}};
    apply_drowning_damage(party, 5);
    EXPECT_EQ(party[0].hp, 5);
    EXPECT_EQ(party[1].hp, 0);
    EXPECT_EQ(party[2].hp, 0);
    // As much stamina, also down to zero.
    EXPECT_FLOAT_EQ(party[0].stamina, 15.5f);
    EXPECT_FLOAT_EQ(party[1].stamina, 0.0f);
    apply_drowning_damage(party, 0);
    EXPECT_EQ(party[0].hp, 5);
}

}  // namespace
}  // namespace manifold
