#include "ui/party_screen.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/screen_stack.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"
#include "world/damage.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 1600, .height = 900};
constexpr std::size_t kMaxNameLength = 24;

/// A party screen over `characters` and `magic`, which the tests change while it is open.
struct Fixture {
    std::vector<Character> characters;
    MagicConfig config;
    PartyMagic magic = PartyMagic::fresh(config);
    /// The armor class of each character, 0 for those beyond its end.
    std::vector<int> armor_classes;
    PartyScreen screen;

    explicit Fixture(std::size_t count = 3, std::size_t tab = PartyTabs::kPartyTab)
        : characters(count, Character{.portrait = std::nullopt, .hp = 100, .max_hp = 100}),
          screen([this] { return std::span<const Character>(characters); },
                 [this](std::size_t index) {
                     return Defense{.armor_class = index < armor_classes.size() ? armor_classes[index] : 0};
                 },
                 [this](std::size_t index, const std::string& name) { characters.at(index).name = name; },
                 kMaxNameLength, magic, config, tab) {}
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

TEST(PartyScreenTest, PartyTabIsBelowTheCharactersAndSelectedByDefault) {
    const Fixture fixture;
    EXPECT_EQ(fixture.screen.tab_count(), 4u);
    EXPECT_EQ(fixture.screen.selection(), PartyTabs::kPartyTab);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    const Rect party = fixture.screen.tab_rect(PartyTabs::kPartyTab, kPicture);
    const Rect last = fixture.screen.tab_rect(PartyTabs::character_tab(2), kPicture);
    EXPECT_LT(last.top_left.y + last.size.y, party.top_left.y);
    const Rect column = PartyTabs::placement(PartyScreen::kPanelSize, kPicture).area;
    EXPECT_FLOAT_EQ(party.top_left.y + party.size.y, column.top_left.y + column.size.y);
}

TEST(PartyScreenTest, OpensWithTheTabAskedFor) {
    EXPECT_EQ(Fixture(3, PartyTabs::character_tab(2)).screen.selected_character(), 2u);
    EXPECT_EQ(Fixture(3, PartyTabs::character_tab(0)).screen.selected_character(), 0u);
    // Beyond the last tab, the last character's.
    EXPECT_EQ(Fixture(3, 10).screen.selected_character(), 2u);
}

TEST(PartyScreenTest, SelectSelectsATab) {
    Fixture fixture;
    fixture.screen.select(PartyTabs::character_tab(1));
    EXPECT_EQ(fixture.screen.selected_character(), 1u);
    EXPECT_EQ(fixture.screen.selected_tab(), PartyTabs::character_tab(1));
    fixture.screen.select(PartyTabs::kPartyTab);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    EXPECT_EQ(fixture.screen.selected_tab(), PartyTabs::kPartyTab);
    fixture.screen.select(10);
    EXPECT_EQ(fixture.screen.selected_character(), 2u);
}

TEST(PartyScreenTest, SelectionStaysOnATabWhenThePartyShrinks) {
    Fixture fixture(3, PartyTabs::character_tab(2));
    fixture.characters.pop_back();
    EXPECT_EQ(fixture.screen.selected_character(), 1u);
}

TEST(PartyScreenTest, PartyTabIsSelectedWithoutCharacters) {
    const Fixture fixture(0);
    EXPECT_EQ(fixture.screen.tab_count(), 1u);
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    EXPECT_EQ(fixture.screen.details_lines().front(), PartyTabs::kPartyLabel);
}

TEST(PartyScreenTest, TabAndShiftTabGoThroughTheTabsAndWrapAround) {
    Fixture fixture(3, PartyTabs::character_tab(0));
    fixture.characters[1].hp = 0;
    fixture.characters[2].cooldown = 1.0f;
    // Also through characters who can't act, with the Party tab last.
    const std::vector<std::size_t> tabs{PartyTabs::character_tab(1), PartyTabs::character_tab(2), PartyTabs::kPartyTab,
                                        PartyTabs::character_tab(0)};
    for (const std::size_t tab : tabs) {
        EXPECT_EQ(fixture.screen.handle(NavKey::kNextTab, kPicture), std::nullopt);
        EXPECT_EQ(fixture.screen.selection(), tab);
    }
    for (const std::size_t tab : {PartyTabs::kPartyTab, PartyTabs::character_tab(2), PartyTabs::character_tab(1),
                                  PartyTabs::character_tab(0)}) {
        EXPECT_EQ(fixture.screen.handle(NavKey::kPreviousTab, kPicture), std::nullopt);
        EXPECT_EQ(fixture.screen.selection(), tab);
    }
}

TEST(PartyScreenTest, UpAndDownDoNothing) {
    Fixture fixture(3, PartyTabs::character_tab(1));
    fixture.screen.handle(NavKey::kUp, kPicture);
    EXPECT_EQ(fixture.screen.selected_character(), 1u);
    fixture.screen.handle(NavKey::kDown, kPicture);
    EXPECT_EQ(fixture.screen.selected_character(), 1u);
}

TEST(PartyScreenTest, ClickSelectsTab) {
    Fixture fixture;
    EXPECT_EQ(press(fixture.screen, center(fixture.screen.tab_rect(PartyTabs::character_tab(2), kPicture))),
              std::nullopt);
    EXPECT_EQ(fixture.screen.selected_character(), 2u);
    press(fixture.screen, center(fixture.screen.tab_rect(PartyTabs::kPartyTab, kPicture)));
    EXPECT_EQ(fixture.screen.selected_character(), std::nullopt);
    // A click elsewhere keeps the selection.
    press(fixture.screen, center(PartyScreen::details_area(kPicture)));
    EXPECT_EQ(fixture.screen.selection(), PartyTabs::kPartyTab);
}

TEST(PartyScreenTest, EscapePartyKeyAndExitButtonClose) {
    Fixture fixture;
    EXPECT_EQ(fixture.screen.handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(fixture.screen.handle(NavKey::kParty, kPicture), UiCommand::kResume);
    EXPECT_EQ(press(fixture.screen, center(PartyScreen::exit_button(kPicture))), UiCommand::kResume);
    EXPECT_EQ(fixture.screen.handle(NavKey::kConfirm, kPicture), std::nullopt);
}

TEST(PartyScreenTest, RenameButtonRenamesTheSelectedCharacter) {
    Fixture fixture(3, PartyTabs::character_tab(1));
    fixture.characters[1].name = "Agatha";
    EXPECT_FALSE(fixture.screen.wants_text());
    EXPECT_EQ(press(fixture.screen, center(PartyScreen::rename_button(kPicture))), std::nullopt);
    ASSERT_NE(fixture.screen.rename_dialog(), nullptr);
    EXPECT_TRUE(fixture.screen.wants_text());
    EXPECT_EQ(fixture.screen.rename_dialog()->name(), "Agatha");
    // The dialog is drawn over the portraits.
    OverlayMesh with_dialog;
    fixture.screen.add_over_icons(with_dialog, kPicture);
    OverlayMesh dialog;
    fixture.screen.rename_dialog()->add_to(dialog, kPicture);
    EXPECT_GT(with_dialog.vertices().size(), dialog.vertices().size());

    // The screen's own keys do nothing meanwhile.
    fixture.screen.handle(NavKey::kNextTab, kPicture);
    EXPECT_EQ(fixture.screen.handle(NavKey::kParty, kPicture), std::nullopt);
    EXPECT_EQ(fixture.screen.selected_character(), 1u);

    fixture.screen.handle(TextEvent{.text = " Pip "}, kPicture);
    EXPECT_EQ(fixture.characters[1].name, "Agatha");
    EXPECT_EQ(fixture.screen.handle(NavKey::kConfirm, kPicture), std::nullopt);
    EXPECT_FALSE(fixture.screen.wants_text());
    EXPECT_EQ(fixture.characters[0].name, "");
    EXPECT_EQ(fixture.characters[1].name, "Agatha Pip");
    EXPECT_EQ(fixture.characters[2].name, "");
}

TEST(PartyScreenTest, EscapeClosesOnlyTheRenameDialog) {
    Fixture fixture(3, PartyTabs::character_tab(0));
    fixture.characters[0].name = "Agatha";
    press(fixture.screen, center(PartyScreen::rename_button(kPicture)));
    fixture.screen.handle(TextEvent{.text = "x"}, kPicture);
    EXPECT_EQ(fixture.screen.handle(NavKey::kCancel, kPicture), std::nullopt);
    EXPECT_EQ(fixture.screen.rename_dialog(), nullptr);
    EXPECT_EQ(fixture.characters[0].name, "Agatha");
    EXPECT_EQ(fixture.screen.handle(NavKey::kCancel, kPicture), UiCommand::kResume);
}

TEST(PartyScreenTest, RenameButtonIsGrayForThePartyTab) {
    Fixture fixture;
    press(fixture.screen, center(PartyScreen::rename_button(kPicture)));
    EXPECT_EQ(fixture.screen.rename_dialog(), nullptr);

    const auto has_gray = [&fixture] {
        OverlayMesh mesh;
        fixture.screen.add_to(mesh, kPicture);
        return std::ranges::any_of(mesh.vertices(),
                                   [](const OverlayVertex& vertex) { return vertex.color == kUiDisabledTextColor; });
    };
    EXPECT_TRUE(has_gray());
    fixture.screen.select(PartyTabs::character_tab(0));
    EXPECT_FALSE(has_gray());
}

TEST(PartyScreenTest, SelectingATabClosesTheRenameDialog) {
    Fixture fixture(3, PartyTabs::character_tab(0));
    press(fixture.screen, center(PartyScreen::rename_button(kPicture)));
    ASSERT_NE(fixture.screen.rename_dialog(), nullptr);
    fixture.screen.select(PartyTabs::character_tab(1));
    EXPECT_EQ(fixture.screen.rename_dialog(), nullptr);
}

TEST(PartyScreenTest, RenamingACharacterThatIsGoneDoesNothing) {
    Fixture fixture(3, PartyTabs::character_tab(2));
    press(fixture.screen, center(PartyScreen::rename_button(kPicture)));
    fixture.screen.handle(TextEvent{.text = "Pip"}, kPicture);
    fixture.characters.pop_back();
    fixture.screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_FALSE(fixture.screen.wants_text());
}

TEST(PartyScreenTest, RenameButtonIsLeftOfTheExitButtonInThePanel) {
    const Rect rename = PartyScreen::rename_button(kPicture);
    const Rect exit = PartyScreen::exit_button(kPicture);
    EXPECT_TRUE(inside(rename, PartyScreen::panel(kPicture)));
    EXPECT_LT(rename.top_left.x + rename.size.x, exit.top_left.x);
    EXPECT_FLOAT_EQ(rename.top_left.y, exit.top_left.y);
    EXPECT_LT(text_width(PartyScreen::kRenameLabel, ui_scale(kPicture)), rename.size.x);
}

TEST(PartyScreenTest, CharacterTabShowsNameHitPointsStaminaArmorClassAndAttributes) {
    Fixture fixture;
    fixture.characters[1].name = "Agatha Coffinwright";
    fixture.characters[1].hp = 37;
    fixture.characters[1].stamina = 9.99f;  // Rounded down.
    fixture.characters[1].max_stamina = 100.0f;
    fixture.characters[1].attributes = Attributes(2);
    fixture.characters[1].attributes.set(Attribute::kStrength, 6);
    fixture.characters[1].attributes.set(Attribute::kWillpower, 10);
    fixture.armor_classes = {3, 13};
    press(fixture.screen, center(fixture.screen.tab_rect(PartyTabs::character_tab(1), kPicture)));
    const std::vector<std::string> lines = fixture.screen.details_lines();
    EXPECT_EQ(lines, (std::vector<std::string>{
                         "Agatha Coffinwright", "", "HP:       37 / 100", "Stamina:   9 / 100", "Armor Class (AC): 13",
                         "", "Strength (STR):      6", "Dexterity (DEX):     2", "Endurance (END):     2",
                         "Intelligence (INT):  2", "Personality (PER):   2", "Willpower (WIL):    10"}));
    // All lines fit, also with a name that takes two.
    EXPECT_LE(static_cast<float>(lines.size() + 1) * kTextLineHeight, PartyTabs::kHeight);
}

TEST(PartyScreenTest, HitPointsAndStaminaOfAnyLengthAreAlignedToTheRight) {
    Fixture fixture(1, PartyTabs::character_tab(0));
    Character& character = fixture.characters[0];
    const auto lines = [&fixture] {
        const std::vector<std::string> all = fixture.screen.details_lines();
        return std::vector<std::string>(all.begin() + 2, all.begin() + 4);
    };
    // Shorter than three digits, the columns stay in place.
    character.hp = 5;
    character.max_hp = 20;
    character.stamina = 0.0f;
    character.max_stamina = 8.0f;
    EXPECT_EQ(lines(), (std::vector<std::string>{"HP:        5 /  20", "Stamina:   0 /   8"}));
    // Longer values widen the column for both.
    character.hp = 12345;
    character.max_hp = 20000;
    character.stamina = 100.0f;
    character.max_stamina = 1000.0f;
    EXPECT_EQ(lines(), (std::vector<std::string>{"HP:      12345 / 20000", "Stamina:   100 /  1000"}));
}

TEST(PartyScreenTest, LargeAttributesStayAlignedOnOneLineEach) {
    Fixture fixture(1, PartyTabs::character_tab(0));
    fixture.characters[0].name = "Ada";
    fixture.characters[0].attributes.set(Attribute::kIntelligence, std::numeric_limits<int>::max());
    fixture.characters[0].attributes.set(Attribute::kWillpower, 1500);
    const std::vector<std::string> lines = fixture.screen.details_lines();
    ASSERT_EQ(lines.size(), 12u);
    EXPECT_EQ(lines[4], "Armor Class (AC): 0");
    EXPECT_EQ(lines[6], "Strength (STR):              0");
    EXPECT_EQ(lines[9], "Intelligence (INT): 2147483647");
    EXPECT_EQ(lines[11], "Willpower (WIL):          1500");
}

TEST(PartyScreenTest, PartyTabShowsManaAndSpellsInEffect) {
    Fixture fixture;
    fixture.magic.set_mana(87.6f);
    EXPECT_EQ(fixture.screen.details_lines(),
              (std::vector<std::string>{"Party", "", "Mana: 87 / 100", "", "Spells in effect: none"}));

    fixture.magic.spells = {{.spell = Spell::kWaterbreathing, .remaining = 41.2f},
                            {.spell = Spell::kCandlelight, .remaining = 0.3f}};
    EXPECT_EQ(fixture.screen.details_lines(),
              (std::vector<std::string>{"Party", "", "Mana: 87 / 100", "", "Spells in effect:",
                                        "- Waterbreathing: 42 s left", "- Candlelight: 1 s left"}));
}

TEST(PartyScreenTest, LongLinesAreWrappedToTheWidthOfTheTextAndIndentedInLists) {
    Fixture fixture;
    fixture.config.spell(Spell::kLevitate).name = "A Very Long Name of a Spell That Never Ends";
    fixture.magic.spells = {{.spell = Spell::kLevitate, .remaining = 12.0f}};
    const std::vector<std::string> lines = fixture.screen.details_lines();
    // The title, an empty line, the mana, an empty line, "Spells in effect:", and the item in more than one line.
    ASSERT_GT(lines.size(), 6u);
    for (const std::string& line : lines) {
        EXPECT_LE(text_width(line, 1.0f), PartyScreen::kPanelSize.content_width) << line;
    }
    EXPECT_TRUE(lines[5].starts_with("- A Very")) << lines[5];
    for (std::size_t i = 6; i < lines.size(); ++i) {
        EXPECT_TRUE(lines[i].starts_with("  ") && lines[i][2] != ' ') << lines[i];
    }
    EXPECT_TRUE(lines.back().ends_with("12 s left")) << lines.back();
}

TEST(PartyScreenTest, PortraitsAreInTheirTabsGrayWhenDeadAndDimmedOnCooldown) {
    Fixture fixture;
    fixture.characters[1].cooldown = 1.0f;
    fixture.characters[2].cooldown = 1.0f;
    fixture.characters[2].hp = 0;
    std::vector<PortraitPlacement> portraits;
    fixture.screen.add_portraits(portraits, kPicture);
    ASSERT_EQ(portraits.size(), 3u);
    const float scale = ui_scale(kPicture);
    for (std::size_t i = 0; i < portraits.size(); ++i) {
        EXPECT_EQ(portraits[i].character, i);
        EXPECT_EQ(portraits[i].gray, i == 2);
        EXPECT_EQ(portraits[i].dimmed, i == 1);
        EXPECT_TRUE(inside(portraits[i].area, fixture.screen.tab_rect(PartyTabs::character_tab(i), kPicture)));
        EXPECT_FLOAT_EQ(portraits[i].area.size.x, PartyTabs::kPortraitWidth * scale);
        EXPECT_FLOAT_EQ(portraits[i].area.size.y, PartyTabs::kPortraitHeight * scale);
    }
}

TEST(PartyScreenTest, PortraitsAreLargerThanInTheHud) {
    EXPECT_GT(PartyTabs::kPortraitWidth, kHudPortraitWidth);
    EXPECT_GT(PartyTabs::kPortraitHeight, kHudPortraitHeight);
    EXPECT_FLOAT_EQ(PartyTabs::kPortraitWidth / PartyTabs::kPortraitHeight, kHudPortraitWidth / kHudPortraitHeight);
}

TEST(PartyScreenTest, ThePanelHasRoomForItsTextAndButtonsOnly) {
    const float scale = ui_scale(kPicture);
    const Rect panel = PartyScreen::panel(kPicture);
    const Rect details = PartyScreen::details_area(kPicture);
    const Rect exit = PartyScreen::exit_button(kPicture);
    const float padding = PartyTabs::kPadding * scale;
    EXPECT_FLOAT_EQ(details.size.x, 256.0f * scale);
    EXPECT_FLOAT_EQ(details.top_left.x + details.size.x + padding, panel.top_left.x + panel.size.x);
    // The buttons are right below the tabs, unlike the higher footer of the inventory.
    EXPECT_FLOAT_EQ(exit.top_left.y, details.top_left.y + details.size.y + (PartyTabs::kFooterGap * scale));
    EXPECT_FLOAT_EQ(exit.top_left.y + exit.size.y + padding, panel.top_left.y + panel.size.y);
}

TEST(PartyScreenTest, TabsOfLargePartiesFitWithoutOverlapping) {
    for (std::size_t count = 1; count <= 6; ++count) {
        SCOPED_TRACE(count);
        const Fixture fixture(count);
        const Rect panel = PartyScreen::panel(kPicture);
        const Rect exit = PartyScreen::exit_button(kPicture);
        // Top to bottom: the characters, then the Party tab.
        std::vector<std::size_t> tabs;
        tabs.reserve(count + 1);
        for (std::size_t i = 0; i < count; ++i) {
            tabs.push_back(PartyTabs::character_tab(i));
        }
        tabs.push_back(PartyTabs::kPartyTab);
        ASSERT_EQ(fixture.screen.tab_count(), tabs.size());
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            const Rect tab = fixture.screen.tab_rect(tabs[i], kPicture);
            EXPECT_TRUE(inside(tab, panel));
            EXPECT_LT(tab.top_left.y + tab.size.y, exit.top_left.y);
            EXPECT_GT(tab.size.y, 0.0f);
            if (i > 0) {
                const Rect above = fixture.screen.tab_rect(tabs[i - 1], kPicture);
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
    screens.push(std::make_unique<PartyScreen>([&characters] { return std::span<const Character>(characters); },
                                               [](std::size_t) { return Defense{}; },
                                               [](std::size_t, const std::string&) {}, kMaxNameLength, magic, config));
    const std::vector<ScreenLayer> layers = screens.build_layers(kPicture);
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].portraits.size(), 2u);
}

TEST(PartyScreenTest, InventoryAndSpellbookKeysAskForTheirScreens) {
    Fixture fixture;
    EXPECT_EQ(fixture.screen.handle(NavKey::kInventory, kPicture), UiCommand::kShowInventory);
    EXPECT_EQ(fixture.screen.handle(NavKey::kSpellbook, kPicture), UiCommand::kShowSpellbook);
}

}  // namespace
}  // namespace manifold
