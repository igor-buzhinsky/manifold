#include "ui/ui_style.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <vector>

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

float floor_to_scale(float pixels, float scale) { return std::floor(pixels / scale) * scale; }

void add_button(OverlayMesh& mesh, const Rect& rect, const char* label, float scale, bool hovered, bool enabled) {
    const bool lit = hovered && enabled;
    if (lit) {
        // A border of one interface pixel, as a larger rectangle behind the button.
        mesh.add_rectangle(rect.top_left - glm::vec2(scale), rect.size + glm::vec2(2.0f * scale), kUiBorderColor);
    }
    mesh.add_rectangle(rect.top_left, rect.size, lit ? kUiFocusColor : kUiButtonColor);
    // The label centered, at whole interface pixels, one to the right, since the characters end with empty columns.
    const glm::vec2 offset{std::floor((rect.size.x - text_width(label, scale)) / 2.0f / scale) * scale,
                           std::floor((rect.size.y - (kTextLetterHeight * scale)) / 2.0f / scale) * scale};
    mesh.add_text(rect.top_left + offset + glm::vec2(scale, 0.0f), label, scale,
                  enabled ? kUiTextColor : kUiDisabledTextColor);
}

std::vector<std::string> format_value_rows(std::span<const ValueRow> rows, std::size_t min_width) {
    std::size_t label_width = 0;
    std::size_t value_width = min_width;
    std::size_t max_width = min_width;
    for (const ValueRow& row : rows) {
        label_width = std::max(label_width, row.label.size());
        value_width = std::max(value_width, row.value.size());
        max_width = std::max(max_width, row.max.size());
    }
    std::vector<std::string> lines;
    lines.reserve(rows.size());
    for (const ValueRow& row : rows) {
        lines.push_back(
            std::format("{:<{}} {:>{}} / {:>{}}", row.label, label_width, row.value, value_width, row.max, max_width));
    }
    return lines;
}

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
