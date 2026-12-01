#include "audio/fade.hpp"

#include <algorithm>

namespace manifold {

float fade_level(float level, bool on, float dt, float fade_time) {
    const float target = on ? 1.0f : 0.0f;
    if (fade_time <= 0.0f) {
        return target;
    }
    const float step = std::max(dt, 0.0f) / fade_time;
    const float clamped = std::clamp(level, 0.0f, 1.0f);
    return on ? std::min(clamped + step, target) : std::max(clamped - step, target);
}

}  // namespace manifold
