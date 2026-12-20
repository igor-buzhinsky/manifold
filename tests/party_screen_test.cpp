#include "ui/party_screen.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/screen_stack.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 1600, .height = 900};

/// A party screen over `characters` and `magic`, which the tests change while it is open.
struct Fixture {
    std::vector<Character> characters;
    MagicConfig config;
    PartyMagic magic = PartyMagic::fresh(config);
    PartyScreen screen;

    explicit Fixture(std::size_t count = 3, std::size_t tab = 0)
        : characters(count, Character{.portrait = std::nullopt, .hp = 100, .max_hp = 100}),
          screen([this] { return std::span<const Character>(characters); }, magic, config, tab) {}
};

glm::vec2 center(const Rect& rect) { return rect.top_left + (rect.size / 2.0f); }

std::optional<UiCommand> press(PartyScreen& screen, const glm::vec2& point) {
    return screen.handle(PointerEvent{.action = PointerAction::kPress, .position = point}, kPicture);
}

/// Whether `inner` is inside `outer`, edges included.
bool inside(const Rect& inner, const Rect& outer) {
    return inner.top_left.x >= outer.top_left.x && inner.top_left.y >= outer.top_left.y &&
           inner.top_left.x + inner.size.x <= outer.top_left.x + outer.size.x &&
           inner.top_left.y + inner.size.y <= outer.top_left.y + outer.size.y;
}

TEST(PartyScreenTest, FirstCharacterIsSelected) {
    const Fixture fixture;
    EXPECT_EQ(fixture.screen.tab_count(), 4u);
    EXPECT_EQ(fixture.screen.selection(), 0u);
    EXPECT_EQ(fixture.screen.selected_character(), 0u);
}

TEST(PartyScreenTest, OpensWithTheTabAskedFor) {
    EXPECT_EQ(Fixture(3, 2).screen.selected_character(), 2u);
    EXPECT_EQ(Fixture(3, 3).screen.selected_character(), std::nullopt);
    // Beyond the last tab, the Party tab.
    EXPECT_EQ(Fixture(3, 10).screen.selection(), 3u);
}

TEST(PartyScreenTest, SelectionStaysOnATabWhenThePartyShrinks) {
    Fixture fixture(3, 3);
    fixture.characters.pop_back();
    EXPECT_EQ(fixture.screen.selection(), 2u);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
}

TEST(PartyScreenTest, PartyTabIsSelectedWithoutCharacters) {
    const Fixture fixture(0);
    EXPECT_EQ(fixture.screen.tab_count(), 1u);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    EXPECT_EQ(fixture.screen.details_lines().front(), PartyScreen::kPartyLabel);
}

