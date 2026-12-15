#include "platform/crash_handler.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/log.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#if defined(_WIN32) && defined(__x86_64__)
#define MANIFOLD_WINDOWS_STACKS 1
#include <cstddef>
#include <format>
#include <string_view>

#include "util/utf8_path.hpp"

// After windows.h, which it needs.
#include <dbghelp.h>
#endif

namespace manifold {

namespace {

/// Whether a report of the game's end is being made, see crash_reported().
std::atomic<bool>& reporting() {
    static std::atomic<bool> instance{false};
    return instance;
}

#ifdef MANIFOLD_WINDOWS_STACKS

/// Marks that a report of the game's end is being made.
///
/// \return Whether one was already, so that a crash within a report isn't reported in turn.
bool reporting_twice() { return reporting().exchange(true); }

/// At most this many frames of a stack are logged: the innermost ones, which tell where it happened.
constexpr std::size_t kMaxFrames = 48;

/// The addresses of a stack, innermost first.
struct Frames {
    std::array<DWORD64, kMaxFrames> addresses{};
    std::size_t count = 0;
};

/// Where a minidump goes, see install_crash_handlers(). Empty for none.
std::wstring& dump_file_name() {
    static std::wstring instance;
    return instance;
}

/// A handle of the main thread that other threads can use, or null before install_crash_handlers().
HANDLE& main_thread() {
    static HANDLE instance = nullptr;
    return instance;
}

/// Walks the stack that `context` is at, with the unwind tables that every function of an x86_64 program has.
///
/// Allocates nothing and takes no locks of the C++ runtime, so that it also works on a thread that is stopped. It
/// isn't safe in every case: the system's unwinder reads the stack, which crashes in turn if the stack pointer is
/// wrong, and looking up a function's table takes a lock of the system, which a stopped thread may hold while a library
/// is loaded.
///
/// \param context The registers of the thread. Changed along the way.
Frames walk_stack(CONTEXT context) {
    Frames frames;
    while (frames.count < frames.addresses.size() && context.Rip != 0) {
        frames.addresses.at(frames.count++) = context.Rip;
        DWORD64 image_base = 0;
        if (const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &image_base, nullptr)) {
            PVOID handler_data = nullptr;
            DWORD64 establisher_frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context.Rip, function, &context, &handler_data,
                             &establisher_frame, nullptr);
        } else {
            // A function without a table doesn't touch the stack: its caller's address is at the top.
            DWORD64 return_address = 0;
            SIZE_T read = 0;
            // NOLINTNEXTLINE(performance-no-int-to-ptr): the stack pointer is an address.
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(context.Rsp), &return_address,
                                  sizeof(return_address), &read) == 0 ||
                read != sizeof(return_address)) {
                break;
            }
            context.Rip = return_address;
            context.Rsp += sizeof(return_address);
        }
    }
    return frames;
}

/// An address as the file of its program or library and the offset in it, e.g. "manifold.exe+0x1a2b3c", or as a plain
/// address if it is in none.
std::string describe_address(DWORD64 address) {
    HMODULE module = nullptr;
    // NOLINTNEXTLINE(performance-no-int-to-ptr): with this flag, the "name" is an address in the module.
    const auto* inside = reinterpret_cast<LPCWSTR>(address);
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           inside, &module) == 0 ||
        module == nullptr) {
        return std::format("0x{:016x}", address);
    }
    std::array<wchar_t, MAX_PATH> name{};
    const DWORD length = GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()));
    const std::filesystem::path path(std::wstring(name.data(), length));
    return std::format("{}+0x{:x}", path_to_utf8(path.filename()), address - reinterpret_cast<DWORD64>(module));
}

std::vector<std::string> describe_frames(const Frames& frames) {
    std::vector<std::string> result;
    for (std::size_t i = 0; i < frames.count; ++i) {
        result.push_back(describe_address(frames.addresses.at(i)));
    }
    return result;
}

/// The stack of the calling thread.
std::vector<std::string> current_stack() {
    CONTEXT context{};
    RtlCaptureContext(&context);
    return describe_frames(walk_stack(context));
}

