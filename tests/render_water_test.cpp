#include <cmath>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "render/lighting.hpp"
#include "render/water.hpp"

namespace manifold {
namespace {

TEST(RenderWaterTest, UnderwaterLengthIsThePartOfTheSightBelowTheSurface) {
    // Both above, both below, and crossing the surface either way.
    EXPECT_FLOAT_EQ(underwater_length({0.0f, 0.0f, 3.0f}, {4.0f, 0.0f, 2.0f}, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(underwater_length({0.0f, 0.0f, 0.5f}, {3.0f, 4.0f, 0.5f}, 1.0f), 5.0f);
    EXPECT_FLOAT_EQ(underwater_length({0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -2.0f}, 1.0f), 3.0f);
    EXPECT_FLOAT_EQ(underwater_length({0.0f, 0.0f, -2.0f}, {0.0f, 0.0f, 2.0f}, 1.0f), 3.0f);
    EXPECT_FLOAT_EQ(underwater_length({0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 2.0f}, 1.0f), std::sqrt(5.0f));
}

TEST(RenderWaterTest, ThroughWaterTintsAndFadesWithTheLength) {
    const glm::vec3 white(1.0f);
    const glm::vec3 fog(0.1f, 0.3f, 0.5f);
    // Above water, nothing changes.
    EXPECT_EQ(through_water(white, {0.0f, 0.0f, 3.0f}, {1.0f, 0.0f, 2.0f}, 1.0f, fog), white);
    // Close by under water, the color is mostly tinted; far away, it is the fog.
    const glm::vec3 near = through_water(white, {0.0f, 0.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, 1.0f, fog);
    EXPECT_LT(near.r, near.b);
    EXPECT_GT(near.r, 0.5f);
    const glm::vec3 far = through_water(white, {0.0f, 0.0f, 0.0f}, {100.0f, 0.0f, 0.0f}, 1.0f, fog);
    EXPECT_NEAR(glm::distance(far, fog), 0.0f, 1e-3f);
}

TEST(RenderWaterTest, DisplayColorTonemapsAndConvertsToSrgb) {
    EXPECT_EQ(display_color(glm::vec3(0.0f)), glm::vec3(0.0f));
    // 1 maps to 0.5 linear, which is about 0.735 in sRGB.
    EXPECT_NEAR(display_color(glm::vec3(1.0f)).g, 0.7354f, 1e-3f);
    EXPECT_LT(display_color(glm::vec3(1000.0f)).b, 1.0f);
}

TEST(RenderWaterTest, TheFogIsDarkInTheDarkAndBrightNearLights) {
    const Lighting dark;
    EXPECT_EQ(water_fog_color(dark, glm::vec3(0.0f), true), glm::vec3(0.0f));
    Lighting lit;
    lit.lights.push_back({.position = {1.0f, 0.0f, 0.0f}, .color = glm::vec3(1.0f), .intensity = 5.0f, .range = 10.0f});
    const glm::vec3 near = water_fog_color(lit, glm::vec3(0.0f), true);
    const glm::vec3 far = water_fog_color(lit, {8.0f, 0.0f, 0.0f}, true);
    EXPECT_GT(near.b, far.b);
    EXPECT_GT(near.b, near.r);
    // A light at the eyes counts as kWaterLightDistance away, as does one nearer than that.
    const glm::vec3 at_eyes = water_fog_color(lit, {1.0f, 0.0f, 0.0f}, true);
    EXPECT_NEAR(glm::distance(at_eyes, water_fog_color(lit, {1.5f, 0.0f, 0.0f}, true)), 0.0f, 1e-4f);
    EXPECT_GT(at_eyes.b, water_fog_color(lit, {1.0f - kWaterLightDistance - 1.0f, 0.0f, 0.0f}, true).b);
    // Out of range, a light adds nothing; unlit, the fog has the water's own color.
    EXPECT_EQ(water_fog_color(lit, {20.0f, 0.0f, 0.0f}, true), glm::vec3(0.0f));
    EXPECT_GT(water_fog_color(dark, glm::vec3(0.0f), false).b, 0.5f);
}

}  // namespace
}  // namespace manifold
