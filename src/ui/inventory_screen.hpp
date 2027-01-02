#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "render/viewport.hpp"
#include "ui/item_grid.hpp"
#include "ui/item_split_dialog.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

/// A selected item of an InventoryScreen.
struct ItemSelection {
    std::size_t side = 0;   ///< Which grid: see InventoryScreen::side_count().
    std::size_t index = 0;  ///< Which item of its inventory.

    bool operator==(const ItemSelection&) const = default;
};

/// The items of character `character` of the party, which the inventory screen changes, see
/// Game::character_inventory(). The reference must stay valid while the screen is open.
using CharacterInventory = std::function<Inventory&(std::size_t character)>;

/// The dimensional storage that the inventories of the party and its characters are parts of, whose limit of weight the
/// inventory screen keeps to.
struct DimensionalStorage {
    WeightLimits limits;                ///< See Game::weight_limits().
    std::function<long long()> weight;  ///< What is in it now, in grams, see Game::storage_weight().
};

/// A screen over the dimmed game with items in grids, see ItemGrid. The game is paused while it is open. Items of a
/// kind are in one stack, see Inventory, which takes one cell and shows its number of items. It comes in two forms:
///
/// - The inventory of the party and its characters, with the same column of tabs on the left as the party screen, see
///   PartyTabs. The Party tab shows the party's items in one wide grid, and the tab of a character the character's
///   items and, in a narrower grid to the right of them, the party's.
/// - The items of a container, such as a chest or a pile on the floor, and, to the right of them, those of its other
///   side, called the owner here: the party, or the character who drops items. It has no tabs.
///
/// - A click on a stack selects it, and the text below shows its name, number, armor class (AC) if it has any, weight
///   and, for a weapon, damage, see describe_item(). A click on an empty cell then moves the selected stack to the end
///   of that grid's inventory, which may be the same one, and the stacks after its old place move up; the stack stays
///   selected. In the other inventory, the items join the stack of their kind if there is one, which is then selected.
/// - With two grids, a double click on a stack moves it to the other inventory, as Enter does with the selected stack.
///   With one, it only selects the stack. Only a press on the stack that the press before selected counts as the second
///   of a double click. The second press of a double click on an empty cell does nothing.
/// - A click on a tab selects it. Tab selects the one below the selected one, and Shift+Tab the one above, wrapping
///   around. A stack of the party stays selected, since the party's items are on every tab.
/// - A press of the secondary button on a tab moves the selected stack to the inventory of that tab, whichever tab is
///   selected, unless it is there already. The selected tab stays. While the pointer is over such a tab, the line of
///   the selected stack tells so.
/// - A move of a stack of more than one item to another inventory, by any of these, first opens an ItemSplitDialog over
///   the screen, which asks how many of them to move, by default as many as fit, see below. Within one inventory,
///   stacks can't be split. While it is open, it gets all events but I, which closes the screen, P and C. If only some
///   of the items move, by a double click, Enter or the secondary button, the rest stays selected.
/// - Each item of a character that can be equipped has a checkbox in the upper left part of its cell, only on the
///   character's tab, which shows whether it is equipped, see ItemStack::equipped. A click on the checkbox equips one
///   item of the stack, instead of the one in the same slot if there is one, or takes it off, and neither selects the
///   stack nor counts for a double click. An item that would make the equipped items too heavy isn't equipped.
///   Equipped items are out of the dimensional storage, so one isn't taken off, also not by equipping another, if the
///   storage would become too heavy.
/// - Items of a container can't be moved to the owner if the dimensional storage would become too heavy, see
///   DimensionalStorage: the ItemSplitDialog offers only as many as fit, and Take all leaves the rest. Moves between
///   the inventories of the party and its characters, which are parts of the same storage, aren't limited, but for an
///   equipped item, which would be taken off: it stays if the storage has no room for it, and the rest of its stack can
///   move.
/// - When something is refused for its weight, message() tells why in the line of the selected stack.
/// - Arrow keys move the selection, also from one grid to the other at their edges.
/// - The Take all button, or T, moves all items of the container that fit to the owner. A selected stack of which
///   items stay remains selected.
/// - The mouse wheel scrolls the grid under the pointer.
/// - The Drop items button, only with tabs, asks for the items of the pile on the floor that items are dropped into
///   (UiCommand::kDropItems), next to those of the selected tab, the party's or the character's. It is grayed out
///   without items there, or while the party can't drop them, see Game::drop_point().
/// - P, only with tabs, asks for the party screen with the same tab selected (UiCommand::kShowParty), and C for
///   the spellbook with the same character's tab (UiCommand::kShowSpellbook).
/// - Escape or I closes the screen (UiCommand::kResume).
///
/// Each move of items to another inventory, by any of these, asks for UiSound::kItemMove, see take_sounds(), and so
/// does Take all once if it moves anything, and each click that equips an item or takes it off. Moves within one
/// inventory and what is refused make no sound.
///
/// With tabs, the weights are at the bottom of the panel, each with its limit, see weight_lines(). With a container,
/// the weight of the owner's items that aren't equipped is below their grid, and the Take all button below the
/// container's. Weights are shown by format_weight(). Values of items are never shown.
class InventoryScreen : public Screen {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    static constexpr float kPadding = 10.0f;  ///< Between the edge of the panel and what is in it.
    static constexpr float kGap = 4.0f;       ///< Between the rows of the panel: titles, grids, buttons and text.
    static constexpr float kSideGap = 12.0f;  ///< Between two grids.
    static constexpr float kButtonHeight = 14.0f;
    static constexpr float kLabelPadding = 6.0f;  ///< Left and right of the label in a button.

