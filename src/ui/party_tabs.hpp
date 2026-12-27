#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec2.hpp>

#include "party/party.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"

namespace manifold {

/// The characters of the party as they are now, see Game::party().
using PartyCharacters = std::function<std::span<const Character>()>;

/// What a screen with PartyTabs has room for in its panel besides them, at scale 1, in interface pixels.
struct TabbedPanelSize {
    float content_width = 0.0f;  ///< Of the content of the selected tab, on the right of the tabs.
    float footer_height = 0.0f;  ///< Of the footer, below both.
};

/// The column of tabs on the left of the party screen, the inventory and the spellbook: one for each character of the
/// party, top to bottom in the order of the party, with its portrait, larger than in the party's HUD, gray if the
/// character is dead and dimmed if it is on cooldown, and below them the Party tab, with its label, which the spellbook
/// doesn't have. The tabs of the characters are smaller in a party too large for them to fit. Without the Party tab,
/// its place stays empty, so that the others are where they are with it.
///
/// It keeps which tab is selected, but no layout: it is placed anew for each event and each drawing, like ItemGrid, at
/// the top-left corner of a Placement.
class PartyTabs {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    /// Width and height of a portrait in its tab: a fifth larger than in the HUD.
    static constexpr float kPortraitWidth = kHudPortraitWidth * 1.2f;
    static constexpr float kPortraitHeight = kHudPortraitHeight * 1.2f;
    static constexpr float kPortraitPadding = 3.0f;  ///< Between a portrait and the edges of its tab.
    static constexpr float kWidth = kPortraitWidth + (2.0f * kPortraitPadding);
    /// Height of the tab of a character when the tabs fit, which they do for up to three characters.
    static constexpr float kCharacterTabHeight = kPortraitHeight + (2.0f * kPortraitPadding);
    /// Height of the Party tab, with room above and below its label.
    static constexpr float kPartyTabHeight = 20.0f;
    static constexpr float kTabGap = 2.0f;       ///< Between the tabs of two characters.
    static constexpr float kPartyTabGap = 6.0f;  ///< Between the tab of the last character and the Party tab.
    /// Height of the column: that of three characters' tabs and the Party tab.
    static constexpr float kHeight = (3.0f * kCharacterTabHeight) + (2.0f * kTabGap) + kPartyTabGap + kPartyTabHeight;

    /// The rest of the panel of a screen with these tabs, see also TabbedPanelSize.
    static constexpr float kPadding = 10.0f;     ///< Between the edge of the panel and what is in it.
    static constexpr float kContentGap = 12.0f;  ///< Between the tabs and the content of the selected tab.
    static constexpr float kFooterGap = 4.0f;    ///< Between the tabs and the footer.

    static constexpr const char* kPartyLabel = "Party";

    /// The number of the Party tab, see selection(). Numbers don't tell where tabs are: this one is at the bottom.
    static constexpr std::size_t kPartyTab = 0;
    /// The number of the tab of character `character` of the party, see selection().
    static constexpr std::size_t character_tab(std::size_t character) { return character + 1; }

    /// \param party The characters, asked each time, since a character may be healed or hurt while the screen is open.
    ///              If their number changes, the selection stays on a tab, see selection().
    /// \param tab   The tab selected first.
    /// \param has_party_tab Whether there is a Party tab. Without it, the party must have a character.
    explicit PartyTabs(PartyCharacters party, std::size_t tab = kPartyTab, bool has_party_tab = true);

    /// The characters of the party as they are now.
    std::span<const Character> party() const { return party_(); }
    /// How many tabs there are: one for each character, and the Party tab if there is one.
    std::size_t count() const { return party_().size() + (has_party_tab_ ? 1 : 0); }
    /// The number of the selected tab: kPartyTab, or character_tab() of a character. If the tab last selected isn't
    /// there, the last character's instead of one of a character beyond it, and the first character's instead of the
    /// Party tab.
    std::size_t selection() const { return existing_tab(selection_); }
    /// Selects tab `tab`, see selection().
    void select(std::size_t tab) { selection_ = tab; }
    /// The tab below the selected one, going on with the one at the top after the last one, or with Cycle::kBackward,
    /// the one above it, going on with the last one. Unlike the active character of the game, it may be that of a
    /// character who can't act.
    std::size_t neighbour(Cycle cycle) const;
    /// The tab that select() of `tab` selects, see selection().
    std::size_t existing_tab(std::size_t tab) const;
    /// The index of the character of the selected tab, or nothing if the Party tab is selected.
    std::optional<std::size_t> selected_character() const;

    /// The panel of a screen with these tabs, with room for `size`, over a picture of `picture` size, centered.
    static Rect panel(const TabbedPanelSize& size, const PixelSize& picture);
    /// Where the column of tabs is in panel().
    static Placement placement(const TabbedPanelSize& size, const PixelSize& picture);

    /// The rectangle of tab `tab`, see selection().
    Rect tab_rect(std::size_t tab, const Placement& placement) const;
    /// Where the portrait of character `character` of the party is drawn in its tab.
    Rect portrait_rect(std::size_t character, const Placement& placement) const;
    /// The tab under `point`, if any.
    std::optional<std::size_t> tab_at(const glm::vec2& point, const Placement& placement) const;

    /// Adds the tabs to `mesh`, the selected one lighter and with a border.
    void add_to(OverlayMesh& mesh, const Placement& placement) const;
    /// Adds the portraits of the characters, which are drawn over the tabs, to `portraits`.
    void add_portraits(std::vector<PortraitPlacement>& portraits, const Placement& placement) const;

private:
    /// The height of the tab of a character, in interface pixels: kCharacterTabHeight, or less in a party too large for
    /// that, so that all tabs fit in kHeight.
    float character_tab_height() const;

    /// The number of the tab at `position`, from 0, top to bottom.
    std::size_t tab_at_position(std::size_t position) const;
    /// Where the selected tab is, from 0, top to bottom.
    std::size_t selected_position() const;

    PartyCharacters party_;
    std::size_t selection_;  ///< The tab last selected, see selection().
    bool has_party_tab_;     ///< See the constructor.
};

}  // namespace manifold
