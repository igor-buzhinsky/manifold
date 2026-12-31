#include "ui/spellbook_screen.hpp"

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
#include "ui/party_screen.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 1600, .height = 900};

/// A spellbook over `magic`, which records the spells it casts and casts them for real.
struct Spellbook {
    MagicConfig config;
    PartyMagic magic = PartyMagic::fresh(config);
    std::vector<Character> party =
        std::vector<Character>(3, Character{.portrait = std::nullopt, .hp = 100, .max_hp = 100});
    std::vector<Spell> cast;
    std::vector<std::size_t> casters;  ///< Who cast each of `cast`.
    bool free = false;                 ///< Whether spells cost no mana, as in god mode.
    std::unique_ptr<SpellbookScreen> screen;

    /// \param spells The spells that each character knows.
    explicit Spellbook(const std::vector<Spell>& spells = {kAllSpells.begin(), kAllSpells.end()}) {
        for (Character& character : party) {
            character.known_spells = spells;
        }
        screen = std::make_unique<SpellbookScreen>(
            config, magic, [this] { return std::span<const Character>(party); }, 0,
            [this](Spell spell, std::size_t caster) {
                if (!magic.cast(spell, config, free)) {
                    return false;
                }
                cast.push_back(spell);
                casters.push_back(caster);
                return true;
            },
            [this] { return free; });
    }
};

glm::vec2 center(const Rect& rect) { return rect.top_left + (rect.size / 2.0f); }

std::optional<UiCommand> press(SpellbookScreen& screen, const glm::vec2& point, int clicks = 1) {
    return screen.handle(PointerEvent{.action = PointerAction::kPress, .position = point, .clicks = clicks}, kPicture);
}

TEST(SpellbookScreenTest, SpellsAreSortedAndTheFirstIsSelected) {
    Spellbook book;
    EXPECT_EQ(book.screen->selection(), 0u);
    EXPECT_EQ(book.screen->selected_spell(), Spell::kBurningHands);
    EXPECT_TRUE(book.screen->can_cast());
    // By level and then by name.
    for (const Spell spell : {Spell::kCandlelight, Spell::kLevitate, Spell::kMassHeal, Spell::kWaterbreathing}) {
        book.screen->handle(NavKey::kDown, kPicture);
        EXPECT_EQ(book.screen->selected_spell(), spell);
    }
}

TEST(SpellbookScreenTest, ClickSelectsWithoutCasting) {
    Spellbook book;
    const glm::vec2 row = center(*book.screen->row_rect(1, kPicture));
    EXPECT_EQ(press(*book.screen, row), std::nullopt);
    book.screen->handle(PointerEvent{.action = PointerAction::kRelease, .position = row}, kPicture);
    EXPECT_EQ(book.screen->selected_spell(), Spell::kCandlelight);
    EXPECT_TRUE(book.cast.empty());
}

TEST(SpellbookScreenTest, DoubleClickCastsAndCloses) {
    Spellbook book;
    const glm::vec2 row = center(*book.screen->row_rect(1, kPicture));
    press(*book.screen, row, 1);
    EXPECT_EQ(press(*book.screen, row, 2), UiCommand::kResume);
    EXPECT_EQ(book.cast, std::vector<Spell>{Spell::kCandlelight});
}

TEST(SpellbookScreenTest, DoubleClickNeedsThePressBeforeOnTheSameSpell) {
    Spellbook book;
    press(*book.screen, center(*book.screen->row_rect(0, kPicture)), 1);
    EXPECT_EQ(press(*book.screen, center(*book.screen->row_rect(1, kPicture)), 2), std::nullopt);
    EXPECT_TRUE(book.cast.empty());
    EXPECT_EQ(book.screen->selected_spell(), Spell::kCandlelight);
}

TEST(SpellbookScreenTest, CastButtonAndEnterCastTheSelectedSpell) {
    Spellbook book;
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), UiCommand::kResume);
    book.screen->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.cast, (std::vector<Spell>{Spell::kBurningHands, Spell::kCandlelight}));
}

TEST(SpellbookScreenTest, NothingIsCastWithoutEnoughMana) {
    Spellbook book({Spell::kCandlelight});
    book.magic.set_mana(4.0f);  // Candlelight costs 5.
    EXPECT_FALSE(book.screen->can_cast());
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), std::nullopt);
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), std::nullopt);
    const glm::vec2 row = center(*book.screen->row_rect(0, kPicture));
    press(*book.screen, row, 1);
    EXPECT_EQ(press(*book.screen, row, 2), std::nullopt);
    EXPECT_TRUE(book.cast.empty());
    EXPECT_FLOAT_EQ(book.magic.mana, 4.0f);
}

