#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/vec2.hpp>

#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

/// The characters of the party as they are now, see Game::party().
using PartyCharacters = std::function<std::span<const Character>()>;

/// A screen over the dimmed game with what is known of the party, see Character and PartyMagic. The game is paused
/// while it is open.
///
/// On the left is a column of tabs: the Party tab, with its label, and below it one for each character of the party,
/// top to bottom in the order of the party, with its portrait, larger than in the party's HUD and gray if the character
/// is dead. The tabs of the characters are smaller in a party too large for them to fit. On the right is the text of
/// the selected tab: for the Party tab, the party's mana and a list of the spells in effect with the seconds that they
/// still last, and for a character, its hit points. Below it is the Exit button.
///
/// - A click on a tab selects it.
/// - Up and Down select the tab above or below, without wrapping around.
/// - Escape, the party key (P) or the Exit button closes the screen (UiCommand::kResume).
class PartyScreen : public Screen {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    static constexpr float kPadding = 10.0f;  ///< Between the edge of the panel and what is in it.
    static constexpr float kGap = 4.0f;       ///< Between the tabs and the text, and the Exit button below.
    /// Width and height of a portrait in its tab: a fifth larger than in the HUD.
    static constexpr float kPortraitWidth = kHudPortraitWidth * 1.2f;
    static constexpr float kPortraitHeight = kHudPortraitHeight * 1.2f;
    static constexpr float kPortraitPadding = 3.0f;  ///< Between a portrait and the edges of its tab.
    static constexpr float kTabWidth = kPortraitWidth + (2.0f * kPortraitPadding);
    /// Height of the tab of a character when the tabs fit, which they do for up to three characters.
    static constexpr float kCharacterTabHeight = kPortraitHeight + (2.0f * kPortraitPadding);
    /// Height of the Party tab, with room above and below its label.
    static constexpr float kPartyTabHeight = 20.0f;
    static constexpr float kTabGap = 2.0f;       ///< Between the tabs of two characters.
    static constexpr float kPartyTabGap = 6.0f;  ///< Between the Party tab and the tab of the first character.
    /// Height of the column of the tabs, and of the text: that of three characters' tabs and the Party tab.
    static constexpr float kTabsHeight =
        (3.0f * kCharacterTabHeight) + (2.0f * kTabGap) + kPartyTabGap + kPartyTabHeight;
    static constexpr float kDetailsGap = 12.0f;  ///< Between the tabs and the text of the selected tab.
    static constexpr float kDetailsWidth = 240.0f;
    static constexpr float kButtonHeight = 14.0f;
    static constexpr float kButtonWidth = 50.0f;

    static constexpr const char* kPartyLabel = "Party";
    static constexpr const char* kExitLabel = "Exit";

    /// The index of the Party tab, see selection(): the first one.
    static constexpr std::size_t kPartyTab = 0;
    /// The index of the tab of character `character` of the party, see selection().
    static constexpr std::size_t character_tab(std::size_t character) { return character + 1; }

    /// Shows the party with tab `tab` selected, see selection(): by default, the Party tab.
    ///
    /// \param party  The characters, asked each time, since a character may be healed or hurt while the screen is open.
    ///               If their number changes, the selection is kept below tab_count().
    /// \param magic  The party's mana and the spells in effect. It must outlive the screen.
    /// \param config The names of the spells. It must outlive the screen.
    /// \param tab    The tab selected first.
    PartyScreen(PartyCharacters party, const PartyMagic& magic, const MagicConfig& config, std::size_t tab = kPartyTab);

    std::optional<UiCommand> handle(const UiEvent& event, const PixelSize& picture) override;
    void add_to(OverlayMesh& mesh, const PixelSize& picture) const override;
    void add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const override;
    bool hides_game() const override { return false; }

    /// How many tabs there are: the Party tab and one for each character.
    std::size_t tab_count() const;
    /// The index of the selected tab, top to bottom: kPartyTab, or character_tab() of a character.
    std::size_t selection() const;
    /// Selects tab `tab`, see selection(), e.g. when `open party` asks for it while the screen is open. Beyond the last
    /// tab, the last one.
    void select(std::size_t tab) { selection_ = tab; }
    /// The index of the character of the selected tab, or nothing if the Party tab is selected.
    std::optional<std::size_t> selected_character() const;

    /// The lines of text of the selected tab, see the class description, the first one its title, each wrapped to the
    /// width of the text.
    std::vector<std::string> details_lines() const;

    /// The rectangle of the panel over a picture of `picture` size.
    static Rect panel(const PixelSize& picture);
    /// Tab `tab` over a picture of `picture` size, see selection().
    Rect tab_rect(std::size_t tab, const PixelSize& picture) const;
    /// Where the portrait of character `character` of the party is drawn in its tab over a picture of `picture` size.
    Rect portrait_rect(std::size_t character, const PixelSize& picture) const;
    /// Where the text of the selected tab is over a picture of `picture` size.
    static Rect details_area(const PixelSize& picture);
    /// The Exit button over a picture of `picture` size.
    static Rect exit_button(const PixelSize& picture);

private:
    /// Handles a key, see the class description.
    std::optional<UiCommand> handle_key(NavKey key);
    /// Selects tabs or presses the Exit button with a click.
    std::optional<UiCommand> handle_pointer(const PointerEvent& pointer, const PixelSize& picture);
    /// How many characters the party has.
    std::size_t character_count() const;
    /// The height of the tab of a character, in interface pixels: kCharacterTabHeight, or less in a party too large for
    /// that, so that all tabs fit in kTabsHeight.
    float character_tab_height() const;
    /// The size of the content of the panel, without the padding, in pixels of the picture.
    static glm::vec2 content_size(float scale);

    PartyCharacters party_;
    const PartyMagic* magic_;
    const MagicConfig* config_;
    std::size_t selection_ = 0;  ///< See selection(). Kept below tab_count() when it is read.
    bool exit_hovered_ = false;  ///< Whether the pointer is over the Exit button.
};

}  // namespace manifold
