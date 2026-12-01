#include "audio/fade.hpp"

#include <gtest/gtest.h>

namespace manifold {
namespace {

TEST(FadeTest, MovesStraightTowardOnOrOffInTheFadeTime) {
    EXPECT_FLOAT_EQ(fade_level(0.0f, true, 0.25f, 1.0f), 0.25f);
    EXPECT_FLOAT_EQ(fade_level(0.25f, true, 0.5f, 1.0f), 0.75f);
    EXPECT_FLOAT_EQ(fade_level(0.75f, true, 0.5f, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(fade_level(1.0f, true, 0.5f, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(fade_level(1.0f, false, 0.1f, 0.5f), 0.8f);
    EXPECT_FLOAT_EQ(fade_level(0.1f, false, 0.1f, 0.5f), 0.0f);
    EXPECT_FLOAT_EQ(fade_level(0.0f, false, 0.1f, 0.5f), 0.0f);
}

TEST(FadeTest, StaysWithinZeroAndOneAndWithoutAFadeTimeGoesAtOnce) {
    EXPECT_FLOAT_EQ(fade_level(1.5f, true, 0.0f, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(fade_level(-0.5f, false, 0.0f, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(fade_level(0.5f, true, -1.0f, 1.0f), 0.5f);
    EXPECT_FLOAT_EQ(fade_level(0.0f, true, 0.01f, 0.0f), 1.0f);
    EXPECT_FLOAT_EQ(fade_level(1.0f, false, 0.01f, -1.0f), 0.0f);
}

}  // namespace
}  // namespace manifold
