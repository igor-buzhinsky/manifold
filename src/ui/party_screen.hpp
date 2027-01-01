#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>

#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/rename_dialog.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "world/damage.hpp"

namespace manifold {

/// Gives character `index` of the party another name, see Game::rename_character().
using RenameCharacter = std::function<void(std::size_t index, const std::string& name)>;

/// The defense of character `index` of the party, for its armor class, see Game::defense().
using CharacterDefense = std::function<Defense(std::size_t index)>;

/// A screen over the dimmed game with what is known of the party, see Character and PartyMagic. The game is paused
/// while it is open.
///
/// On the left is a column of tabs, one for each character and the Party tab, see PartyTabs, which the inventory has
/// too, see InventoryScreen. On the right is the text of the selected tab: for the Party tab, the party's mana and a
/// list of the spells in effect with the seconds that they still last, and for a character, its hit points, stamina,
/// armor class (AC, that of the items that it has equipped) and attributes. Below it are the buttons Rename character,
/// which is gray for the Party tab, and Exit.
///
/// - A click on a tab selects it.
/// - Tab selects the tab below, and Shift+Tab the one above, wrapping around.
/// - The Rename character button opens a RenameDialog for the character of the selected tab, which gets all events
///   until it closes.
/// - The inventory key (I) asks for the inventory instead, with the same tab selected (UiCommand::kShowInventory),
///   and the spellbook key (C) for the spellbook with the same character's tab (UiCommand::kShowSpellbook).
/// - Escape, the party key (P) or the Exit button closes the screen (UiCommand::kResume).
class PartyScreen : public Screen {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    static constexpr float kButtonHeight = 14.0f;
    /// Room for the text of a tab, and for the row of buttons below. The panel is smaller than that of the inventory.
    static constexpr TabbedPanelSize kPanelSize{.content_width = 256.0f, .footer_height = kButtonHeight};
    static constexpr float kButtonGap = 4.0f;            ///< Between the buttons.
    static constexpr float kButtonWidth = 50.0f;         ///< Of the Exit button.
    static constexpr float kRenameButtonWidth = 124.0f;  ///< Of the Rename character button.

    static constexpr const char* kRenameLabel = "Rename character";
    static constexpr const char* kExitLabel = "Exit";

    /// Shows the party with tab `tab` selected, see selection(): by default, the Party tab.
    ///
    /// \param party           The characters, see PartyTabs::PartyTabs().
    /// \param defense         Tells the defense of each character, whose armor class its tab shows.
    /// \param rename          Gives a character the name that the player typed, which is clean, see clean_name(), and
    ///                        not empty.
    /// \param max_name_length The most characters of a name that the player types, see NameConfig::max_length.
    /// \param magic           The party's mana and the spells in effect. It must outlive the screen.
    /// \param config          The names of the spells. It must outlive the screen.
    /// \param tab             The tab selected first.
    PartyScreen(PartyCharacters party, CharacterDefense defense, RenameCharacter rename, std::size_t max_name_length,
                const PartyMagic& magic, const MagicConfig& config, std::size_t tab = PartyTabs::kPartyTab);

    std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture) override;
    void add_to(OverlayMesh& mesh, const PixelSize& picture) const override;
    void add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const override;
    /// The RenameDialog if it is open, over the dimmed screen.
    void add_over_icons(OverlayMesh& mesh, const PixelSize& picture) const override;
    bool hides_game() const override { return false; }
    /// Whether the RenameDialog is open.
    bool wants_text() const override { return renaming_.has_value(); }

    /// How many tabs there are: one for each character and the Party tab.
    std::size_t tab_count() const { return tabs_.count(); }
    /// The number of the selected tab, see PartyTabs::selection().
    std::size_t selection() const { return tabs_.selection(); }
    std::optional<std::size_t> selected_tab() const override { return selection(); }
    /// Selects tab `tab`, see selection(), e.g. when `open party` asks for it while the screen is open. Closes the
    /// RenameDialog without renaming.
    void select(std::size_t tab);
    /// The index of the character of the selected tab, or nothing if the Party tab is selected.
    std::optional<std::size_t> selected_character() const { return tabs_.selected_character(); }

    /// The dialog that asks for the new name of a character, or null if it isn't open.
    const RenameDialog* rename_dialog() const { return renaming_ ? &renaming_->dialog : nullptr; }

    /// The lines of text of the selected tab, see the class description, the first one its title, each wrapped to the
    /// width of the text.
    std::vector<std::string> details_lines() const;

    /// The rectangle of the panel over a picture of `picture` size.
    static Rect panel(const PixelSize& picture) { return PartyTabs::panel(kPanelSize, picture); }
    /// Tab `tab` over a picture of `picture` size, see selection().
    Rect tab_rect(std::size_t tab, const PixelSize& picture) const;
    /// Where the portrait of character `character` of the party is drawn in its tab over a picture of `picture` size.
    Rect portrait_rect(std::size_t character, const PixelSize& picture) const;
    /// Where the text of the selected tab is over a picture of `picture` size.
    static Rect details_area(const PixelSize& picture);
    /// The Exit button over a picture of `picture` size.
    static Rect exit_button(const PixelSize& picture);
    /// The Rename character button, left of the Exit button, over a picture of `picture` size.
    static Rect rename_button(const PixelSize& picture);

private:
    /// The character that is being renamed.
    struct Renaming {
        std::size_t character = 0;  ///< Its index in the party.
        RenameDialog dialog;
    };

    /// Passes an event to the open RenameDialog, that of `renaming_`, and renames the character or closes it as it
    /// asks.
    void handle_dialog(Renaming& renaming, const UiEvent& event, const PixelSize& picture);
    /// Opens the RenameDialog for the character of the selected tab, if any.
    void open_rename_dialog();
    /// Handles a key, see the class description.
    std::optional<UiCommand> handle_key(NavKey key);
    /// Selects tabs or presses a button with a click.
    std::optional<UiCommand> handle_pointer(const PointerEvent& pointer, const PixelSize& picture);

    PartyTabs tabs_;
    CharacterDefense defense_;
    RenameCharacter rename_;
    std::size_t max_name_length_;
    const PartyMagic* magic_;
    const MagicConfig* config_;
    bool exit_hovered_ = false;    ///< Whether the pointer is over the Exit button.
    bool rename_hovered_ = false;  ///< Whether the pointer is over the Rename character button.
    std::optional<Renaming> renaming_;
};

}  // namespace manifold
