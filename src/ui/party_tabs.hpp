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

/// The column of tabs on the left of the party screen and of the inventory: the Party tab, with its label, and below it
/// one for each character of the party, top to bottom in the order of the party, with its portrait, larger than in the
/// party's HUD and gray if the character is dead. The tabs of the characters are smaller in a party too large for them
/// to fit.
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
    static constexpr float kPartyTabGap = 6.0f;  ///< Between the Party tab and the tab of the first character.
    /// Height of the column: that of three characters' tabs and the Party tab.
    static constexpr float kHeight = (3.0f * kCharacterTabHeight) + (2.0f * kTabGap) + kPartyTabGap + kPartyTabHeight;

    /// The rest of the panel of a screen with these tabs, the same for each, so that the tabs stay in place when one
    /// such screen replaces another: the content on the right of the tabs, and a footer below both. At 4:3,
    /// the panel is a little wider than the picture, but only its padding is cut off.
    static constexpr float kPadding = 10.0f;     ///< Between the edge of the panel and what is in it.
    static constexpr float kContentGap = 12.0f;  ///< Between the tabs and the content of the selected tab.
    static constexpr float kContentWidth = 340.0f;
    static constexpr float kFooterGap = 4.0f;  ///< Between the tabs and the footer.
    /// Height of the footer: three lines of text, for the weights of the inventory, or a row of buttons at its bottom.
    static constexpr float kFooterHeight = 3.0f * kTextLineHeight;
    static constexpr float kButtonHeight = 14.0f;

    static constexpr const char* kPartyLabel = "Party";

    /// The index of the Party tab, see selection(): the first one.
    static constexpr std::size_t kPartyTab = 0;
    /// The index of the tab of character `character` of the party, see selection().
    static constexpr std::size_t character_tab(std::size_t character) { return character + 1; }

    /// \param party The characters, asked each time, since a character may be healed or hurt while the screen is open.
    ///              If their number changes, the selection is kept below count().
    /// \param tab   The tab selected first.
    explicit PartyTabs(PartyCharacters party, std::size_t tab = kPartyTab);

    /// The characters of the party as they are now.
    std::span<const Character> party() const { return party_(); }
    /// How many tabs there are: the Party tab and one for each character.
    std::size_t count() const { return party_().size() + 1; }
    /// The index of the selected tab, top to bottom: kPartyTab, or character_tab() of a character.
    std::size_t selection() const;
    /// Selects tab `tab`, see selection(). Beyond the last tab, the last one.
    void select(std::size_t tab) { selection_ = tab; }
    /// The index of the character of the selected tab, or nothing if the Party tab is selected.
    std::optional<std::size_t> selected_character() const;

    /// The panel of a screen with these tabs over a picture of `picture` size, centered.
    static Rect panel(const PixelSize& picture);
    /// Where the column of tabs is in panel().
    static Placement placement(const PixelSize& picture);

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

    PartyCharacters party_;
    std::size_t selection_;  ///< See selection(). Kept below count() when it is read.
};

}  // namespace manifold