/// The name of the kinds of crashes that bugs usually make, or "exception" for others.
std::string_view exception_name(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
            return "access violation";
        case EXCEPTION_STACK_OVERFLOW:
            return "stack overflow";
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            return "illegal instruction";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            return "integer division by zero";
        case EXCEPTION_IN_PAGE_ERROR:
            return "page that can't be read";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
            return "array bounds exceeded";
        case EXCEPTION_PRIV_INSTRUCTION:
            return "privileged instruction";
        case EXCEPTION_BREAKPOINT:
            return "breakpoint";
        default:
            return "exception";
    }
}

/// For an access violation, what the game did to which address, e.g. ", writing 0x0000000000000008".
std::string describe_access(const EXCEPTION_RECORD& record) {
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2) {
        return "";
    }
    const ULONG_PTR kind = record.ExceptionInformation[0];
    return std::format(", {} 0x{:016x}", kind == 0 ? "reading" : (kind == 1 ? "writing" : "running"),
                       static_cast<DWORD64>(record.ExceptionInformation[1]));
}

/// Writes a minidump of the crash to dump_file_name(), if one is set, and logs how that went.
///
/// \param thread The id of the thread that crashed.
void write_dump(EXCEPTION_POINTERS* info, DWORD thread) {
    const std::wstring& name = dump_file_name();
    if (name.empty()) {
        return;
    }
    const std::string utf8_name = path_to_utf8(std::filesystem::path(name));
    const HANDLE file =
        CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        log_warning("Can't write the crash dump {}: error {}", utf8_name, GetLastError());
        return;
    }
    MINIDUMP_EXCEPTION_INFORMATION exception{};
    exception.ThreadId = thread;
    exception.ExceptionPointers = info;
    exception.ClientPointers = FALSE;
    const BOOL written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal, &exception,
                                           nullptr, nullptr);
    const DWORD error = GetLastError();
    CloseHandle(file);
    if (written == 0) {
        log_warning("Can't write the crash dump {}: error {}", utf8_name, error);
    } else {
        log_info("Wrote the crash dump {}", utf8_name);
    }
}