TEST(PartyScreenTest, UpAndDownMoveWithoutWrapping) {
    Fixture fixture;
    fixture.screen.handle(NavKey::kUp, kPicture);
    EXPECT_EQ(fixture.screen.selection(), 0u);
    for (int i = 0; i < 5; ++i) {
        fixture.screen.handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(fixture.screen.selection(), 3u);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    fixture.screen.handle(NavKey::kUp, kPicture);
    EXPECT_EQ(fixture.screen.selected_character(), 2u);
}

TEST(PartyScreenTest, ClickSelectsTab) {
    Fixture fixture;
    EXPECT_EQ(press(fixture.screen, center(fixture.screen.tab_rect(2, kPicture))), std::nullopt);
    EXPECT_EQ(fixture.screen.selected_character(), 2u);
    press(fixture.screen, center(fixture.screen.tab_rect(3, kPicture)));
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    // A click elsewhere keeps the selection.
    press(fixture.screen, center(PartyScreen::details_area(kPicture)));
    EXPECT_EQ(fixture.screen.selection(), 3u);
}

TEST(PartyScreenTest, EscapePartyKeyAndExitButtonClose) {
    Fixture fixture;
    EXPECT_EQ(fixture.screen.handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(fixture.screen.handle(NavKey::kParty, kPicture), UiCommand::kResume);
    EXPECT_EQ(press(fixture.screen, center(PartyScreen::exit_button(kPicture))), UiCommand::kResume);
    EXPECT_EQ(fixture.screen.handle(NavKey::kConfirm, kPicture), std::nullopt);
    EXPECT_EQ(fixture.screen.handle(NavKey::kSpellbook, kPicture), std::nullopt);
}

TEST(PartyScreenTest, CharacterTabShowsHitPoints) {
    Fixture fixture;
    fixture.characters[1].hp = 37;
    fixture.screen.handle(NavKey::kDown, kPicture);
    EXPECT_EQ(fixture.screen.details_lines(), (std::vector<std::string>{"Character 2", "", "HP: 37 / 100"}));
}

TEST(PartyScreenTest, PartyTabShowsManaAndSpellsInEffect) {
    Fixture fixture;
    press(fixture.screen, center(fixture.screen.tab_rect(3, kPicture)));
    fixture.magic.set_mana(87.6f);
    EXPECT_EQ(fixture.screen.details_lines(),
              (std::vector<std::string>{"Party", "", "Mana: 87 / 100", "", "Spells in effect: none"}));

    fixture.magic.spells = {{.spell = Spell::kWaterbreathing, .remaining = 41.2f},
                            {.spell = Spell::kCandlelight, .remaining = 0.3f}};
    EXPECT_EQ(fixture.screen.details_lines(),
              (std::vector<std::string>{"Party", "", "Mana: 87 / 100", "",
                                        "Spells in effect:", "Waterbreathing: 42 s left", "Candlelight: 1 s left"}));
}

TEST(PartyScreenTest, LongLinesAreWrappedToTheWidthOfTheText) {
    Fixture fixture(3, 3);
    fixture.config.spell(Spell::kLevitate).name = "A Very Long Name of a Spell That Never Ends";
    fixture.magic.spells = {{.spell = Spell::kLevitate, .remaining = 12.0f}};
    const std::vector<std::string> lines = fixture.screen.details_lines();
    EXPECT_GT(lines.size(), 6u);
    for (const std::string& line : lines) {
        EXPECT_LE(text_width(line, 1.0f), PartyScreen::kDetailsWidth) << line;
    }
}

TEST(PartyScreenTest, PortraitsAreInTheirTabsAndGrayWhenDead) {
    Fixture fixture;
    fixture.characters[2].hp = 0;
    std::vector<PortraitPlacement> portraits;
    fixture.screen.add_portraits(portraits, kPicture);
    ASSERT_EQ(portraits.size(), 3u);
    const float scale = ui_scale(kPicture);
    for (std::size_t i = 0; i < portraits.size(); ++i) {
        EXPECT_EQ(portraits[i].character, i);
        EXPECT_EQ(portraits[i].gray, i == 2);
        EXPECT_TRUE(inside(portraits[i].area, fixture.screen.tab_rect(i, kPicture)));
        EXPECT_FLOAT_EQ(portraits[i].area.size.x, PartyScreen::kPortraitWidth * scale);
        EXPECT_FLOAT_EQ(portraits[i].area.size.y, PartyScreen::kPortraitHeight * scale);
    }
}

TEST(PartyScreenTest, PortraitsAreLargerThanInTheHud) {
    EXPECT_GT(PartyScreen::kPortraitWidth, kHudPortraitWidth);
    EXPECT_GT(PartyScreen::kPortraitHeight, kHudPortraitHeight);
    EXPECT_FLOAT_EQ(PartyScreen::kPortraitWidth / PartyScreen::kPortraitHeight, kHudPortraitWidth / kHudPortraitHeight);
}

TEST(PartyScreenTest, TabsOfLargePartiesFitWithoutOverlapping) {
    for (std::size_t count = 1; count <= 6; ++count) {
        SCOPED_TRACE(count);
        const Fixture fixture(count);
        const Rect panel = PartyScreen::panel(kPicture);
        const Rect exit = PartyScreen::exit_button(kPicture);
        for (std::size_t i = 0; i < fixture.screen.tab_count(); ++i) {
            const Rect tab = fixture.screen.tab_rect(i, kPicture);
            EXPECT_TRUE(inside(tab, panel));
            EXPECT_LT(tab.top_left.y + tab.size.y, exit.top_left.y);
            EXPECT_GT(tab.size.y, 0.0f);
            if (i > 0) {
                const Rect above = fixture.screen.tab_rect(i - 1, kPicture);
                EXPECT_LT(above.top_left.y + above.size.y, tab.top_left.y);
            }
        }
    }
}

TEST(PartyScreenTest, ScreenStackPassesPortraitsToItsLayer) {
    ScreenStack screens;
    std::vector<Character> characters(2, Character{.portrait = std::nullopt, .hp = 10, .max_hp = 10});
    const MagicConfig config;
    const PartyMagic magic = PartyMagic::fresh(config);
    screens.push(
        std::make_unique<PartyScreen>([&characters] { return std::span<const Character>(characters); }, magic, config));
    const std::vector<ScreenLayer> layers = screens.build_layers(kPicture);
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].portraits.size(), 2u);
}

}  // namespace
}  // namespace manifold
