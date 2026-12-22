#include "party/attributes.hpp"

#include <cstdint>
#include <limits>
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "util/random.hpp"

namespace manifold {
namespace {

/// The sum of all attributes.
int total(const Attributes& attributes) {
    int sum = 0;
    for (const Attribute attribute : kAllAttributes) {
        sum += attributes.of(attribute);
    }
    return sum;
}

TEST(AttributesTest, AbbreviationsAreTheirsInCapitalOrSmallLetters) {
    std::string all;
    for (const Attribute attribute : kAllAttributes) {
        all += std::string(attribute_name(attribute)) + " " + attribute_abbreviation(attribute) + " ";
        EXPECT_EQ(parse_attribute_abbreviation(attribute_abbreviation(attribute)), attribute);
    }
    EXPECT_EQ(all, "Strength STR Dexterity DEX Endurance END Intelligence INT Personality PER Willpower WIL ");
    EXPECT_EQ(parse_attribute_abbreviation("wil"), Attribute::kWillpower);
    EXPECT_EQ(parse_attribute_abbreviation("Dex"), Attribute::kDexterity);
    for (const char* text : {"", "ST", "STRE", "Strength", "AWA"}) {
        EXPECT_FALSE(parse_attribute_abbreviation(text).has_value()) << text;
    }
}

TEST(AttributesTest, SettingAnAttributeKeepsTheOthers) {
    Attributes attributes(3);
    attributes.set(Attribute::kEndurance, 9);
    for (const Attribute attribute : kAllAttributes) {
        EXPECT_EQ(attributes.of(attribute), attribute == Attribute::kEndurance ? 9 : 3);
    }
}

TEST(AttributesTest, RandomAttributesHaveAllPointsWithinTheLimits) {
    std::set<int> values;
    Rng random(1);
    for (int i = 0; i < 1000; ++i) {
        const Attributes attributes = random_attributes({.base = 2, .random_points = 12, .max_initial = 6}, random);
        EXPECT_EQ(total(attributes), 24);
        for (const Attribute attribute : kAllAttributes) {
            values.insert(attributes.of(attribute));
        }
    }
    EXPECT_EQ(values, (std::set<int>{2, 3, 4, 5, 6}));
}

TEST(AttributesTest, EachAttributeIsEquallyLikelyToBeRaised) {
    Attributes sums;
    Rng random(1);
    constexpr int kDrawsForEach = 1000;
    for (int i = 0; i < 6 * kDrawsForEach; ++i) {
        const Attributes attributes = random_attributes({.base = 0, .random_points = 1, .max_initial = 1}, random);
        for (const Attribute attribute : kAllAttributes) {
            sums.set(attribute, sums.of(attribute) + attributes.of(attribute));
        }
    }
    for (const Attribute attribute : kAllAttributes) {
        EXPECT_NEAR(sums.of(attribute), kDrawsForEach, 150) << attribute_name(attribute);
    }
}

TEST(AttributesTest, PointsWithoutRoomAreLeftOut) {
    Rng random(1);
    EXPECT_EQ((AttributeConfig{.base = 2, .random_points = 0, .max_initial = 6}).room(), 24);
    EXPECT_EQ(random_attributes({.base = 2, .random_points = 24, .max_initial = 6}, random), Attributes(6));
    EXPECT_EQ(random_attributes({.base = 2, .random_points = 25, .max_initial = 6}, random), Attributes(6));
    // A base above the largest value stays.
    EXPECT_EQ(random_attributes({.base = 7, .random_points = 5, .max_initial = 6}, random), Attributes(7));
    // The room of extreme settings doesn't overflow.
    EXPECT_EQ((AttributeConfig{.base = 0, .random_points = 0, .max_initial = std::numeric_limits<int>::max()}).room(),
              std::int64_t{6} * std::numeric_limits<int>::max());
}

}  // namespace
}  // namespace manifold
