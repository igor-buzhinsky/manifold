#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "items/item_catalog.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

/// What a screen of the interface asks the game to do, e.g. when a menu item is chosen.
enum class UiCommand : std::uint8_t {
    kResume,   ///< Close the screen and go back to the game.
    kNewGame,  ///< Start a new game, which replaces the save.
    kLoad,     ///< Load the saved game as it was at the last autosave or exit, see SaveKind::kProgress.
    /// Load the save of the start of the level, see SaveKind::kLevelStart.
    kLoadLevelStart,
    kExit,       ///< Quit the game.
    kQuickHelp,  ///< Show the quick help over the open screens, see make_quick_help_screen().
    /// Close the screen and show the items of the selected tab, the party's or a character's, see
    /// InventoryScreen::tabs(), next to those of the pile on the floor that they would be dropped into, see
    /// Game::drop_pile().
    kDropItems,
    /// Show the party screen instead of the screen on top, the inventory or the spellbook, with the same tab, see
    /// PartyTabs.
    kShowParty,
    /// Show the inventory instead of the screen on top, the party screen or the spellbook, with the same tab.
    kShowInventory,
    /// Show the spellbook instead of the screen on top, the inventory or the party screen, with the tab of the same
    /// character, or of the active one if that has the Party tab selected, see Game::active_character().
    kShowSpellbook,
};

/// A sound that a screen asks the game to play, e.g. when items move, see Screen::take_sounds().
enum class UiSound : std::uint8_t {
    kItemMove,  ///< Items moved between two inventories, or one was equipped or taken off, see InventoryScreen. See
                ///< AssetKey::kItemMoveSounds.
};

/// The icon of an item that a screen shows, see Screen::add_icons(). The main loop draws it over the shapes of the
/// screen, since they are drawn separately from images, and under what Screen::add_over_icons() adds.
struct IconPlacement {
    ItemId item = 0;  ///< Which item's icon, see AssetMapping::item_icon().
    Rect area;        ///< Where it is drawn, stretched to fit.

    bool operator==(const IconPlacement&) const = default;
};

/// The portrait of a character of the party that a screen shows, see Screen::add_portraits(). The main loop draws it
/// over the icons of the screen, and under what Screen::add_over_icons() adds.
struct PortraitPlacement {
    std::size_t character = 0;  ///< Which character's portrait: its index in the party.
    Rect area;                  ///< Where it is drawn, stretched to fit.
    bool gray = false;          ///< Whether it is drawn in shades of gray, as for a dead character.
    bool dimmed = false;        ///< Whether it is drawn dimmed, as for a character on cooldown.

    bool operator==(const PortraitPlacement&) const = default;
};

/// A screen of the game's interface, such as a menu, shown over the game or instead of it, see ScreenStack.
///
/// A screen keeps its state, such as which control has the focus, but no layout: it lays itself out anew for each
/// event and each drawing, for the size of the picture that is passed, so that it always matches what is shown.
class Screen {
public:
    Screen() = default;
    virtual ~Screen() = default;
    Screen(const Screen&) = delete;
    Screen& operator=(const Screen&) = delete;
    Screen(Screen&&) = delete;
    Screen& operator=(Screen&&) = delete;

    /// Handles an event, with the screen laid out over a picture of `picture` size.
    ///
    /// \return What the event asks the game to do, if anything.
    virtual std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture) = 0;

    /// Adds the screen, laid out over a picture of `picture` size, to `mesh`.
    virtual void add_to(OverlayMesh& mesh, const PixelSize& picture) const = 0;

    /// Whether the game is hidden behind the screen, so it needn't be drawn. Otherwise the game is seen behind it.
    virtual bool hides_game() const = 0;

    /// Adds the icons of items that the screen shows, laid out over a picture of `picture` size, to `icons`. None by
    /// default.
    virtual void add_icons(std::vector<IconPlacement>& /*icons*/, const PixelSize& /*picture*/) const {}

    /// Adds the portraits of characters that the screen shows, laid out over a picture of `picture` size, to
    /// `portraits`. None by default.
    virtual void add_portraits(std::vector<PortraitPlacement>& /*portraits*/, const PixelSize& /*picture*/) const {}

    /// Adds what the screen draws over its icons, laid out over a picture of `picture` size, to `mesh`, such as the
    /// numbers of items of stacks, or a dialog over the icons. Nothing by default.
    virtual void add_over_icons(OverlayMesh& /*mesh*/, const PixelSize& /*picture*/) const {}

    /// The sounds that the events since the last call asked for, in order, which the call forgets. None by default.
    virtual std::vector<UiSound> take_sounds() { return {}; }

    /// Whether the screen shows something of the current level, such as what a chest holds, so that it must be closed
    /// when another level starts, see ScreenStack::close_level_screens(). False by default.
    virtual bool shows_level() const { return false; }

    /// The number of the selected tab, see PartyTabs::selection(), if the screen has such tabs, so that a screen that
    /// is shown instead can select the same one. Nothing by default.
    virtual std::optional<std::size_t> selected_tab() const { return std::nullopt; }

    /// Whether the player is typing text into the screen now. Then typed text and editing keys come as TextEvent and
    /// EditKey, and of the NavKeys only kConfirm (Enter, not Space) and kCancel, so that letters don't act as keys.
    /// False by default.
    virtual bool wants_text() const { return false; }
};

}  // namespace manifold
