#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace manifold {

/// Watches from a thread of its own that another thread, e.g. the one of the main loop, keeps going, and reports when
/// it doesn't for a while, so that the log of a game that hangs tells where.
///
/// The watched thread calls beat() as it goes on. If no call comes for the limit, the watchdog reports that the thread
/// is stuck, once, and when the next call comes, that it goes on again.
class Watchdog {
public:
    /// Receives a report, e.g. "Stuck for 5.0 s in: draw".
    ///
    /// \param message What happened.
    /// \param stuck   Whether the watched thread is stuck now, or goes on again. A report of a stuck thread is called
    ///                on the watchdog's thread, so what it uses must be safe to use from there; the other on the
    ///                watched thread, from beat().
    using Report = std::function<void(std::string_view message, bool stuck)>;

    /// Starts watching, as if beat() was just called with "start".
    ///
    /// \param limit  How long the watched thread may go without a call to beat().
    /// \param report Called for each report. It must not call beat().
    Watchdog(std::chrono::steady_clock::duration limit, Report report);
    /// Stops watching and waits for the watchdog's thread to end.
    ~Watchdog();
    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;
    Watchdog(Watchdog&&) = delete;
    Watchdog& operator=(Watchdog&&) = delete;

    /// Tells that the watched thread goes on, and what it does next. Cheap enough to call several times per frame.
    ///
    /// \param phase What the thread does from now on, e.g. "draw", which a report of a stuck thread names. It must
    ///              stay valid until the next call, as a string literal does.
    void beat(std::string_view phase);

private:
    /// Runs on the watchdog's thread until the destructor stops it.
    void watch();

    const std::chrono::steady_clock::duration limit_;
    const Report report_;
    /// Held while a report is made, so that the report of a stuck thread comes before the one that it goes on.
    std::mutex report_mutex_;
    std::mutex mutex_;                            ///< Guards the members below.
    std::condition_variable wake_;                ///< Wakes the thread to stop it.
    std::chrono::steady_clock::time_point beat_;  ///< When beat() was last called.
    std::string_view phase_ = "start";            ///< The phase of the last call.
    bool reported_ = false;                       ///< Whether the thread was reported as stuck since the last call.
    bool stop_ = false;                           ///< Whether the thread should end.
    std::thread thread_;                          ///< Last, so that it starts once the others are ready.
};

/// The text of a report of a thread that is stuck, e.g. "Stuck for 5.0 s in: draw".
std::string describe_stuck(std::chrono::steady_clock::duration time, std::string_view phase);

}  // namespace manifold