TEST(SpellbookScreenTest, FreeSpellsAreCastWithoutEnoughManaAndStillShowTheirCost) {
    Spellbook book({Spell::kCandlelight});
    book.magic.set_mana(4.0f);  // Candlelight costs 5.
    ASSERT_FALSE(book.screen->can_cast());
    // As when god mode is turned on while the spellbook is open.
    book.free = true;
    EXPECT_TRUE(book.screen->can_cast());
    const std::vector<std::string> lines = book.screen->details_lines();
    EXPECT_EQ(lines[lines.size() - 2], "Cost: 5 mana");
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.cast, (std::vector<Spell>{Spell::kCandlelight}));
    EXPECT_FLOAT_EQ(book.magic.mana, 4.0f);
}

TEST(SpellbookScreenTest, ExitEscapeAndTheSpellbookKeyClose) {
    Spellbook book;
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::exit_button(kPicture))), UiCommand::kResume);
    EXPECT_EQ(book.screen->handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.screen->handle(NavKey::kSpellbook, kPicture), UiCommand::kResume);
    // The keys of the other screens ask for them, without casting.
    EXPECT_EQ(book.screen->handle(NavKey::kInventory, kPicture), UiCommand::kShowInventory);
    EXPECT_EQ(book.screen->handle(NavKey::kParty, kPicture), UiCommand::kShowParty);
    EXPECT_TRUE(book.cast.empty());
}

TEST(SpellbookScreenTest, UpAndDownStopAtTheEnds) {
    Spellbook book;
    book.screen->handle(NavKey::kUp, kPicture);
    EXPECT_EQ(book.screen->selection(), 0u);
    for (std::size_t i = 0; i < kAllSpells.size(); ++i) {
        book.screen->handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(book.screen->selection(), kAllSpells.size() - 1);
}

/// More spells than fit, as all spells again and again.
std::vector<Spell> many_spells(std::size_t count) {
    std::vector<Spell> spells;
    spells.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        spells.push_back(kAllSpells[i % kAllSpells.size()]);
    }
    return spells;
}

