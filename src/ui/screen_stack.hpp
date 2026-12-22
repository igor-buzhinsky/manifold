#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

/// What one screen draws: its shapes, the icons of items and the portraits of characters over them, and shapes over
/// those.
struct ScreenLayer {
    OverlayMesh mesh;
    std::vector<IconPlacement> icons;
    std::vector<PortraitPlacement> portraits;  ///< See Screen::add_portraits().
    OverlayMesh over_icons;                    ///< See Screen::add_over_icons().
};

/// The screens of the interface that are open, e.g. a menu, and later a dialog opened from it.
///
/// Only the screen on top gets events, and all are drawn, bottom first. The game is paused while any screen is
/// open, which the main loop sees from empty().
class ScreenStack {
public:
    /// Opens `screen` on top of the others.
    void push(std::unique_ptr<Screen> screen);
    /// Closes the screen on top, if any.
    void pop();
    /// Closes all screens.
    void clear() { screens_.clear(); }

    bool empty() const { return screens_.empty(); }
    /// The screen on top, or null if none is open.
    const Screen* top() const { return screens_.empty() ? nullptr : screens_.back().get(); }
    Screen* top() { return screens_.empty() ? nullptr : screens_.back().get(); }
    std::size_t size() const { return screens_.size(); }

    /// Passes an event to the screen on top, laid out over a picture of `picture` size.
    ///
    /// \return What the screen asks for, or nothing, also when no screen is open.
    std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture);

    /// The sounds that the screens asked for since the last call, see Screen::take_sounds(), in order, also those of
    /// screens that were closed since. The call forgets them.
    std::vector<UiSound> take_sounds();

    /// What each screen draws, laid out over a picture of `picture` size, bottom first, see Screen::add_to(),
    /// Screen::add_icons(), Screen::add_portraits() and Screen::add_over_icons(). Each layer, the shapes, the icons,
    /// the portraits and then the shapes over them, is drawn before the next.
    std::vector<ScreenLayer> build_layers(const PixelSize& picture) const;

    /// Closes the screens that show something of the level, see Screen::shows_level(), e.g. when another level starts.
    /// The others stay in their order.
    void close_level_screens();

    /// Whether the player is typing text into the screen on top, see Screen::wants_text(). False if no screen is open.
    bool wants_text() const { return !screens_.empty() && screens_.back()->wants_text(); }

    /// Whether one of the screens hides the game, see Screen::hides_game(), so it needn't be drawn.
    bool hides_game() const;

private:
    std::vector<std::unique_ptr<Screen>> screens_;
    std::vector<UiSound> sounds_;  ///< See take_sounds().
};

}  // namespace manifold
