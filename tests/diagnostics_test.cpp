#include "util/diagnostics.hpp"

#include <cstddef>
#include <format>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace manifold {
namespace {

TEST(RepeatedProblemsTest, LogsFirstOccurrenceAndPowersOfTen) {
    RepeatedProblems problems;
    EXPECT_EQ(problems.add("no frame"), "no frame");
    for (int count = 2; count <= 1000; ++count) {
        const std::optional<std::string> text = problems.add("no frame");
        if (count == 10 || count == 100 || count == 1000) {
            EXPECT_EQ(text, std::format("no frame ({} times so far)", count));
        } else {
            EXPECT_EQ(text, std::nullopt) << count;
        }
    }
}

TEST(RepeatedProblemsTest, CountsEachProblemOnItsOwn) {
    RepeatedProblems problems;
    EXPECT_EQ(problems.add("a"), "a");
    for (int count = 2; count < 10; ++count) {
        EXPECT_EQ(problems.add("a"), std::nullopt);
    }
    EXPECT_EQ(problems.add("b"), "b");
    EXPECT_EQ(problems.add("a"), "a (10 times so far)");
    EXPECT_EQ(problems.add("b"), std::nullopt);
}

TEST(RepeatedProblemsTest, IgnoresNewProblemsAfterTheLimit) {
    RepeatedProblems problems;
    for (std::size_t i = 0; i < RepeatedProblems::kMaxProblems; ++i) {
        const std::string problem = std::format("problem {}", i);
        EXPECT_EQ(problems.add(problem), problem);
    }
    // The log tells once that it leaves problems out.
    EXPECT_EQ(problems.add("one more"), "one more, and further kinds of problems aren't logged, after 64 kinds");
    EXPECT_EQ(problems.add("one more"), std::nullopt);
    EXPECT_EQ(problems.add("another"), std::nullopt);
    // Those already counted still are.
    for (int count = 2; count < 10; ++count) {
        EXPECT_EQ(problems.add("problem 0"), std::nullopt);
    }
    EXPECT_EQ(problems.add("problem 0"), "problem 0 (10 times so far)");
}

TEST(GlErrorNameTest, NamesKnownErrorsAndShowsOthersInHex) {
    EXPECT_EQ(gl_error_name(0x0500), "GL_INVALID_ENUM");
    EXPECT_EQ(gl_error_name(0x0502), "GL_INVALID_OPERATION");
    EXPECT_EQ(gl_error_name(0x0505), "GL_OUT_OF_MEMORY");
    EXPECT_EQ(gl_error_name(0x0506), "GL_INVALID_FRAMEBUFFER_OPERATION");
    EXPECT_EQ(gl_error_name(0x0507), "GL_CONTEXT_LOST");
    EXPECT_EQ(gl_error_name(0x1234), "0x1234");
    EXPECT_EQ(gl_error_name(0x1), "0x0001");
}

TEST(SlowFrameTest, DescribesOnlyFramesAtLeastAsLongAsTheLimit) {
    EXPECT_EQ(describe_slow_frame(7, {.update = 0.2f, .draw = 0.2f, .show = 0.3f, .events = 0.2f}), std::nullopt);
    EXPECT_EQ(describe_slow_frame(1234, {.update = 0.01f, .draw = 0.02f, .show = 2.46f, .events = 0.01f}),
              "Slow frame 1234: 2.50 s (update 0.01, draw 0.02, showing 2.46, events 0.01)");
    EXPECT_EQ(describe_slow_frame(3, {.update = 0.25f, .draw = 0.0f, .show = 0.0f, .events = 0.0f}, 0.25f),
              "Slow frame 3: 0.25 s (update 0.25, draw 0.00, showing 0.00, events 0.00)");
    EXPECT_EQ(describe_slow_frame(3, {.update = 0.2f}, 0.25f), std::nullopt);
}

}  // namespace
}  // namespace manifold
