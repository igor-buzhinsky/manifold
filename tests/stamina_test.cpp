#include "party/stamina.hpp"

#include <cmath>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "party/party.hpp"

namespace manifold {
namespace {

Character with_stamina(float stamina, int hp = 100) {
    return {.portrait = std::nullopt, .hp = hp, .max_hp = 100, .stamina = stamina, .max_stamina = 100.0f};
}

TEST(StaminaTest, CostsAddToTheRegeneration) {
    const StaminaConfig config;
    const auto after_two_seconds = [&config](Exertion exertion) {
        std::vector<Character> party{with_stamina(50.0f)};
        advance_stamina(party, config, exertion, 2.0f);
        return party[0].stamina;
    };
    EXPECT_FLOAT_EQ(after_two_seconds(Exertion::kNone), 52.0f);
    EXPECT_FLOAT_EQ(after_two_seconds(Exertion::kRunning), 48.0f);
    EXPECT_FLOAT_EQ(after_two_seconds(Exertion::kSwimming), 50.0f);
    EXPECT_FLOAT_EQ(after_two_seconds(Exertion::kFloating), 51.0f);
}

TEST(StaminaTest, BeingWithoutAirAddsItsCost) {
    const StaminaConfig config;
    EXPECT_FLOAT_EQ(stamina_cost(config, Exertion::kNone, true), 1.0f);
    EXPECT_FLOAT_EQ(stamina_cost(config, Exertion::kFloating, true), 1.5f);
    EXPECT_FLOAT_EQ(stamina_cost(config, Exertion::kSwimming, true), 2.0f);
    EXPECT_FLOAT_EQ(stamina_cost(config, Exertion::kFloating, false), 0.5f);
}

TEST(StaminaTest, StaysBetweenZeroAndTheMaximum) {
    std::vector<Character> party{with_stamina(0.5f), with_stamina(99.5f)};
    advance_stamina(party, {}, Exertion::kRunning, 1.0f);
    EXPECT_FLOAT_EQ(party[0].stamina, 0.0f);
    advance_stamina(party, {}, Exertion::kNone, 5.0f);
    EXPECT_FLOAT_EQ(party[0].stamina, 5.0f);
    EXPECT_FLOAT_EQ(party[1].stamina, 100.0f);
}

TEST(StaminaTest, ThatOfTheDeadNeverChanges) {
    std::vector<Character> party{with_stamina(50.0f, 0), with_stamina(50.0f)};
    advance_stamina(party, {}, Exertion::kNone, 1.0f);
    EXPECT_FLOAT_EQ(party[0].stamina, 50.0f);
    EXPECT_FLOAT_EQ(party[1].stamina, 51.0f);
    spend_stamina(party, 2.0f);
    EXPECT_FLOAT_EQ(party[0].stamina, 50.0f);
    EXPECT_FLOAT_EQ(party[1].stamina, 49.0f);
}

TEST(StaminaTest, SpendingTakesTheAmountAtOnceDownToZero) {
    std::vector<Character> party{with_stamina(50.0f), with_stamina(1.5f)};
    spend_stamina(party, 2.0f);
    EXPECT_FLOAT_EQ(party[0].stamina, 48.0f);
    EXPECT_FLOAT_EQ(party[1].stamina, 0.0f);
}

TEST(StaminaTest, LowestStaminaIsThatOfTheLiving) {
    EXPECT_FLOAT_EQ(lowest_stamina(std::vector<Character>{with_stamina(30.0f), with_stamina(20.0f)}), 20.0f);
    EXPECT_FLOAT_EQ(lowest_stamina(std::vector<Character>{with_stamina(30.0f), with_stamina(0.0f, 0)}), 30.0f);
    EXPECT_TRUE(std::isinf(lowest_stamina(std::vector<Character>{with_stamina(0.0f, 0)})));
}

TEST(StaminaTest, FractionIsThePartOfTheMaximum) {
    EXPECT_FLOAT_EQ(with_stamina(25.0f).stamina_fraction(), 0.25f);
    EXPECT_FLOAT_EQ(Character{.portrait = std::nullopt}.stamina_fraction(), 0.0f);
}

}  // namespace
}  // namespace manifold
