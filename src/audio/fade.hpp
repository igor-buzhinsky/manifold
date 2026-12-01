#pragma once

namespace manifold {

/// The level of a sound that fades in while `on` and out otherwise, such as the sound of being under water: `level`
/// after `dt` more seconds, moved straight toward 1 while `on` and toward 0 otherwise, by 1 in `fade_time` seconds, and
/// kept in [0, 1]. A `fade_time` of 0 or less goes there at once.
float fade_level(float level, bool on, float dt, float fade_time);

}  // namespace manifold
