#pragma once

#include <algorithm>

namespace manifold {

/// How water slows down walking, of the player and of monsters alike, relative to the walker's speed on dry ground, so
/// that walkers of other speeds slow down in the same proportion: the speed falls in proportion to the depth of the
/// water at the feet, as a part of the walker's height, from the speed on dry ground to `slowest` times it at
/// `full_depth`, and stays there deeper down.
struct WadingSlowdown {
    /// The depth from which the slowdown is complete, as a part of the walker's height, positive.
    float full_depth = 1.0f;
    /// The part of the speed on dry ground that is left from `full_depth` on, in (0, 1].
    float slowest = 1.0f;

    /// The part of the speed on dry ground that is left in water `depth` deep at the feet, as a part of the walker's
    /// height: 1 on dry ground (a depth of 0 or less), down to `slowest` at `full_depth` and deeper.
    float speed_factor(float depth) const {
        return 1.0f + ((slowest - 1.0f) * std::clamp(depth / full_depth, 0.0f, 1.0f));
    }
};

}  // namespace manifold
