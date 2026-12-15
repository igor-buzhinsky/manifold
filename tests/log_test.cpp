#include "util/log.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "util/text_file.hpp"
#include "util/utf8_path.hpp"

namespace manifold {
namespace {

/// The text of a log file without the time at the start of each line, and checks that each line has one.
std::string without_times(const std::string& text) {
    std::string result;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size() - 1);
        const std::string line = text.substr(start, end + 1 - start);
        // "[" + 9 characters of seconds, or more after 27 hours + "] ".
        const std::size_t close = line.find("] ");
        EXPECT_TRUE(line.starts_with("[") && close != std::string::npos && close >= 10) << line;
        // Seconds with milliseconds, e.g. "    0.012".
        EXPECT_EQ(line.find_first_not_of(" 0123456789.", 1), close) << line;
        EXPECT_EQ(line.find('.'), close - 4) << line;
        result += close == std::string::npos ? line : line.substr(close + 2);
        start = end + 1;
    }
    return result;
}

TEST(LogTest, MessagesArePrefixedWithLevel) {
    testing::internal::CaptureStderr();
    log_debug("window {}", "shown");
    log_info("generated in {} attempts", 2);
    log_warning("slow");
    log_error("failed: {}", "reason");
    EXPECT_EQ(testing::internal::GetCapturedStderr(),
              "[debug] window shown\n[info] generated in 2 attempts\n[warning] slow\n[error] failed: reason\n");
}

TEST(LogTest, ListenerReceivesMessagesUntilRemoved) {
    std::vector<std::pair<LogLevel, std::string>> received;
    set_log_listener([&](LogLevel level, std::string_view message) { received.emplace_back(level, message); });
    testing::internal::CaptureStderr();
    log_warning("slow {}", 1);
    set_log_listener({});
    log_info("not received");
    testing::internal::GetCapturedStderr();
    ASSERT_EQ(received.size(), 1U);
    EXPECT_EQ(received[0].first, LogLevel::kWarning);
    EXPECT_EQ(received[0].second, "slow 1");
}

TEST(LogTest, LogFileGetsMessagesUntilClosed) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / utf8_to_path("manifold_LogTest_Ж");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "manifold.log";
    std::ofstream(file) << "an older log\n";
    testing::internal::CaptureStderr();
    ASSERT_TRUE(set_log_file(file));
    log_info("first");
    log_error("second {}", 2);
    // Written through, so it is there before the file is closed.
    EXPECT_EQ(without_times(read_text_file(file)), "[info] first\n[error] second 2\n");
    EXPECT_TRUE(set_log_file({}));
    log_info("not in the file");
    testing::internal::GetCapturedStderr();
    EXPECT_EQ(without_times(read_text_file(file)), "[info] first\n[error] second 2\n");
    std::filesystem::remove_all(dir);
}

TEST(LogTest, MessagesOfSeveralThreadsStayWhole) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "manifold_LogTest_threads";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "manifold.log";
    constexpr int kThreads = 4;
    constexpr int kMessages = 200;
    std::atomic<int> heard = 0;
    testing::internal::CaptureStderr();
    ASSERT_TRUE(set_log_file(file));
    set_log_listener([&heard](LogLevel, std::string_view) { ++heard; });
    {
        std::vector<std::thread> threads;
        threads.reserve(kThreads);
        for (int thread = 0; thread < kThreads; ++thread) {
            threads.emplace_back([thread] {
                for (int i = 0; i < kMessages; ++i) {
                    log_info("thread {} says {} and goes on", thread, i);
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    set_log_file({});
    set_log_listener({});
    testing::internal::GetCapturedStderr();
    EXPECT_EQ(heard.load(), kThreads * kMessages);
    // Every line is one whole message, and each thread's messages are in its order.
    std::vector<int> next(kThreads, 0);
    std::istringstream lines(without_times(read_text_file(file)));
    int count = 0;
    for (std::string line; std::getline(lines, line); ++count) {
        int thread = -1;
        int message = -1;
        std::string says;
        std::string rest;
        std::istringstream words(line);
        std::string level;
        std::string word;
        words >> level >> word >> thread >> says >> message;
        std::getline(words, rest);
        ASSERT_TRUE(level == "[info]" && word == "thread" && says == "says" && rest == " and goes on") << line;
        ASSERT_TRUE(thread >= 0 && thread < kThreads) << line;
        EXPECT_EQ(message, next[static_cast<std::size_t>(thread)]++) << line;
    }
    EXPECT_EQ(count, kThreads * kMessages);
    std::filesystem::remove_all(dir);
}

TEST(LogTest, LogOfThePreviousRunIsKept) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "manifold_LogTest_previous";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "manifold.log";
    const std::filesystem::path previous = dir / "manifold.old.log";
    testing::internal::CaptureStderr();
    // Without a log yet, there is nothing to keep.
    ASSERT_TRUE(set_log_file(file, previous));
    log_info("run 1");
    EXPECT_FALSE(std::filesystem::exists(previous));
    ASSERT_TRUE(set_log_file(file, previous));
    log_info("run 2");
    ASSERT_TRUE(set_log_file(file, previous));
    log_info("run 3");
    set_log_file({});
    testing::internal::GetCapturedStderr();
    EXPECT_EQ(without_times(read_text_file(file)), "[info] run 3\n");
    EXPECT_EQ(without_times(read_text_file(previous)), "[info] run 2\n");
    std::filesystem::remove_all(dir);
}

TEST(LogTest, LogFileThatCantBeOpenedGivesWarning) {
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "manifold_LogTest_missing_dir" / "manifold.log";
    std::filesystem::remove_all(file.parent_path());
    testing::internal::CaptureStderr();
    EXPECT_FALSE(set_log_file(file));
    log_info("only to stderr");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] Can't write the log to " + path_to_utf8(file)), std::string::npos) << log;
    EXPECT_NE(log.find("[info] only to stderr"), std::string::npos) << log;
    EXPECT_FALSE(std::filesystem::exists(file));
}

}  // namespace
}  // namespace manifold
