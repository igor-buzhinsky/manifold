#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>

#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

/// Lets character `caster` of the party cast a spell, see Game::cast(), and tells whether it was cast.
using CastSpell = std::function<bool(Spell spell, std::size_t caster)>;

/// Whether spells cost no mana now, as in god mode, see Game::god_mode().
using CastsFree = std::function<bool()>;

/// A screen over the dimmed game with the spells that each character of the party knows, see Character::known_spells.
/// The game is paused while it is open.
///
/// On the left is a column of tabs, one for each character, as on the party screen but without the Party tab, see
/// PartyTabs: the character of the selected tab, whose name is in the title, casts the spells, and the list
/// shows those that this character knows. A character who is dead or on cooldown, see Character::ready(), can be
/// selected too, but can't cast, and message() below the list tells why, as it does if the character knows no spells.
///
/// Right of the tabs is a list of the spells, one short row each, ordered by level and then by name, see
/// sort_spells(), which scrolls when it has more spells than fit: the mouse wheel scrolls it, and the keys scroll to
/// the selected spell. A spell that costs more mana than the party has is greyed out, but can still be selected; while
/// spells cost no mana, as in god mode, none is greyed out, though their cost is still shown. On the right are the
/// selected spell's name, its spell_description(), its cost and duration (none for a spell that takes effect at once,
/// see SpellFields::duration), and how long it is still in effect, if it is, as lines of text that are as high as the
/// list. If they need more lines, the mouse wheel scrolls them by a line per step, with a scroll bar on their right,
/// and they scroll back to the top when another spell is selected. Below them are the party's mana, and the Cast and
/// Exit buttons.
///
/// - A click on a tab selects it. Tab selects the one below the selected one, and Shift+Tab the one above, wrapping
///   around. This doesn't change the active character of the game, see Game::active_character(). The selected spell
///   stays selected if the other character knows it too, and otherwise the first one is.
/// - A click on a spell selects it, unlike a click on a menu item, which chooses it.
/// - A double click on a spell, Enter, or the Cast button lets the character of the selected tab cast the selected
///   spell and closes the screen. The Cast button can't be pressed, and Enter and double clicks do nothing, while the
///   character is dead or on cooldown, or the party has less mana than the spell costs, unless spells cost no mana.
///   Only a press on the spell that the press before selected counts as the second of a double click, as in the
///   inventory, see InventoryScreen.
/// - Up and Down move the selection of the spell, without wrapping around.
/// - The inventory key (I) asks for the inventory instead (UiCommand::kShowInventory), and the party key (P) for the
///   party screen (UiCommand::kShowParty), both with the same tab selected.
/// - Escape, the spellbook key (C) or the Exit button closes the screen (UiCommand::kResume).
class SpellbookScreen : public Screen {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    static constexpr float kGap = 4.0f;                    ///< Between the title, the list and the message below it.
    static constexpr float kRowHeight = 14.0f;             ///< Of a spell in the list.
    static constexpr float kRowGap = 1.0f;                 ///< Between two spells in the list.
    static constexpr float kListWidth = 110.0f;            ///< Of the list, with its scroll bar.
    static constexpr float kScrollGap = kUiScrollGap;      ///< Between the rows and the scroll bar.
    static constexpr float kScrollWidth = kUiScrollWidth;  ///< Of the scroll bar.
    static constexpr float kDetailsGap = 12.0f;            ///< Between the list and the text of the selected spell.
    static constexpr float kDetailsWidth = 200.0f;
    static constexpr float kLabelPadding = 4.0f;  ///< Left of the name of a spell in its row.
    static constexpr float kButtonHeight = 14.0f;
    static constexpr float kButtonWidth = 50.0f;
    static constexpr float kButtonGap = 6.0f;  ///< Between the Cast and Exit buttons.
    /// Room for the list and the text of the selected spell, and for the row of buttons below: the panel is as high as
    /// that of the party screen.
    static constexpr TabbedPanelSize kPanelSize{.content_width = kListWidth + kDetailsGap + kDetailsWidth,
                                                .footer_height = kButtonHeight};
    /// How many spells the list shows at a time.
    static constexpr std::size_t kVisibleRows = 10;

    static constexpr const char* kTitle = "Spellbook";
    static constexpr const char* kCastLabel = "Cast";
    static constexpr const char* kExitLabel = "Exit";

    /// Shows the tab of a character, with the first of their spells selected.
    ///
    /// \param config The names, descriptions, levels, costs, durations and effect strengths of the spells. It must
    ///               outlive the screen.
    /// \param magic  The party's mana and the spells in effect, which `cast` changes. It must outlive the screen.
    /// \param party  The characters, at least one, see PartyTabs::PartyTabs().
    /// \param character The index in the party of the character whose tab is selected first.
    /// \param cast   Casts the selected spell, when the player asks.
    /// \param free   Whether spells cost no mana now, as in god mode, so that they are cast also without enough mana.
    ///               Asked each time, since it may change while the screen is open. Never by default.
    SpellbookScreen(const MagicConfig& config, const PartyMagic& magic, PartyCharacters party, std::size_t character,
                    CastSpell cast, CastsFree free = {});

