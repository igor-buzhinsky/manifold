#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <glm/vec4.hpp>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

// Colors and sizes shared by the screens of the game's interface, so that they look alike. Colors are sRGB and
// opacity, each in [0, 1], as in OverlayMesh.

/// Background of panels, such as menus: dark grey, nearly opaque.
inline constexpr glm::vec4 kUiPanelColor{0.16f, 0.16f, 0.17f, 0.97f};
/// Lines around panels and the control with the focus.
inline constexpr glm::vec4 kUiBorderColor{0.5f, 0.5f, 0.55f, 1.0f};
/// Background of a button.
inline constexpr glm::vec4 kUiButtonColor{0.24f, 0.24f, 0.26f, 1.0f};
/// Background of the button with the focus, which the mouse is over or the keys moved to.
inline constexpr glm::vec4 kUiFocusColor{0.36f, 0.36f, 0.4f, 1.0f};
/// Background of a button that is held down with the mouse.
inline constexpr glm::vec4 kUiPressedColor{0.2f, 0.2f, 0.22f, 1.0f};
inline constexpr glm::vec4 kUiTextColor{0.9f, 0.9f, 0.9f, 1.0f};
/// Text of controls that can't be used now.
inline constexpr glm::vec4 kUiDisabledTextColor{0.48f, 0.48f, 0.5f, 1.0f};
/// Text that tells why something can't be done.
inline constexpr glm::vec4 kUiWarningColor{1.0f, 0.55f, 0.4f, 1.0f};
/// Titles of panels.
inline constexpr glm::vec4 kUiTitleColor{1.0f, 0.85f, 0.55f, 1.0f};
/// Laid over the game behind a screen that leaves it visible, to set the screen apart from it.
inline constexpr glm::vec4 kUiDimColor{0.0f, 0.0f, 0.0f, 0.5f};
/// Behind a screen that hides the game.
inline constexpr glm::vec4 kUiBlackColor{0.0f, 0.0f, 0.0f, 1.0f};

/// Size of an interface pixel in pixels of a picture of `picture` size: its height divided by 300, so that the
/// interface is 300 interface pixels high and looks the same at every size, e.g. 1.5 at 450 pixels, 3 at 900 and 3.6 at
/// 1080. At heights that aren't multiples of 300, interface pixels aren't whole pixels of the picture, so the blocky
/// font and thin lines look a little uneven. Below 300 pixels, an interface pixel is less than a pixel of the picture,
/// so thin lines and strokes of the font may vanish: the game isn't meant for such small pictures.
float ui_scale(const PixelSize& picture);

/// Rounds `pixels` down to whole interface pixels of `scale`, so that the blocky font is drawn evenly.
float floor_to_scale(float pixels, float scale);

/// Adds a small button of a dialog or a panel to `mesh`: `rect` with `label` in its middle, lighter and with a border
/// if the pointer is over it (`hovered`). If it isn't `enabled`, its label is gray, and it doesn't change under the
/// pointer.
void add_button(OverlayMesh& mesh, const Rect& rect, const char* label, float scale, bool hovered, bool enabled = true);

/// A value with its maximum and what it is, see format_value_rows().
struct ValueRow {
    std::string label;  ///< With its colon, e.g. "HP:".
    std::string value;
    std::string max;
};

/// The lines `label value / max` of `rows`, with the values and the maximums each in a column, aligned to the right
/// with spaces, since all characters of the font are equally wide.
///
/// \param min_width The least width of each of the two columns in characters, so that they stay in place for shorter
///                  values.
std::vector<std::string> format_value_rows(std::span<const ValueRow> rows, std::size_t min_width = 0);

/// Width of a vertical scroll bar, and the space between it and what it scrolls, in interface pixels.
inline constexpr float kUiScrollWidth = 3.0f;
inline constexpr float kUiScrollGap = 2.0f;

/// How many rows a turn of the mouse wheel scrolls, down if positive: a row per step, rounded, and at least one for
/// the small steps of touchpads. Away from the user scrolls up.
int wheel_rows(const ScrollEvent& scroll);

/// Adds a vertical scroll bar to `mesh`: a dark track over `track`, and in it a lighter part that shows which `visible`
/// of `total` rows are shown from row `first`, in whole interface pixels of `scale`. With no more rows than are shown,
/// the lighter part fills the track.
void add_scroll_bar(OverlayMesh& mesh, const Rect& track, float scale, std::size_t first, std::size_t visible,
                    std::size_t total);

}  // namespace manifold
