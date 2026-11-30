#include "ui/ui_style.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

namespace {

/// Picture height per interface pixel, see ui_scale().
constexpr float kHeightPerScale = 300.0f;

/// The track of a scroll bar, and the part of it that shows which rows are shown.
constexpr glm::vec4 kScrollTrackColor{0.1f, 0.1f, 0.11f, 1.0f};
constexpr glm::vec4 kScrollThumbColor = kUiBorderColor;

}  // namespace

float ui_scale(const PixelSize& picture) { return static_cast<float>(picture.height) / kHeightPerScale; }

int wheel_rows(const ScrollEvent& scroll) {
    int rows = static_cast<int>(std::lround(-scroll.steps));
    if (rows == 0 && scroll.steps != 0.0f) {
        rows = scroll.steps > 0.0f ? -1 : 1;
    }
    return rows;
}

void add_scroll_bar(OverlayMesh& mesh, const Rect& track, float scale, std::size_t first, std::size_t visible,
                    std::size_t total) {
    mesh.add_rectangle(track.top_left, track.size, kScrollTrackColor);
    const auto all_rows = static_cast<float>(std::max(total, visible));
    const float track_pixels = track.size.y / scale;
    const float thumb_top = std::round(track_pixels * static_cast<float>(first) / all_rows);
    const float thumb_height = std::max(1.0f, std::round(track_pixels * static_cast<float>(visible) / all_rows));
    mesh.add_rectangle(track.top_left + glm::vec2(0.0f, thumb_top * scale),
                       {track.size.x, std::min(thumb_height, track_pixels - thumb_top) * scale}, kScrollThumbColor);
}

}  // namespace manifold