    std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture) override;
    void add_to(OverlayMesh& mesh, const PixelSize& picture) const override;
    void add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const override;
    bool hides_game() const override { return false; }

    std::optional<std::size_t> selected_tab() const override { return tabs_.selection(); }
    /// The index in the party of the character of the selected tab, who casts the spells.
    std::size_t selected_character() const { return tabs_.selected_character().value_or(0); }
    /// Selects the tab of character `character`, e.g. when `open spellbook` asks for it while the screen is open.
    void select_character(std::size_t character) { select_tab(PartyTabs::character_tab(character)); }
    /// The title: kTitle, and the name of the character of the selected tab.
    std::string title() const;
    /// Why the character of the selected tab can't cast now, that it is dead, for how long it is still on cooldown,
    /// or that it knows no spells, or nothing if it can, but for mana.
    std::optional<std::string> message() const;

    /// The index of the selected spell in the list, if the list isn't empty.
    std::optional<std::size_t> selection() const { return selection_; }
    /// The selected spell, if the list isn't empty.
    std::optional<Spell> selected_spell() const;
    /// Whether the Cast button can be pressed: the character of the selected tab can act, see Character::ready(), and
    /// the party has enough mana for the selected spell, or spells cost no mana.
    bool can_cast() const;
    /// The party's mana and its maximum as the screen shows them, see manifold::mana_text().
    std::string mana_text() const;
    /// The index of the spell at the top of the list.
    std::size_t first_row() const { return first_row_; }

    /// The lines of text about the selected spell, see the class description, with an empty line between the name,
    /// the description and the numbers, each wrapped to the width of the text, or none if the list is empty.
    std::vector<std::string> details_lines() const;
    /// How many lines of details_lines() are shown at a time.
    static std::size_t visible_details_lines();
    /// The index of the line of details_lines() at the top of the text.
    std::size_t details_first_line() const;

    /// The rectangle of the panel over a picture of `picture` size.
    static Rect panel(const PixelSize& picture) { return PartyTabs::panel(kPanelSize, picture); }
    /// The tab of character `character` over a picture of `picture` size.
    Rect tab_rect(std::size_t character, const PixelSize& picture) const;
    /// Where the list is over a picture of `picture` size, with its scroll bar.
    static Placement list_placement(const PixelSize& picture);
    /// The row of spell `index` of the list, if it is shown.
    std::optional<Rect> row_rect(std::size_t index, const PixelSize& picture) const;
    /// Where the text about the selected spell is over a picture of `picture` size, with its scroll bar.
    static Rect details_area(const PixelSize& picture);
    /// The Cast button over a picture of `picture` size.
    static Rect cast_button(const PixelSize& picture);
    /// The Exit button over a picture of `picture` size.
    static Rect exit_button(const PixelSize& picture);

private:
    /// Handles a key, see the class description.
    std::optional<UiCommand> handle_key(NavKey key);
    /// Selects tabs or spells or presses the buttons with a click.
    std::optional<UiCommand> handle_pointer(const PointerEvent& pointer, const PixelSize& picture);
    /// Casts the selected spell if can_cast().
    ///
    /// \return UiCommand::kResume if it was cast, which closes the screen.
    std::optional<UiCommand> cast_selected();
    /// Selects tab `tab`, see PartyTabs::select(), and lists the spells of its character, see the class description.
    void select_tab(std::size_t tab);
    /// Selects spell `index`, and scrolls the list as little as needed to show it.
    void select(std::size_t index);
    /// Scrolls the list by `rows` rows, down if positive, as far as it has spells.
    void scroll(int rows);
    /// The index of the spell whose row is under `point`, if any.
    std::optional<std::size_t> row_at(const glm::vec2& point, const PixelSize& picture) const;
    /// The height of the list, in pixels of the picture.
    static float list_height(float scale);
    /// Adds the text about the selected spell, and its scroll bar if it needs one, see the class description.
    void add_details(OverlayMesh& mesh, const PixelSize& picture) const;
    /// Whether the party has enough mana for a spell of `type` now, or spells cost no mana.
    bool affords(const SpellType& type) const;

    const MagicConfig* config_;
    const PartyMagic* magic_;
    PartyTabs tabs_;  ///< Without the Party tab.
    CastSpell cast_;
    CastsFree free_;  ///< See the constructor.
    /// The spells of the list, top to bottom: those that the character of the selected tab knew when it was selected,
    /// see sort_spells().
    std::vector<Spell> spells_;
    std::optional<std::size_t> selection_;
    std::size_t first_row_ = 0;  ///< See first_row().
    /// The line scrolled to, see details_first_line().
    std::size_t details_first_line_ = 0;
    bool cast_hovered_ = false;  ///< Whether the pointer is over the Cast button.
    bool exit_hovered_ = false;  ///< Whether the pointer is over the Exit button.
    /// The spell of the last press of the main button, if it selected it, which a double click needs.
    std::optional<std::size_t> last_selecting_press_;
};

}  // namespace manifold
