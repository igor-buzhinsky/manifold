#include "util/watchdog.hpp"

#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace manifold {
namespace {

using std::chrono::milliseconds;

/// Collects the reports of a watchdog, which come from two threads.
class Reports {
public:
    Watchdog::Report receiver() {
        return [this](std::string_view message, bool stuck) {
            const std::scoped_lock lock(mutex_);
            reports_.emplace_back(message, stuck);
        };
    }

    std::vector<std::pair<std::string, bool>> get() {
        const std::scoped_lock lock(mutex_);
        return reports_;
    }

    /// Waits until there are `count` reports, for at most 10 s.
    bool wait_for(std::size_t count) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < end) {
            if (get().size() >= count) {
                return true;
            }
            std::this_thread::sleep_for(milliseconds(2));
        }
        return false;
    }

private:
    std::mutex mutex_;
    std::vector<std::pair<std::string, bool>> reports_;
};

TEST(WatchdogTest, DescribesStuckThread) {
    EXPECT_EQ(describe_stuck(milliseconds(5040), "draw"), "Stuck for 5.0 s in: draw");
}

TEST(WatchdogTest, ReportsNothingWhileBeatsCome) {
    Reports reports;
    {
        Watchdog watchdog(std::chrono::seconds(30), reports.receiver());
        for (int i = 0; i < 20; ++i) {
            watchdog.beat("update");
            std::this_thread::sleep_for(milliseconds(1));
        }
    }
    EXPECT_TRUE(reports.get().empty());
}

TEST(WatchdogTest, ReportsStuckThreadOnceAndThatItGoesOn) {
    Reports reports;
    // The limit is long enough for this thread to get from one line to the next on a slow or busy computer: a stall
    // of that long between them would add reports.
    const milliseconds limit(400);
    Watchdog watchdog(limit, reports.receiver());
    watchdog.beat("draw");
    ASSERT_TRUE(reports.wait_for(1));
    // Not again while it stays stuck.
    std::this_thread::sleep_for(limit * 2);
    std::vector<std::pair<std::string, bool>> got = reports.get();
    ASSERT_EQ(got.size(), 1U);
    EXPECT_TRUE(got[0].first.starts_with("Stuck for ")) << got[0].first;
    EXPECT_TRUE(got[0].first.ends_with(" s in: draw")) << got[0].first;
    EXPECT_TRUE(got[0].second);

    watchdog.beat("events");
    got = reports.get();
    ASSERT_GE(got.size(), 2U);
    EXPECT_TRUE(got[1].first.starts_with("Goes on after ")) << got[1].first;
    EXPECT_TRUE(got[1].first.ends_with(" s in: draw")) << got[1].first;
    EXPECT_FALSE(got[1].second);

    // Stuck again, now in the new phase.
    ASSERT_TRUE(reports.wait_for(3));
    got = reports.get();
    EXPECT_TRUE(got[2].first.ends_with(" s in: events")) << got[2].first;
    EXPECT_TRUE(got[2].second);
}

TEST(WatchdogTest, StopsAtOnceWhenDestroyed) {
    Reports reports;
    const auto start = std::chrono::steady_clock::now();
    {
        const Watchdog watchdog(std::chrono::seconds(60), reports.receiver());
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(10));
    EXPECT_TRUE(reports.get().empty());
}

}  // namespace
}  // namespace manifold
