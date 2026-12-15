#include "util/watchdog.hpp"

#include <chrono>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace manifold {

namespace {

double seconds(std::chrono::steady_clock::duration time) { return std::chrono::duration<double>(time).count(); }

}  // namespace

std::string describe_stuck(std::chrono::steady_clock::duration time, std::string_view phase) {
    return std::format("Stuck for {:.1f} s in: {}", seconds(time), phase);
}

Watchdog::Watchdog(std::chrono::steady_clock::duration limit, Report report)
    : limit_(limit),
      report_(std::move(report)),
      beat_(std::chrono::steady_clock::now()),
      thread_([this] { watch(); }) {}

Watchdog::~Watchdog() {
    {
        const std::scoped_lock lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

void Watchdog::beat(std::string_view phase) {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    std::string message;
    {
        const std::scoped_lock lock(mutex_);
        if (reported_) {
            message = std::format("Goes on after {:.1f} s in: {}", seconds(now - beat_), phase_);
            reported_ = false;
        }
        beat_ = now;
        phase_ = phase;
    }
    if (!message.empty()) {
        // After the report that it was stuck, which the watchdog's thread may still be making.
        const std::scoped_lock lock(report_mutex_);
        report_(message, false);
    }
}

void Watchdog::watch() {
    std::unique_lock lock(mutex_);
    while (!stop_) {
        // Until the limit would be reached without another call, or right at the limit again once reported.
        const std::chrono::steady_clock::time_point due =
            (reported_ ? std::chrono::steady_clock::now() : beat_) + limit_;
        if (wake_.wait_until(lock, due, [this] { return stop_; })) {
            return;
        }
        const std::chrono::steady_clock::duration time = std::chrono::steady_clock::now() - beat_;
        if (reported_ || time < limit_) {
            continue;
        }
        reported_ = true;
        const std::string message = describe_stuck(time, phase_);
        // Not under the lock of the members, so that a report that takes long doesn't hold up every beat(), only the
        // one that has to report in turn, which waits for the lock of the reports, taken first here.
        {
            const std::scoped_lock report_lock(report_mutex_);
            lock.unlock();
            report_(message, true);
        }
        lock.lock();
    }
}

}  // namespace manifold