/// Tells the player that the game ends by a bug, since the game has no console window.
void show_crash_message() {
    MessageBoxW(nullptr,
                L"Manifold has crashed. Sorry!\n\nIts log tells what happened: manifold.log in %APPDATA%\\manifold. "
                L"Please keep that directory's files for a bug report.",
                L"Manifold", MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
}

/// A crash to report, see report_crash().
struct Crash {
    EXCEPTION_POINTERS* info = nullptr;
    DWORD thread = 0;  ///< The id of the thread that crashed.
};

/// Makes the report of a crash: the log, the minidump and the message box.
///
/// \param parameter The Crash.
DWORD WINAPI report_crash(LPVOID parameter) {
    const Crash& crash = *static_cast<const Crash*>(parameter);
    const EXCEPTION_RECORD& record = *crash.info->ExceptionRecord;
    // The stack of where it happened, not of the handler.
    const Frames frames = walk_stack(*crash.info->ContextRecord);
    log_error("The game crashed: {} (0x{:08X}){}. Stack:{}", exception_name(record.ExceptionCode),
              static_cast<std::uint32_t>(record.ExceptionCode), describe_access(record),
              format_stack(describe_frames(frames)));
    write_dump(crash.info, crash.thread);
    show_crash_message();
    return 0;
}

/// Reports a crash that nothing handled, see install_crash_handlers(), and lets the game end.
LONG WINAPI on_crash(EXCEPTION_POINTERS* info) {
    if (reporting_twice()) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    // On a thread of its own, since this one may have next to no stack left, when the crash is a stack overflow, and
    // the report needs a lot.
    Crash crash{.info = info, .thread = GetCurrentThreadId()};
    if (const HANDLE thread = CreateThread(nullptr, 0, report_crash, &crash, 0, nullptr)) {
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    } else {
        report_crash(&crash);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

#endif  // MANIFOLD_WINDOWS_STACKS

/// Reports a call of std::terminate(), see install_crash_handlers(), and ends the game.
[[noreturn]] void on_terminate() {
    std::string what = "std::terminate() was called without an exception";
    if (const std::exception_ptr exception = std::current_exception()) {
        try {
            std::rethrow_exception(exception);
        } catch (const std::exception& error) {
            what = std::string("nothing caught the exception: ") + error.what();
        } catch (...) {
            what = "nothing caught an exception that isn't a std::exception";
        }
    }
#ifdef MANIFOLD_WINDOWS_STACKS
    if (!reporting_twice()) {
        log_error("The game ends by a bug: {}. Stack:{}", what, format_stack(current_stack()));
        show_crash_message();
    }
    // Not std::abort(), which may show a message box of its own in a program without a console window.
    TerminateProcess(GetCurrentProcess(), 3);
#else
    reporting() = true;
    log_error("The game ends by a bug: {}", what);
#endif
    std::abort();
}

}  // namespace

void install_crash_handlers([[maybe_unused]] const std::filesystem::path& dump_file) {
    std::set_terminate(on_terminate);
#ifdef MANIFOLD_WINDOWS_STACKS
    dump_file_name() = dump_file.wstring();
    if (main_thread() == nullptr &&
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread(),
                        THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0) == 0) {
        main_thread() = nullptr;
        log_warning("Can't watch the main thread's stack: error {}", GetLastError());
    }
    // Keeps this much of the main thread's stack for handling a stack overflow, which otherwise has only a page or
    // two, too little even to start the thread that reports it.
    ULONG stack_for_overflow = 64 * 1024;
    SetThreadStackGuarantee(&stack_for_overflow);
    SetUnhandledExceptionFilter(on_crash);
#endif
}

std::optional<std::uint32_t> executable_build_id() {
#ifdef _WIN32
    // The headers of the executable as it is loaded: the DOS header tells where the PE header is.
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (base == nullptr) {
        return std::nullopt;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const DWORD time = pe->FileHeader.TimeDateStamp;
    return time != 0 ? std::optional<std::uint32_t>(time) : std::nullopt;
#else
    return std::nullopt;
#endif
}

bool crash_reported() { return reporting(); }

std::vector<std::string> main_thread_stack() {
#ifdef MANIFOLD_WINDOWS_STACKS
    const HANDLE thread = main_thread();
    if (thread == nullptr) {
        return {};
    }
    if (GetThreadId(thread) == GetCurrentThreadId()) {
        return current_stack();
    }
    // While the thread is stopped, it may hold a lock, e.g. that of the memory allocator, so nothing here may wait
    // for one until it runs again: the stack is walked into an array, and described afterwards.
    if (SuspendThread(thread) == static_cast<DWORD>(-1)) {
        return {};
    }
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    Frames frames;
    if (GetThreadContext(thread, &context) != 0) {
        frames = walk_stack(context);
    }
    ResumeThread(thread);
    return describe_frames(frames);
#else
    return {};
#endif
}

std::string format_stack(std::span<const std::string> frames) {
    std::string text;
    for (const std::string& frame : frames) {
        text += "\n  " + frame;
    }
    return text;
}

void crash_for_test() {
    // An address that the compiler can't see through, in the first page of memory, which no program has.
    const volatile std::uintptr_t address = 8;
    // The crash is the point.
    // NOLINTNEXTLINE(performance-no-int-to-ptr,cppcoreguidelines-pro-type-reinterpret-cast,clang-analyzer-core.FixedAddressDereference)
    *reinterpret_cast<volatile int*>(static_cast<std::uintptr_t>(address)) = 1;
    std::abort();  // Not reached.
}

namespace {

/// Calls itself until the stack is full. Each call takes some of the stack that the compiler can't optimize away.
///
/// \param more Never zero, which the compiler can't know, so that it sees an end of the recursion.
// NOLINTNEXTLINE(misc-no-recursion): the point.
std::uintptr_t fill_stack(const volatile std::uintptr_t& more) {
    std::array<volatile char, 4096> space{};
    space[0] = static_cast<char>(more);
    if (more == 0) {
        return 0;
    }
    return fill_stack(more) + static_cast<std::uintptr_t>(space[0]);
}

}  // namespace

void overflow_stack_for_test() {
    const volatile std::uintptr_t more = 1;
    static_cast<void>(fill_stack(more));
    std::abort();  // Not reached.
}

void terminate_for_test() {
    try {
        throw std::runtime_error("made by the fail command");
    } catch (...) {
        // As if nothing had caught it: the handler finds the exception.
        std::terminate();
    }
}

}  // namespace manifold