    /// How many lines the text about the selected stack has at most, two for a weapon, see describe_item().
    static constexpr int kSelectionLines = 2;
    /// The height of its lines after the first, which move what is below them down.
    static constexpr float kMoreSelectionLinesHeight = static_cast<float>(kSelectionLines - 1) * kTextLineHeight;

    /// With tabs, room for the grids and below them for the second line about the selected stack and three lines of
    /// text, the weights, see weight_lines().
    static constexpr TabbedPanelSize kPanelSize{.content_width = 340.0f,
                                                .footer_height = kMoreSelectionLinesHeight + (3.0f * kTextLineHeight)};

    /// Cells of the party's grid on the Party tab, see ItemGrid.
    static constexpr std::size_t kColumns = 16;
    /// Cells of the grids of a character and of the party on the tab of a character.
    static constexpr std::size_t kCharacterColumns = 9;
    static constexpr std::size_t kCharacterPartyColumns = 6;
    static constexpr std::size_t kRows = 7;  ///< Of the grids on each tab.
    /// Between the two grids on the tab of a character: with it, they are as wide as the grid of the Party tab.
    static constexpr float kCharacterSideGap = 17.0f;
    /// Cells of each grid when a container is open.
    static constexpr std::size_t kContainerColumns = 7;
    static constexpr std::size_t kContainerRows = 6;

    /// The label of the button that takes all items of the container.
    static constexpr const char* kTakeAllLabel = "Take all";
    /// The label of the button that asks to drop items, only with tabs.
    static constexpr const char* kDropLabel = "Drop items";

    /// Shows the items of the party and its characters, with tabs.
    ///
    /// \param catalog    The kinds of items, for their names, weights and slots. It must outlive the screen.
    /// \param storage    The storage that all these inventories are parts of.
    /// \param party      The party's items, which the screen changes. It must outlive the screen.
    /// \param characters The characters of the party, whose number doesn't change while the screen is open.
    /// \param character_inventory The items of each of them.
    /// \param can_drop   Whether the party can drop items, see Game::can_drop(), which doesn't change while the screen
    ///                   pauses the game. Without, the Drop items button can't be pressed.
    /// \param tab        The tab selected first, see PartyTabs::selection().
    InventoryScreen(const ItemCatalog& catalog, DimensionalStorage storage, Inventory& party,
                    PartyCharacters characters, CharacterInventory character_inventory, bool can_drop = false,
                    std::size_t tab = PartyTabs::kPartyTab);

    /// Shows the items of a container, titled `container_title`, on the left, and the owner's on the right.
    ///
    /// \param storage     The storage that the owner's items are a part of.
    /// \param owner       The items of the party, or of the character who drops items, which the screen changes.
    ///                    They must outlive the screen.
    /// \param container   What the container holds, which the screen changes. It must outlive the screen.
    /// \param owner_title The title of the owner's items, e.g. the character's name.
    InventoryScreen(const ItemCatalog& catalog, DimensionalStorage storage, Inventory& owner, Inventory& container,
                    std::string container_title, std::string owner_title = PartyTabs::kPartyLabel);