TEST(SpellbookScreenTest, KeysScrollToTheSelectedSpell) {
    const std::size_t count = SpellbookScreen::kVisibleRows + 3;
    Spellbook book(many_spells(count));
    EXPECT_FALSE(book.screen->row_rect(SpellbookScreen::kVisibleRows, kPicture));
    for (std::size_t i = 0; i < SpellbookScreen::kVisibleRows; ++i) {
        book.screen->handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(book.screen->selection(), SpellbookScreen::kVisibleRows);
    EXPECT_EQ(book.screen->first_row(), 1u);
    EXPECT_TRUE(book.screen->row_rect(SpellbookScreen::kVisibleRows, kPicture));
    EXPECT_FALSE(book.screen->row_rect(0, kPicture));
    for (std::size_t i = 0; i < count; ++i) {
        book.screen->handle(NavKey::kUp, kPicture);
    }
    EXPECT_EQ(book.screen->first_row(), 0u);
}

TEST(SpellbookScreenTest, WheelScrollsTheListAsFarAsItHasSpells) {
    Spellbook book(many_spells(SpellbookScreen::kVisibleRows + 3));
    const glm::vec2 list = center(SpellbookScreen::list_placement(kPicture).area);
    book.screen->handle(ScrollEvent{.steps = -10.0f, .position = list}, kPicture);
    EXPECT_EQ(book.screen->first_row(), 3u);
    // A click on the top row now selects spell 3.
    press(*book.screen, center(*book.screen->row_rect(3, kPicture)));
    EXPECT_EQ(book.screen->selection(), 3u);
    book.screen->handle(ScrollEvent{.steps = 0.2f, .position = list}, kPicture);
    EXPECT_EQ(book.screen->first_row(), 2u);
    // Not over the list.
    book.screen->handle(ScrollEvent{.steps = 5.0f, .position = center(SpellbookScreen::exit_button(kPicture))},
                        kPicture);
    EXPECT_EQ(book.screen->first_row(), 2u);
}

TEST(SpellbookScreenTest, ShortListDoesNotScroll) {
    Spellbook book;
    book.screen->handle(ScrollEvent{.steps = -3.0f, .position = center(SpellbookScreen::list_placement(kPicture).area)},
                        kPicture);
    EXPECT_EQ(book.screen->first_row(), 0u);
}

TEST(SpellbookScreenTest, DetailsShowNameDescriptionCostAndDuration) {
    Spellbook book;
    book.screen->handle(NavKey::kDown, kPicture);
    book.magic.cast(Spell::kCandlelight, book.config);
    book.magic.advance(0.5f, 0.0f);
    const std::vector<std::string> lines = book.screen->details_lines();
    ASSERT_GE(lines.size(), 6u);
    EXPECT_EQ(lines.front(), "Candlelight");
    EXPECT_EQ(lines[lines.size() - 3], "Cost: 5 mana");
    EXPECT_EQ(lines[lines.size() - 2], "Duration: 60 s");
    EXPECT_EQ(lines.back(), "In effect: 60 s left");
    // The shipped descriptions fit without scrolling, also with the time left of the spells that last.
    for (const Spell spell : kAllSpells) {
        book.magic.set_mana(book.magic.max_mana);
        ASSERT_TRUE(book.magic.cast(spell, book.config));
    }
    book.screen->handle(NavKey::kUp, kPicture);
    ASSERT_EQ(book.screen->selection(), 0u);
    for (std::size_t i = 0; i < kAllSpells.size(); ++i) {
        const Spell spell = *book.screen->selected_spell();
        const std::vector<std::string> shown = book.screen->details_lines();
        EXPECT_LE(shown.size(), SpellbookScreen::visible_details_lines()) << spell_key(spell);
        EXPECT_EQ(shown.back().starts_with("In effect"), spell_fields(spell).duration) << spell_key(spell);
        book.screen->handle(NavKey::kDown, kPicture);
    }
}

TEST(SpellbookScreenTest, DetailsOfASpellThatTakesEffectAtOnceTellTheStrengthAndNoDuration) {
    Spellbook book({Spell::kMassHeal});
    const std::vector<std::string> lines = book.screen->details_lines();
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(lines.front(), "Mass Heal");
    EXPECT_EQ(lines.back(), "Cost: 20 mana");
    std::string text;
    for (const std::string& line : lines) {
        text += line + " ";
        EXPECT_FALSE(line.starts_with("Duration")) << line;
    }
    EXPECT_NE(text.find("heals 5 HP"), std::string::npos) << text;
    EXPECT_EQ(text.find('{'), std::string::npos) << text;
}

TEST(SpellbookScreenTest, WheelScrollsLongDetails) {
    Spellbook book;
    book.config.spell(Spell::kBurningHands).description = std::string(2000, 'x');
    const std::size_t count = book.screen->details_lines().size();
    const std::size_t visible = SpellbookScreen::visible_details_lines();
    ASSERT_GT(count, visible);
    const glm::vec2 details = center(SpellbookScreen::details_area(kPicture));
    book.screen->handle(ScrollEvent{.steps = -2.0f, .position = details}, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 2u);
    EXPECT_EQ(book.screen->first_row(), 0u);
    book.screen->handle(ScrollEvent{.steps = -1000.0f, .position = details}, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), count - visible);
    // Another spell starts at the top, and so does this one when it is selected again.
    book.screen->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
    book.screen->handle(NavKey::kUp, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
}

TEST(SpellbookScreenTest, ShortDetailsDoNotScroll) {
    Spellbook book;
    book.screen->handle(ScrollEvent{.steps = -3.0f, .position = center(SpellbookScreen::details_area(kPicture))},
                        kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
}

TEST(SpellbookScreenTest, PanelHoldsTheListAndTheButtons) {
    const Spellbook book;
    const Rect panel = SpellbookScreen::panel(kPicture);
    const Rect list = SpellbookScreen::list_placement(kPicture).area;
    EXPECT_TRUE(panel.contains(list.top_left));
    EXPECT_TRUE(panel.contains(list.top_left + list.size - glm::vec2(1.0f)));
    const Rect cast = SpellbookScreen::cast_button(kPicture);
    const Rect exit = SpellbookScreen::exit_button(kPicture);
    EXPECT_TRUE(panel.contains(cast.top_left));
    EXPECT_TRUE(panel.contains(exit.top_left + exit.size - glm::vec2(1.0f)));
    EXPECT_LT(cast.top_left.x + cast.size.x, exit.top_left.x);
    EXPECT_GE(cast.top_left.y, list.top_left.y + list.size.y);
}

TEST(SpellbookScreenTest, DrawsWithoutSpells) {
    const MagicConfig config;
    const PartyMagic magic = PartyMagic::fresh(config);
    const std::vector<Character> party(1, Character{.portrait = std::nullopt, .hp = 1, .max_hp = 1});
    SpellbookScreen screen(
        config, magic, [&party] { return std::span<const Character>(party); }, 0,
        [](Spell, std::size_t) { return true; });
    EXPECT_EQ(screen.selection(), std::nullopt);
    EXPECT_FALSE(screen.can_cast());
    EXPECT_EQ(screen.message(), "This character knows no spells");
    EXPECT_EQ(screen.handle(NavKey::kConfirm, kPicture), std::nullopt);
    OverlayMesh mesh;
    screen.add_to(mesh, kPicture);
    EXPECT_FALSE(mesh.vertices().empty());
}

TEST(SpellbookScreenTest, TheCharacterOfTheSelectedTabCasts) {
    Spellbook book;
    book.party[2].name = "Agatha";
    EXPECT_EQ(book.screen->selected_character(), 0u);
    EXPECT_EQ(book.screen->title(), "Spellbook");
    EXPECT_EQ(press(*book.screen, center(book.screen->tab_rect(2, kPicture))), std::nullopt);
    EXPECT_EQ(book.screen->selected_character(), 2u);
    EXPECT_EQ(book.screen->title(), "Spellbook: Agatha");
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.casters, std::vector<std::size_t>{2});
    book.screen->select_character(1);
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), UiCommand::kResume);
    EXPECT_EQ(book.casters, (std::vector<std::size_t>{2, 1}));
}

