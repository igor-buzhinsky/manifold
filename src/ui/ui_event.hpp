#pragma once

#include <cstdint>
#include <string>
#include <variant>

#include <glm/vec2.hpp>

#include "ui/text_field.hpp"

namespace manifold {

// Input for the game's interface (menus and later other screens), independent of the input device. The main loop
// turns keys and mouse events into these.

/// A key that moves through a screen or chooses on it.
enum class NavKey : std::uint8_t {
    kUp,           ///< Moves the focus to the previous control (Up), or up in a grid.
    kDown,         ///< Moves the focus to the next control (Down), or down in a grid.
    kLeft,         ///< Moves left in a grid (Left).
    kRight,        ///< Moves right in a grid (Right).
    kConfirm,      ///< Activates the control with the focus (Enter or Space).
    kCancel,       ///< Leaves the screen, if it can be left (Escape).
    kInventory,    ///< The key that opens the inventory (I), which also closes it.
    kTakeAll,      ///< Takes all items of a container (T).
    kSpellbook,    ///< The key that opens the party's spellbook (C), which also closes it.
    kParty,        ///< The key that opens the party screen (P), which also closes it.
    kNextTab,      ///< Selects the next tab, see PartyTabs (Tab).
    kPreviousTab,  ///< Selects the previous tab (Shift+Tab).
};

/// What the pointer (the mouse) did.
enum class PointerAction : std::uint8_t {
    kMove,            ///< It moved.
    kPress,           ///< The main button (the left mouse button) went down.
    kRelease,         ///< The main button went up.
    kSecondaryPress,  ///< The secondary button (the right mouse button) went down.
};

/// An action of the pointer.
struct PointerEvent {
    PointerAction action = PointerAction::kMove;
    glm::vec2 position{0.0f};  ///< In pixels from the top-left corner of the picture, y down, as in OverlayMesh.
    /// For a press: how many presses in quick succession at about the same place it ends, e.g. 2 for the second press
    /// of a double click.
    int clicks = 1;
};

/// A turn of the mouse wheel.
struct ScrollEvent {
    /// How far, in steps of the wheel: positive away from the user, which scrolls up, negative towards the user.
    float steps = 0.0f;
    glm::vec2 position{0.0f};  ///< Where the pointer is, in pixels from the top-left corner of the picture, y down.
};

/// Text that the player typed, for a TextField.
struct TextEvent {
    std::string text;  ///< In UTF-8, as typed. TextField::insert() leaves out what the font doesn't have.
};

/// An input event for a screen of the interface. TextEvent and EditKey only come while Screen::wants_text().
using UiEvent = std::variant<NavKey, PointerEvent, ScrollEvent, TextEvent, EditKey>;

}  // namespace manifold