    std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture) override;
    void add_to(OverlayMesh& mesh, const PixelSize& picture) const override;
    void add_icons(std::vector<IconPlacement>& icons, const PixelSize& picture) const override;
    void add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const override;
    /// The numbers of items of the stacks, the checkboxes of a character's items, and the ItemSplitDialog if it is
    /// open, over a dimmed screen.
    void add_over_icons(OverlayMesh& mesh, const PixelSize& picture) const override;
    bool hides_game() const override { return false; }
    std::vector<UiSound> take_sounds() override;
    /// True, also with tabs: the inventories of the level's containers are replaced by another level, and
    /// opening an inventory closes the one that is open (see ScreenStack::close_level_screens()) rather than stacking
    /// another over it.
    bool shows_level() const override { return true; }

    /// How many grids there are: 1 on the Party tab, and otherwise 2: the container or the character is then side 0,
    /// and the owner of the items taken from the container, or the party next to the character, side 1.
    std::size_t side_count() const { return sides_.size(); }
    /// The column of tabs, or null for the items of a container.
    const PartyTabs* tabs() const { return tabs_ ? &*tabs_ : nullptr; }
    std::optional<std::size_t> selected_tab() const override {
        return tabs_ ? std::optional(tabs_->selection()) : std::nullopt;
    }
    /// Selects tab `tab`, see PartyTabs::selection(). Does nothing for the items of a container.
    void select_tab(std::size_t tab);
    /// The grid of `side`, e.g. to see which rows it shows.
    ///
    /// \throws std::out_of_range if there is no such side.
    const ItemGrid& grid(std::size_t side) const { return sides_.at(side).grid; }

    /// The selected stack, if any. A selection that the inventory no longer has, e.g. after a console command took
    /// items, counts as none.
    std::optional<ItemSelection> selection() const;

    /// The dialog that asks how many items of a stack to move, if it is open. One whose stack is no longer where it
    /// was, e.g. after a console command took items, counts as closed, and closes at the next event.
    const ItemSplitDialog* split_dialog() const;

    /// Why the last press or key didn't do what it asked for, if a limit of weight refused it, or nothing. The next
    /// press or key clears it.
    const std::optional<std::string>& message() const { return message_; }

    /// The weights at the bottom of the panel with tabs, each with its limit, aligned by format_value_rows(): on the
    /// tab of a character, of the items that it has equipped, of its other items, see stored_weight(), and of
    /// the whole storage, and on the Party tab, of the party's items and of the whole storage. Empty with a container.
    std::vector<std::string> weight_lines() const;

    /// The checkbox that equips the item at `index` of the character of the selected tab, over a picture of `picture`
    /// size, or nothing if there is none: with another tab or a container, or if the item can't be equipped or isn't
    /// shown.
    std::optional<Rect> equip_checkbox(std::size_t index, const PixelSize& picture) const;

    /// The rectangle of the panel over a picture of `picture` size.
    Rect panel(const PixelSize& picture) const;
    /// Where grid `side` is over a picture of `picture` size.
    Placement grid_placement(std::size_t side, const PixelSize& picture) const;
    /// The Take all button over a picture of `picture` size, or nothing with tabs.
    std::optional<Rect> take_all_button(const PixelSize& picture) const;
    /// The Drop items button over a picture of `picture` size, or nothing with a container.
    std::optional<Rect> drop_button(const PixelSize& picture) const;
    /// Whether the Drop items button can be pressed: the selected tab has items, the character's on the tab of a
    /// character, and the party can drop them.
    bool can_drop() const;