TEST(SpellbookScreenTest, EachTabListsTheSpellsOfItsCharacterAndKeepsTheSelectedOneIfItCan) {
    Spellbook book;
    book.party[1].known_spells = {Spell::kLevitate, Spell::kBurningHands};
    book.party[2].known_spells = {Spell::kCandlelight, Spell::kMassHeal};
    book.screen->handle(NavKey::kDown, kPicture);
    book.screen->handle(NavKey::kDown, kPicture);
    ASSERT_EQ(book.screen->selected_spell(), Spell::kLevitate);
    book.screen->handle(NavKey::kNextTab, kPicture);
    EXPECT_EQ(book.screen->selected_spell(), Spell::kLevitate);
    EXPECT_EQ(book.screen->selection(), 1u);
    EXPECT_TRUE(book.screen->row_rect(1, kPicture));
    EXPECT_FALSE(book.screen->row_rect(2, kPicture));
    // The third character doesn't know it.
    press(*book.screen, center(book.screen->tab_rect(2, kPicture)));
    EXPECT_EQ(book.screen->selected_spell(), Spell::kCandlelight);
    book.screen->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.cast, std::vector<Spell>{Spell::kMassHeal});
    EXPECT_EQ(book.casters, std::vector<std::size_t>{2});
    // Nothing is left of the list of a character with more spells.
    book.party[1].known_spells.clear();
    book.screen->select_character(1);
    EXPECT_EQ(book.screen->selection(), std::nullopt);
    EXPECT_TRUE(book.screen->details_lines().empty());
    book.screen->select_character(0);
    EXPECT_EQ(book.screen->selection(), 0u);
}

TEST(SpellbookScreenTest, AnotherSpellAtTheSamePlaceOfAnotherTabShowsItsTextFromTheTop) {
    Spellbook book;
    book.party[1].known_spells = {Spell::kMassHeal};
    book.config.spell(Spell::kBurningHands).description = std::string(2000, 'x');
    book.config.spell(Spell::kMassHeal).description = std::string(2000, 'x');
    book.screen->handle(ScrollEvent{.steps = -2.0f, .position = center(SpellbookScreen::details_area(kPicture))},
                        kPicture);
    ASSERT_EQ(book.screen->details_first_line(), 2u);
    book.screen->select_character(1);
    EXPECT_EQ(book.screen->selection(), 0u);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
}

TEST(SpellbookScreenTest, AnotherTabScrollsBackToTheTop) {
    Spellbook book(many_spells(SpellbookScreen::kVisibleRows + 3));
    book.party[1].known_spells = {Spell::kCandlelight};
    book.screen->handle(
        ScrollEvent{.steps = -10.0f, .position = center(SpellbookScreen::list_placement(kPicture).area)}, kPicture);
    ASSERT_EQ(book.screen->first_row(), 3u);
    book.screen->select_character(1);
    EXPECT_EQ(book.screen->first_row(), 0u);
}

