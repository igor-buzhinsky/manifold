#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace manifold {

/// Decides when to log a problem that may come back every frame, such as a frame that can't be shown, so that the log
/// tells of it without being filled by it.
class RepeatedProblems {
public:
    /// Counts one more occurrence of a problem.
    ///
    /// \param problem What happened. Occurrences with the same text are the same problem.
    /// \return The text to log: `problem` at its 1st occurrence, and `problem` with the count at the 10th, the 100th
    ///         and so on. Nothing for the other occurrences. A problem that comes after kMaxProblems others isn't
    ///         counted: the first such gives a text that says that further problems aren't logged, the later ones
    ///         nothing.
    std::optional<std::string> add(std::string_view problem);

    /// How many problems with different texts are counted, so that texts that keep changing don't take more and more
    /// memory.
    static constexpr std::size_t kMaxProblems = 64;

private:
    std::map<std::string, std::uint64_t, std::less<>> counts_;  ///< How often each problem occurred.
    bool full_ = false;                                         ///< Whether a problem came that wasn't counted.
};

/// The name of an error code of glGetError(), e.g. "GL_OUT_OF_MEMORY", or its number in hex if it has none.
std::string gl_error_name(std::uint32_t code);

/// How long the parts of one iteration of the main loop took, in seconds.
struct FrameDurations {
    float update = 0.0f;  ///< Everything before drawing: commands, the game's update, sounds.
    float draw = 0.0f;    ///< Drawing the frame, with screenshots.
    float show = 0.0f;    ///< Showing the frame, which waits for the screen with vsync.
    float events = 0.0f;  ///< Handling the events of the window, the keys and the mouse.
};

/// Frames at least this long are slow, see describe_slow_frame(): far longer than any frame of a game that runs well,
/// so only hitches that the player notices are logged.
constexpr float kSlowFrameTime = 1.0f;

/// Describes a frame that took at least `limit` seconds in all, with what its time went into, e.g. "Slow frame 1234:
/// 2.50 s (update 0.01, draw 0.02, showing 2.46, events 0.01)", or gives nothing for a faster frame.
///
/// \param frame The number of the frame since the start, to tell how far apart slow frames are.
std::optional<std::string> describe_slow_frame(std::uint64_t frame, const FrameDurations& durations,
                                               float limit = kSlowFrameTime);

}  // namespace manifold
