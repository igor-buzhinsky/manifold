#include "util/log.hpp"

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iostream>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

#include "util/utf8_path.hpp"

namespace manifold {

namespace {

/// The prefix that shows the level of a message.
std::string_view level_prefix(LogLevel level) {
    switch (level) {
        case LogLevel::kDebug:
            return "[debug] ";
        case LogLevel::kInfo:
            return "[info] ";
        case LogLevel::kWarning:
            return "[warning] ";
        case LogLevel::kError:
            return "[error] ";
    }
    return "";
}

/// The listener of set_log_listener().
LogListener& current_listener() {
    static LogListener instance;
    return instance;
}

/// The file of set_log_file(), closed if none is set.
std::ofstream& log_file() {
    static std::ofstream instance;
    return instance;
}

/// When the file of set_log_file() was set.
std::chrono::steady_clock::time_point& log_file_start() {
    static std::chrono::steady_clock::time_point instance;
    return instance;
}

}  // namespace

void log_message(LogLevel level, std::string_view message) {
    // One message at a time, so that those of two threads don't mix.
    static std::timed_mutex mutex;
    // Whether this thread is writing a message already: then this one comes from a crash in the middle of that, whose
    // report must not wait for the lock that its own thread holds.
    thread_local bool writing = false;
    const bool nested = writing;
    {
        // Nor does a message wait forever for another thread, which may have crashed or be stuck while writing: after
        // a while it is written anyway, since a report that mixes with another message is better than none.
        constexpr std::chrono::seconds kMaxWait{2};
        std::unique_lock lock(mutex, std::defer_lock);
        if (!nested) {
            static_cast<void>(lock.try_lock_for(kMaxWait));
        }
        writing = true;
        std::cerr << level_prefix(level) << message << '\n';
        if (std::ofstream& file = log_file(); file.is_open()) {
            const std::chrono::duration<double> time = std::chrono::steady_clock::now() - log_file_start();
            file << std::format("[{:9.3f}] ", time.count()) << level_prefix(level) << message << '\n' << std::flush;
        }
        writing = nested;
    }
    // Outside the lock, so that a crash in the listener can be reported.
    if (!nested && current_listener()) {
        current_listener()(level, message);
    }
}

bool set_log_file(const std::filesystem::path& path, const std::filesystem::path& previous) {
    std::ofstream& file = log_file();
    file.close();
    file.clear();
    if (path.empty()) {
        return true;
    }
    std::error_code error;
    if (!previous.empty() && std::filesystem::exists(path, error)) {
        std::filesystem::rename(path, previous, error);
        if (error) {
            log_warning("Can't keep the previous log {} as {}: {}", path_to_utf8(path), path_to_utf8(previous),
                        error.message());
        }
    }
    file.open(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        file.close();
        log_warning("Can't write the log to {}", path_to_utf8(path));
        return false;
    }
    log_file_start() = std::chrono::steady_clock::now();
    return true;
}

void set_log_listener(LogListener listener) { current_listener() = std::move(listener); }

}  // namespace manifold