TEST(SpellbookScreenTest, CharactersWhoAreDeadOrOnCooldownCanBeSelectedButCantCast) {
    Spellbook book;
    book.party[0].cooldown = 1.21f;
    book.party[1].hp = 0;
    book.party[1].cooldown = 1.0f;
    const auto expect_no_cast = [&book] {
        EXPECT_FALSE(book.screen->can_cast());
        EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), std::nullopt);
        EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), std::nullopt);
        const glm::vec2 row = center(*book.screen->row_rect(0, kPicture));
        press(*book.screen, row, 1);
        EXPECT_EQ(press(*book.screen, row, 2), std::nullopt);
        EXPECT_TRUE(book.cast.empty());
    };
    EXPECT_EQ(book.screen->message(), "Can't cast yet: on cooldown for 1.3 s more");
    expect_no_cast();
    // Also in god mode.
    book.free = true;
    expect_no_cast();
    press(*book.screen, center(book.screen->tab_rect(1, kPicture)));
    EXPECT_EQ(book.screen->selected_character(), 1u);
    EXPECT_EQ(book.screen->message(), "This character is dead and can't cast");
    expect_no_cast();
    press(*book.screen, center(book.screen->tab_rect(2, kPicture)));
    EXPECT_EQ(book.screen->message(), std::nullopt);
    EXPECT_TRUE(book.screen->can_cast());
}

TEST(SpellbookScreenTest, TabAndShiftTabGoThroughTheCharactersAndWrapAround) {
    Spellbook book;
    book.party[1].hp = 0;
    for (const std::size_t character : {1u, 2u, 0u}) {
        EXPECT_EQ(book.screen->handle(NavKey::kNextTab, kPicture), std::nullopt);
        EXPECT_EQ(book.screen->selected_character(), character);
    }
    for (const std::size_t character : {2u, 1u, 0u}) {
        EXPECT_EQ(book.screen->handle(NavKey::kPreviousTab, kPicture), std::nullopt);
        EXPECT_EQ(book.screen->selected_character(), character);
    }
    // The spell stays selected.
    EXPECT_EQ(book.screen->selection(), 0u);
}

TEST(SpellbookScreenTest, TabsHaveNoPartyTabAndAreWhereThePartyScreenHasThem) {
    const Spellbook book;
    std::vector<PortraitPlacement> portraits;
    book.screen->add_portraits(portraits, kPicture);
    ASSERT_EQ(portraits.size(), 3u);
    const Rect panel = SpellbookScreen::panel(kPicture);
    EXPECT_EQ(panel.size.y, PartyScreen::panel(kPicture).size.y);
    for (std::size_t i = 0; i < 3; ++i) {
        const Rect tab = book.screen->tab_rect(i, kPicture);
        EXPECT_TRUE(tab.contains(center(portraits[i].area)));
        EXPECT_LT(tab.top_left.x + tab.size.x, SpellbookScreen::list_placement(kPicture).area.top_left.x);
    }
    // Where the Party tab would be is nothing to select.
    Spellbook other;
    const glm::vec2 below = PartyTabs::placement(SpellbookScreen::kPanelSize, kPicture).area.top_left +
                            (glm::vec2(5.0f, PartyTabs::kHeight - 5.0f) * ui_scale(kPicture));
    other.screen->select_character(1);
    press(*other.screen, below);
    EXPECT_EQ(other.screen->selected_character(), 1u);
}

TEST(SpellbookScreenTest, TextStaysInsideThePanelAlsoWithALongNameAndTheMessage) {
    Spellbook book;
    book.party[0].name = std::string(24, 'W');
    book.party[0].cooldown = 2.0f;
    OverlayMesh mesh;
    book.screen->add_to(mesh, kPicture);
    const Rect panel = SpellbookScreen::panel(kPicture);
    const float border = ui_scale(kPicture) + 0.01f;
    // The first rectangle dims the whole picture.
    for (std::size_t i = 6; i < mesh.vertices().size(); ++i) {
        const glm::vec2 point = mesh.vertices()[i].position;
        ASSERT_GE(point.x, panel.top_left.x - border);
        ASSERT_GE(point.y, panel.top_left.y - border);
        ASSERT_LE(point.x, panel.top_left.x + panel.size.x + border);
        ASSERT_LE(point.y, panel.top_left.y + panel.size.y + border);
    }
}

TEST(SpellbookScreenTest, ManaIsRoundedDownToAWholeNumber) {
    Spellbook book;
    EXPECT_EQ(book.screen->mana_text(), "Mana: 100 / 100");
    book.magic.set_mana(2.79f);
    EXPECT_EQ(book.screen->mana_text(), "Mana: 2 / 100");
    book.magic.set_mana(4.999f);
    EXPECT_EQ(book.screen->mana_text(), "Mana: 4 / 100");
}

TEST(SpellbookScreenTest, TellsItsSelectedTab) {
    const Spellbook book;
    EXPECT_EQ(book.screen->selected_tab(), PartyTabs::character_tab(0));
    book.screen->select_character(2);
    EXPECT_EQ(book.screen->selected_tab(), PartyTabs::character_tab(2));
}

}  // namespace
}  // namespace manifold
