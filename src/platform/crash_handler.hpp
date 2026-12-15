#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace manifold {

/// Makes the game report its own end by a bug, so that the log of a bug report tells where it happened. Call it once,
/// on the main thread, after the log file is set.
///
/// - An exception that nothing catches, or another call of std::terminate(), is logged with its message.
/// - On Windows (x86_64), a crash such as reading memory that isn't there is logged with its kind and address, and a
///   minidump of it is written to `dump_file`. Both, and the report of an exception, come with the stack of the
///   thread, see format_stack(), and a message box then tells the player, since the game has no console window.
///
/// On other platforms, a crash is left to the system, whose core dumps and debuggers tell more.
///
/// A crash is reported on a thread of its own, so that a stack overflow can be reported too, where the system still
/// gets to call the handler: under Wine, some overflows hang the thread before that. The reports allocate
/// memory and write the log, which a crash in the middle of either can break; then the report is cut short or
/// missing. While the message box is open, the other threads go on.
///
/// \param dump_file Where a minidump goes, replacing the one of an earlier crash, or an empty path for none.
void install_crash_handlers(const std::filesystem::path& dump_file);

/// A number that tells one build of the game's executable from another, also of the same commit: on Windows, the time
/// when it was linked, from its header, which the file of its debug information has too, so that
/// scripts/symbolize_log.py can refuse debug information of another build, whose functions and lines would be wrong.
/// Nothing on other platforms, nor if the linker left the time out (then it is 0). Builds linked with the environment
/// variable SOURCE_DATE_EPOCH set all get its time, so they can't be told apart.
std::optional<std::uint32_t> executable_build_id();

/// Whether a handler of install_crash_handlers() is reporting the game's end, e.g. while its message box is open, so
/// that others don't take the wait for a hang. Any thread may ask.
bool crash_reported();

/// The stack of the main thread, the one that called install_crash_handlers(), as it is now: the place where it runs
/// first, then its callers, each as the file of the program or library and the offset in it, e.g.
/// "manifold.exe+0x1a2b3c", which DEBUGGING.md tells how to turn into a function and a line.
///
/// Meant for another thread that finds the main one stuck: the main thread is stopped for a moment while its stack is
/// read. Empty where this isn't supported (other than Windows on x86_64), before install_crash_handlers(), or if it
/// fails.
std::vector<std::string> main_thread_stack();

/// A stack for the log: each frame on a line of its own, indented, after a line break; or nothing without frames.
std::string format_stack(std::span<const std::string> frames);

/// Crashes the game by writing to memory that isn't there, to try the handler of install_crash_handlers().
[[noreturn]] void crash_for_test();

/// Crashes the game by calls that go on until the stack is full, to try the handler of install_crash_handlers().
[[noreturn]] void overflow_stack_for_test();

/// Ends the game by an exception that nothing catches, to try the handler of install_crash_handlers().
[[noreturn]] void terminate_for_test();

}  // namespace manifold
