#pragma once

#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <string_view>
#include <utility>

namespace manifold {

/// How important a log message is.
enum class LogLevel : std::uint8_t {
    /// What tells how a run went, for the log file of a bug report: events of the window, slow frames, commands that
    /// were typed. The console window leaves these out.
    kDebug,
    kInfo,     ///< Normal progress, e.g. what level was generated.
    kWarning,  ///< Something unusual that still works, e.g. a slow level generation.
    kError,    ///< Something failed.
};

/// Receives every log message, e.g. to show it in the console window, on the thread that logs it, so for messages of
/// two threads possibly at the same time.
using LogListener = std::function<void(LogLevel level, std::string_view message)>;

/// Writes a message to stderr and to the log file, if one is set, each prefixed with its level, e.g. "[warning] ...",
/// and passes it to the listener. Any thread may call it: messages are written one at a time, unless a thread has
/// waited seconds for its turn, as when another one crashed or is stuck while writing.
///
/// In the file, the seconds since the file was set come first, e.g. "[   12.345] [warning] ...", so that a log tells
/// when things happened and how long they took.
void log_message(LogLevel level, std::string_view message);

/// Sets the one listener that receives every log message after it is written to stderr, or removes it.
///
/// Must not be called while another thread may log, since log_message() reads the listener without a lock: set it
/// before the threads that log start, and remove it after they were joined.
///
/// \param listener The listener, or an empty function to remove it. It must not log itself.
void set_log_listener(LogListener listener);

/// Sets the file that every log message is also written to from now on, see log_message(), or closes it.
///
/// The game writes its log to a file because on Windows it has no console window, so stderr is lost. The file is
/// written through after every message, so it holds everything up to a crash.
///
/// Like set_log_listener(), must not be called while another thread may log.
///
/// \param path     The file, which is emptied first, or an empty path to close the file that is set.
/// \param previous Where the log of the previous run, which `path` holds, is kept, replacing the one before, so that
///                 the log of a crash survives the next start; or an empty path to drop it.
/// \return Whether the file could be opened. If it couldn't, a warning is logged and messages go only to stderr.
bool set_log_file(const std::filesystem::path& path, const std::filesystem::path& previous = {});

/// Writes a debug message, see LogLevel::kDebug, formatted like std::format().
template <typename... Args>
void log_debug(std::format_string<Args...> format, Args&&... args) {
    log_message(LogLevel::kDebug, std::format(format, std::forward<Args>(args)...));
}

/// Writes an info message, formatted like std::format().
template <typename... Args>
void log_info(std::format_string<Args...> format, Args&&... args) {
    log_message(LogLevel::kInfo, std::format(format, std::forward<Args>(args)...));
}

/// Writes a warning message, formatted like std::format().
template <typename... Args>
void log_warning(std::format_string<Args...> format, Args&&... args) {
    log_message(LogLevel::kWarning, std::format(format, std::forward<Args>(args)...));
}

/// Writes an error message, formatted like std::format().
template <typename... Args>
void log_error(std::format_string<Args...> format, Args&&... args) {
    log_message(LogLevel::kError, std::format(format, std::forward<Args>(args)...));
}

}  // namespace manifold