private:
    /// A grid and the inventory it shows.
    struct Side {
        Inventory* inventory;
        std::string title;
        ItemGrid grid;
    };

    /// A move to another inventory that waits for the ItemSplitDialog.
    struct PendingSplit {
        ItemSelection from;  ///< The stack whose items move.
        ItemId item;         ///< Its kind, to see that it is still there.
        Inventory* to;       ///< Where they move, which needn't be shown.
        bool select_moved;   ///< See move().
        ItemSplitDialog dialog;
    };

    /// Handles a key, see the class description.
    std::optional<UiCommand> handle_key(NavKey key);
    /// Handles a press of the main button on what is in the grids: a checkbox, a stack or an empty cell.
    void press_cell(ItemSelection pressed, const PointerEvent& pointer, const PixelSize& picture);
    /// Scrolls the grid under the pointer.
    void handle_scroll(const ScrollEvent& scroll, const PixelSize& picture);
    /// Notes which button or tab is under the pointer at `point`, also behind the ItemSplitDialog.
    void update_hovered(const glm::vec2& point, const PixelSize& picture);
    /// Selects a tab, selects or moves items, or takes all with a press of the main button, and moves items to a tab
    /// with the secondary button.
    ///
    /// \return UiCommand::kDropItems if the Drop items button was pressed and can be.
    std::optional<UiCommand> handle_pointer(const PointerEvent& pointer, const PixelSize& picture);
    /// Moves the selection by a key, see the class description.
    void navigate(NavKey key);
    /// Moves the selected stack to the other inventory, see move() without `select_moved`, after asking how many of its
    /// items if it has more than one.
    void move_selected_across();
    /// Moves the selected stack to the inventory of `side`, see move() with `select_moved`, after asking how many of
    /// its items if it has more than one and `side` is the other inventory.
    void move_selected_to(std::size_t side);
    /// Moves the selected stack to the inventory of tab `tab`, see move() without `select_moved`, after asking how many
    /// of its items if it has more than one. Does nothing if it is there already.
    void move_selected_to_tab(std::size_t tab);
    /// Moves the selected stack to `to`, or opens the dialog first, see move_selected_across().
    void request_move(Inventory& to, bool select_moved);
    /// Moves `count` items of the stack `from` to `to`, see move_items(). Then selects their stack there if
    /// `select_moved`, which needs `to` to be shown, and otherwise what is left of the stack, or if nothing is, the
    /// stack that comes into its place, or the one before it if it was the last. A stack that can't take that many more
    /// items is left as it is, after a warning.
    void move(ItemSelection from, Inventory& to, int count, bool select_moved);
    /// Passes an event to the open ItemSplitDialog, and moves the items or closes it as it asks.
    std::optional<UiCommand> handle_split(const UiEvent& event, const PixelSize& picture);
    /// How many items of `stack` can move to `to`, another inventory: all, unless the storage would get too heavy, by
    /// items of a container that move to the owner, or by an equipped item, which isn't equipped there.
    int count_that_fits_into(const Inventory& to, const ItemStack& stack) const;
    /// Equips the item at `index` of the character of the selected tab, or takes it off, if the weights allow it.
    void toggle_equipped(std::size_t index);
    /// Moves all items of the container that fit to the owner's.
    void take_all();
    /// The cell under `point`, of any grid, empty or not.
    std::optional<ItemSelection> cell_at(const glm::vec2& point, const PixelSize& picture) const;
    /// Selects `selection`, and scrolls its grid to it.
    void select(ItemSelection selection);

    /// The size of the content of the panel of a container, without the padding, in pixels of the picture.
    glm::vec2 container_content_size(float scale) const;
    /// Makes the grids of the selected tab of `tabs`, which is `tabs_`.
    void show_tab(const PartyTabs& tabs);
    /// The inventory of tab `tab`: the party's or a character's.
    Inventory& tab_inventory(std::size_t tab) const;
    /// Whether the selected stack can be moved to tab `tab`: there is one, and it isn't there already.
    bool can_move_to_tab(std::size_t tab) const;
    /// Where text of width `width` over or below the grid of `side` starts: at its left edge, or centered over it if
    /// `centered`, but farther left if it would end beyond the right edge of the last grid, and the panel.
    float text_left(std::size_t side, float width, bool centered, const PixelSize& picture) const;

    /// Adds the message(), or what is known of the selected stack, in at most kSelectionLines lines, at `top_left`.
    void add_selection_text(OverlayMesh& mesh, const glm::vec2& top_left, float scale) const;

    const ItemCatalog* catalog_;
    DimensionalStorage storage_;
    std::vector<Side> sides_;
    std::optional<PartyTabs> tabs_;           ///< See tabs().
    Inventory* party_ = nullptr;              ///< The party's items, only with tabs.
    CharacterInventory character_inventory_;  ///< The items of the characters, only with tabs.
    std::optional<std::size_t> hovered_tab_;  ///< The tab under the pointer.
    std::optional<ItemSelection> selection_;
    bool take_all_hovered_ = false;  ///< Whether the pointer is over the Take all button.
    bool party_can_drop_ = false;    ///< See the constructor.
    bool drop_hovered_ = false;      ///< Whether the pointer is over the Drop items button.
    /// The cell of the last press of the main button, if it selected the item there, which a double click needs.
    std::optional<ItemSelection> last_selecting_press_;
    /// The empty cell of the last press of the main button. The second press of a double click there is ignored.
    std::optional<ItemSelection> last_empty_press_;
    std::optional<PendingSplit> split_;   ///< See split_dialog().
    std::optional<std::string> message_;  ///< See message().
    std::vector<UiSound> sounds_;         ///< See take_sounds().
};

}  // namespace manifold
