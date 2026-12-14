#include "util/diagnostics.hpp"

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace manifold {

std::optional<std::string> RepeatedProblems::add(std::string_view problem) {
    auto found = counts_.find(problem);
    if (found == counts_.end()) {
        if (counts_.size() >= kMaxProblems) {
            if (std::exchange(full_, true)) {
                return std::nullopt;
            }
            return std::format("{}, and further kinds of problems aren't logged, after {} kinds", problem,
                               kMaxProblems);
        }
        counts_.emplace(std::string(problem), 1);
        return std::string(problem);
    }
    const std::uint64_t count = ++found->second;
    // Powers of ten: 10, 100, 1000 and so on.
    std::uint64_t power = 10;
    while (power < count && power <= UINT64_MAX / 10) {
        power *= 10;
    }
    if (count != power) {
        return std::nullopt;
    }
    return std::format("{} ({} times so far)", problem, count);
}

std::string gl_error_name(std::uint32_t code) {
    // The values of the OpenGL specification, so that this needs no OpenGL headers.
    switch (code) {
        case 0x0500:
            return "GL_INVALID_ENUM";
        case 0x0501:
            return "GL_INVALID_VALUE";
        case 0x0502:
            return "GL_INVALID_OPERATION";
        case 0x0503:
            return "GL_STACK_OVERFLOW";
        case 0x0504:
            return "GL_STACK_UNDERFLOW";
        case 0x0505:
            return "GL_OUT_OF_MEMORY";
        case 0x0506:
            return "GL_INVALID_FRAMEBUFFER_OPERATION";
        case 0x0507:
            return "GL_CONTEXT_LOST";
        default:
            return std::format("0x{:04X}", code);
    }
}

std::optional<std::string> describe_slow_frame(std::uint64_t frame, const FrameDurations& durations, float limit) {
    const float total = durations.update + durations.draw + durations.show + durations.events;
    if (total < limit) {
        return std::nullopt;
    }
    return std::format("Slow frame {}: {:.2f} s (update {:.2f}, draw {:.2f}, showing {:.2f}, events {:.2f})", frame,
                       total, durations.update, durations.draw, durations.show, durations.events);
}

}  // namespace manifold
